#pragma once
#include "Drag.h"
#include "Icons.h"
#include "ViewModel/ClipboardGuard.h"
#include <functional>
#include <map>
#include <string>

namespace view
{
	class Ui;

	// 逐渐画出的对勾，progress 从 0 到 1
	void DrawCheck(Canvas& canvas, const Point (&points)[3], double progress, const Color& color, double width);

	// 单行输入框：文字、光标、输入法由 GacUI 的文本框处理，边框、底色、占位文字由 Ui 画
	class Field
	{
	public:
		Field(Ui& _ui, Font font, int size, bool password = false);

		vl::WString GetText();
		// 换掉全部内容，并清除撤销记录
		void SetText(const vl::WString& text);
		void SelectAll();

		std::function<void()> changed;
		std::function<void(const ClipboardPaste&)> pasteKey;
		std::function<bool(const vl::WString&)> copySelection;
		std::function<void()> enter;
		std::function<void(int)> arrow;		// 上 -1，下 1
		std::function<void()> cancel;		// 按 Esc
		std::function<void()> erase;		// 已经没有文字时按退格，按住不放只算一次
		std::function<void()> blur;			// 失去焦点

	private:
		friend class Ui;

		void Place(const Rect& visible, const Rect& bounds);
		void Hide();
		void ApplyPalette(const Palette& palette);

		Ui& ui;
		vl::presentation::compositions::GuiBoundsComposition* container = nullptr;	// 裁掉露出范围外的部分
		vl::presentation::controls::GuiSinglelineTextBox* box = nullptr;
		std::string id;			// 本次布局里的名字，空表示没有显示
		const Palette* palette = nullptr;
		Font font;
		double size;
		bool loading = false;
	};

	enum class Ease { Default, Out, Join, Ring, Linear };

	struct Region
	{
		std::string id;
		Rect rect;				// 整个控件
		Rect visible;			// 没被裁掉的部分
		std::function<void()> click;
		std::function<void()> doubleClick;
		std::function<void(const Point&)> drag;		// 按下和按住拖动时
		std::function<void()> lift;					// 按住并拖起来时，里面调用 ui.drag.Lift
		std::function<void(const Point&)> menu;		// 按右键
		std::function<void(int)> step;				// 键盘左右键
		Glide* scroll = nullptr;					// 所在的滚动区
		Rect viewport;
		Field* field = nullptr;
		bool saveShortcut = false;
		bool focusable = true;
		bool keepFocus = false;			// 点它时输入框不失去焦点
	};

	struct InputStyle
	{
		vl::WString placeholder;
		bool error = false;
		double left = 14, right = 14;	// 文字离两边的距离
		double radius = radius::Input;
		bool focusRing = true;
		bool leftToRight = false;
		bool frameless = false, preview = false;
		const Color* fill = nullptr;	// 默认是输入框的底色
	};

	// 界面每次更新分两遍：先布局，登记能点的区域、摆好输入框、推进动画；再用同样的代码画出来
	class Ui
	{
	public:
		Ui(vl::presentation::compositions::GuiGraphicsComposition* _container, std::function<void()> _build, std::function<void()> _buildTop);

#ifdef _WIN32
		std::function<bool(const vl::WString&)> copy;
		bool IsComposing() const;
#endif
		std::function<ClipboardPaste(bool)> paste = SystemClipboard::ReadForPaste;
		Canvas canvas;
		const Palette* palette = nullptr;
		double now = 0;				// 毫秒
		bool drawing = false;
		// 淡入淡出期间关掉，只画不响应
		bool interactive = true;
		Rect window;

		// 需要更新界面时调用，下一次定时器到来时统一处理
		void Invalidate() { wake = 0; }
		// 当前时间，毫秒
		static double Time();
		// 由动画每帧调用
		void Tick(double time);
		void SetPalette(const Palette& value);
		// 立即布局一次
		void Layout();

		// ---- 动画
		// 数值变化时按时长和曲线过渡，相当于 CSS 的 transition。第一次出现时直接取目标值
		double Animate(const std::string& id, double target, double duration, Ease ease = Ease::Default);
		// 从 key 上次变化起经过的毫秒数，第一次出现时从 0 开始；total 之内每帧重绘
		double Elapsed(const std::string& id, int64_t key, double total);
		static double Curve(double t, Ease ease);
		// 过一段时间再重绘，用来画变化很慢的内容
		void WakeAfter(double milliseconds);

