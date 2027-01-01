#pragma once
#include "Glide.h"
#include "LocalizedText.h"
#include "Theme.h"
#include "Vlpp.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vl::presentation
{
	class INativeWindow;
}

namespace view
{
	struct Point
	{
		double x = 0, y = 0;
	};

	struct Rect
	{
		double x = 0, y = 0, w = 0, h = 0;

		double Right() const { return x + w; }
		double Bottom() const { return y + h; }
		Point Center() const { return { x + w / 2, y + h / 2 }; }
		bool Contains(const Point& p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }
		bool Empty() const { return w <= 0 || h <= 0; }
		Rect Inset(double d) const { return { x + d, y + d, w - d * 2, h - d * 2 }; }
		Rect Intersect(const Rect& other) const;
	};

	// 只由移动、直线、三次贝塞尔曲线组成
	class Path
	{
	public:
		struct Command
		{
			char type;		// M L C Z
			Point points[3];
		};

		std::vector<Command> commands;

		Path& Move(double x, double y);
		Path& Line(double x, double y);
		Path& Curve(double x1, double y1, double x2, double y2, double x, double y);
		Path& Close();
		// 弧度，y 向下时正方向为顺时针；接在已有路径后面时先连一条直线
		Path& Arc(double cx, double cy, double r, double from, double to);

		static Path Box(const Rect& r);
		static Path Round(const Rect& r, double radius);
		static Path Circle(double cx, double cy, double r);
	};

	enum class Font { Regular, Medium, SemiBold, Mono, MonoMedium };

	// Prefix each displayed line, including continuations that begin with Arabic.
	inline vl::WString LeftToRight(const vl::WString& line)
	{
		// Anchor URL components even when punctuation separates two RTL runs.
		std::wstring display(1, L'\u200e');
		for (auto c : std::wstring_view(line.Buffer(), line.Length()))
		{
			if (c >= L'0' && c <= L'9' && display.back() >= 0x0600 && display.back() <= 0x06ff)
				display += L'\u200e';
			display += c;
			if (std::wstring_view(L"./:@?#&=").find(c) != std::wstring_view::npos) display += L'\u200e';
		}
		return vl::WString::CopyFrom(display.data(), display.size());
	}

	struct TextStyle
	{
		Font font = Font::Regular;
		double size = 14;
		Color color;
		double spacing = 0;		// 字距，以字号为单位

		// Direction belongs to the text run, never to its control or coordinates.
		bool RightToLeft(const vl::WString& text) const
		{
			if (text.Buffer()[0] == L'\u200e' || font == Font::Mono || font == Font::MonoMedium ||
				i18n::locales[static_cast<size_t>(i18n::Current())].direction != i18n::Direction::RightToLeft) return false;
			for (auto c : std::wstring_view(text.Buffer(), text.Length()))
				if ((c >= 0x0620 && c <= 0x064a) || (c >= 0x066e && c <= 0x06d3)) return true;
			return false;
		}
	};

	// Don't split a UTF-16 surrogate pair when wrapping, revealing or taking initials.
	inline vl::vint TextBoundary(const vl::WString& text, vl::vint end)
	{
		if constexpr (sizeof(wchar_t) == 2)
		{
			if (end > 0 && end < text.Length() && text[end] >= 0xdc00 && text[end] <= 0xdfff) return end + 1;
		}
		return end;
	}

	// 单色，或沿 from 到 to 的线性渐变
	struct Paint
	{
		Color color;
		bool gradient = false;
		Point from, to;
		Color end;

		Paint(const Color& _color) : color(_color) {}
		Paint(const Point& _from, const Color& _color, const Point& _to, const Color& _end)
			: color(_color), gradient(true), from(_from), to(_to), end(_end) {}
	};

	// 在 GacUI 给的 cairo、Direct2D 或 Core Graphics 上下文里画矢量图形和文字，坐标是窗口内的逻辑像素
	class Canvas
	{
	public:
		Canvas();
		~Canvas();

		// 只在本进程内注册字体，不装进系统。失败时退回系统字体
		static bool LoadFonts(const std::filesystem::path& dir);

		// 没有上下文时只能测量文字，画图无效果
		void Begin(void* context);
		void End();

		// 一个逻辑像素对应几个物理像素，第一次画之前是 1
		double scale = 1;

		// 乘到之后所有颜色上，用来做淡入淡出
		double alpha = 1;

		void Save();
		void Restore();
		void Translate(double x, double y);
		void Scale(double s);
		void Clip(const Path& path);
		void Fill(const Path& path, const Color& color);
		// 线头和转角都是圆的
		void Stroke(const Path& path, const Paint& paint, double width);

		double Measure(const vl::WString& text, const TextStyle& style);
		// 从行的顶边到基线。中文字体的上伸部分可能比 Geist 高
		double Ascent(const vl::WString& text, const TextStyle& style);
		// 超过 maxWidth 时末尾用省略号
		void Text(const vl::WString& text, double x, double baseline, const TextStyle& style, double maxWidth = 1e6);
		// 任意字符之间都可以换行
		std::vector<vl::WString> Wrap(const vl::WString& text, const TextStyle& style, double width, bool words = false);

	private:
		struct Impl;
		std::unique_ptr<Impl> impl;
	};

	// 用户在系统里开了“减弱动态效果”
	bool ReduceMotion();
	// 正在处理的滚动事件来自滚轮还是触控板。Linux 一律按滚轮处理
	Glide::Source GetScrollSource(double delta);
	// 正在处理的按键是不是按住不放产生的。Linux 上不会自动重复，总是 false
	bool IsKeyRepeat(bool repeat);
	// 滚动动画期间调快界面定时器。Linux 的刷新由合成器决定，不用调
	void SetFastTimer(bool fast);
	// 让系统画的标题栏跟随深浅色
	void SetSystemAppearance(vl::presentation::INativeWindow*, bool dark);
	// 窗口即将最小化时用 true 调用，返回后立即显示新画面；还原后用 false 调用。返回值销毁后不再调用
	std::shared_ptr<void> OnMinimize(vl::presentation::INativeWindow*, std::function<void(bool)> handler);
	// 输入框得到或失去焦点时调用，丢掉没上完的字。password 表示密码框得到焦点：只收英文输入源，
	// 窗口在前台时打开安全键盘输入。Windows 只禁用密码框的输入法
	void SetFieldFocus(vl::presentation::INativeWindow* window, bool password);
}
