#pragma once
#include "EntryTags.h"
#include "Menu.h"
#include "Silk.h"

namespace view
{
	// 左侧栏：全部、标签和分组、设备，窗口窄时只剩一列图标
	class Sidebar
	{
	public:
		Sidebar(Ui& _ui, Toast& _toast, Menu& _menu, TagUndo& _undo, EntryTags& _entries, vl::Ptr<gacpass::ITagViewModel> _tags);

		// 回到条目列表，返回之前是不是被别的页面盖着
		std::function<void(bool, std::function<void()>)> showEntries;
		std::function<void()> openDevices, toggleTheme, lock, openSettings;

		// 从 ViewModel 取出要显示的内容
		void Reload();
		// 立即丢掉标签名，锁定时用
		void Clear();

		void Build(bool devicesShown, vl::vint deviceCount);
		// 窄的时候改名的输入框放不进侧栏，盖在页面上
		void BuildOverlay();
		// 窄的时候鼠标所指标签的全名
		void BuildTop();
		// 解锁动画在选中的那一行下面走线，坐标是最近一次布局的结果
		Silk::Stop GetStop() const;

	private:
		// 正在输入名称的标签或分组
		struct Editing
		{
			enum class Kind { None, NewTag, NewGroup, RenameTag, RenameGroup };

			Kind kind = Kind::None;
			vl::WString id;			// 改名的对象；新建标签时是所在的分组；新建分组时是要移进去的标签
		};

		bool IsWide() const;
		bool IsEditing(Editing::Kind kind, const vl::WString& id) const { return editing.kind == kind && editing.id == id; }
		void Edit(Editing::Kind kind, const vl::WString& id, const vl::WString& name = L"");
		void Commit();
		// on 表示只按它筛选，再点就是取消
		void Show(bool on, std::function<void()> action);
		void OpenTagMenu(const vl::WString& id, const std::string& owner, const Rect& rect);
		void OpenGroupMenu(const vl::WString& id, const std::string& owner, const Rect& rect);
		void OpenNewMenu(const Rect& rect);

		void BuildTree(const Rect& viewport, bool highlight);
		void BuildFooter(bool devicesShown, vl::vint deviceCount);
		// 下一行的位置，上面的行变多变少时滑过去
		Rect Next(const std::string& id, double height, double margin = 0);
		// 底色和焦点框，返回文字颜色。current 表示正按它筛选
		Color Background(const std::string& id, const Rect& rect, bool current, bool hovered);
		void DropMark(const std::string& id, const Rect& rect);
		void Tile(const Rect& rect, const vl::WString& text, const Color& background, const Color& color);
		void PlainRow(const std::string& id, const Rect& rect, const vl::WString& name, vl::vint count, bool current, std::function<void()> click, bool dashed = false);
		void AddRow(const std::string& id, const Rect& rect, const vl::WString& name, std::function<void()> click);
		void TagRow(size_t index, bool highlight);
		void GroupRow(const gacpass::TagGroup& group, bool highlight);
		void DashedTile(const Rect& rect);
		void EditRow(const Rect& rect);
		void EditBox(const Rect& box);
		// 返回“⋯”是否显示
		bool MoreButton(const std::string& owner, const Rect& rect, std::function<void(const std::string&, const Rect&)> open);
		void Hint(const std::string& id, const Rect& rect, const vl::WString& text);
		void DropTag(const std::string& id, const Rect& rect, const vl::WString& group, const vl::WString& before);

		Ui& ui;
		Toast& toast;
		Menu& menu;
		TagUndo& undo;
		EntryTags& entries;
		vl::Ptr<gacpass::ITagViewModel> tags;
		Field field;
		Editing editing;
		vl::WString dragged;		// 正在拖的标签

		std::vector<gacpass::Tag> rows;
		std::vector<gacpass::TagGroup> groups;
		gacpass::TagFilter filter;
		vl::vint total = 0, untagged = 0;

		double top = 0, offset = 0;		// 布局时用，树的顶边和下一行的位置
		Rect selected, editRow;
		vl::WString hint;
		Rect hintRow;
	};
}