		// ---- 交互
		// 返回值只在接着填写其他属性时使用
		Region& Hit(const std::string& id, const Rect& rect, std::function<void()> click);
		// 拖动时都不算
		bool IsHovered(const std::string& id) const { return hovered == id; }
		bool IsMouseIn(const Rect& rect) const { return rect.Contains(mouse); }
		// 正在用键盘移动焦点
		bool IsTabbing() const { return focusVisible; }
		// 这次点击按着 ⌘（macOS）或 Ctrl（Linux），表示多选
		bool IsCombining() const { return combining; }
		void Focus(const std::string& id);
		// 在滚动区里时滚到看得见的地方
		void Reveal(const std::string& id);
		bool IsFocused(const std::string& id) const { return focused == id; }
		// 清掉键盘焦点
		void ReleaseFocus();
		// 按 Esc 时调用，布局时登记，后登记的优先
		void OnEscape(std::function<void()> action);
		// 之前登记的控件不再接收键盘和滚轮，弹出菜单时用
		void BeginModal();

		// ---- 拖放
		Drag drag;
		// 拖动时登记能放下的地方，被裁掉的部分不算
		void DropTarget(const std::string& id, const Rect& rect, std::function<void()> drop);

		// ---- 容器
		void PushClip(const Rect& rect, double radius = 0);
		void PopClip();
		// 返回内容顶边的 y 坐标，EndScroll 时给出内容底边
		double BeginScroll(const std::string& id, const Rect& viewport);
		void EndScroll(double bottom);

		// ---- 控件
		static double Baseline(double top, double line, double size);
		void Text(const vl::WString& text, double x, double top, double line, const TextStyle& style, double maxWidth = 1e6);
		void TextCenter(const vl::WString& text, double center, double top, double line, const TextStyle& style, double maxWidth = 1e6);
		void TextRight(const vl::WString& text, double right, double top, double line, const TextStyle& style);
		// 折行，返回占用的高度
		double TextBlock(const vl::WString& text, double x, double top, double width, double line, const TextStyle& style, bool center = false);
		void Box(const Rect& rect, double radius, const Color& fill);
		void Box(const Rect& rect, double radius, const Color& fill, const Color& border);
		void DashedBorder(const Rect& rect, double radius, const Color& color);
		void IconButton(const std::string& id, double x, double y, Icon icon, const Color& background, std::function<void()> click);
		// 返回宽度。x 是右边还是左边由 alignRight 决定
		double Button(const std::string& id, double x, double y, const vl::WString& text, bool primary, std::function<void()> click, bool alignRight = false, double height = 44, bool active = false);
		// 用键盘移到这个控件上时画出焦点框
		void FocusRing(const std::string& id, const Rect& rect, double radius);
		void Input(const std::string& id, Field& field, const Rect& rect, const InputStyle& style = {});

		// 顶层只在有内容时接收鼠标，每次布局由各处内容给出自己的范围，合并后生效
		void SetTopBounds(const Rect& bounds);

	private:
		friend class Field;
		friend struct WindowTest;

		struct Transition
		{
			double from, to, start, duration;
			Ease ease;
			bool used;
		};

		struct Clock
		{
			int64_t key;
			double start;
			bool used;
		};

		struct Scroll
		{
			std::string id;
			Rect viewport;
			Glide* glide;
			double offset;		// 取整到物理像素的位置
			bool dropping = false;	// 里面有能放下的地方
		};

		struct Surface
		{
			vl::presentation::compositions::GuiBoundsComposition* composition;
			std::function<void()> build;
		};

		void Attach(Surface& surface);
		void Draw(Surface& surface, void* context);
		Region* FindRegion(const std::string& id);
		void MouseMove(const Point& p);
		void RightMouseDown(const Point& p);
		// 拖到边缘时自动滚动
		void ScrollWhileDragging();
		void MouseDown(const Point& p);
		void MouseUp(const Point& p);
		void DoubleClick(const Point& p);
		Glide* FindScroll(const Point& p);
		void Wheel(const Point& p, double delta);
		bool KeyDown(const vl::presentation::NativeWindowKeyInfo& arguments);

		vl::presentation::compositions::GuiGraphicsComposition* container;
		vl::presentation::controls::GuiControl* keyboard = nullptr;		// 没有输入框得到焦点时接收按键
		Surface base, top;
		std::vector<Field*> fields;
		std::vector<Region> regions;
		Region ignored;
		std::vector<Rect> clips;
		std::vector<Scroll> scrolls;		// 本次布局里的全部滚动区
		std::vector<size_t> openScrolls;
		size_t modalScroll = 0;				// 从这一个开始才响应滚轮
		std::map<std::string, Glide> glides;
		bool gliding = false;				// 本次布局里有滚动动画
		std::map<std::string, Transition> transitions;
		std::map<std::string, Clock> clocks;
		double wake = 0;
		Point mouse{ -1, -1 };
		std::string hovered, pressed, focused;
		std::vector<std::function<void()>> escapes;
		Rect topBounds;
		double dragTime = 0;				// 上次自动滚动的时间
		bool combining = false;
		bool backHeld = false;				// 退格按下后还没有松开
		bool braked = false, brakedBefore = false;	// 最近两次按下是否只用来刹车
		bool focusVisible = false;
	};
}
