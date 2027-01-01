#pragma once
#include "TagInput.h"
#include "TagUndo.h"
#include "ViewModel/GacPass.h"

namespace view
{
	// 列表和详情里与标签有关的部分：当前筛选、选中的多个条目、条目上的标签
	class EntryTags
	{
	public:
		// 拖着的是条目时 ui.drag 的种类
		static constexpr const char* DragKind = "entries";

		EntryTags(Ui& _ui, TagUndo& _undo, vl::Ptr<gacpass::ICodeBookViewModel> _codeBook, vl::Ptr<gacpass::ITagViewModel> _tags);

		// visible 是列表里现有的条目，不在里面的不再选中
		void Reload(const std::vector<vl::WString>& visible);
		void Clear();

		bool IsSelected(const vl::WString& id) const;
		void Toggle(const vl::WString& id);
		void ClearSelection();
		// 开始拖一个条目，它是选中的就连其他选中的一起拖
		void Lift(const vl::WString& id, const vl::WString& title);
		// 拖着的条目放到标签上
		void Drop(const vl::WString& tagId);

		// 列表每行右侧的色点，右端在 right，返回占用的宽度
		double DrawDots(const std::vector<gacpass::Tag>& tags, double right, double centerY);
		// 当前筛选和多选的操作，返回占用的高度，都没有时是 0
		double BuildBar(double x, double y, double width);
		// 详情标题下的标签，返回占用的高度
		double BuildChips(vl::Ptr<gacpass::ICode> code, const std::vector<gacpass::Tag>& tags, double x, double y, double width, TagInput::Draft* draft = nullptr);
		void CloseInput() { input.Close(); }
		std::function<void(std::function<void()>)> filter;
		void BuildTop() { input.BuildTop(); }

	private:
		// 从左往右放，放不下时换行
		struct Flow
		{
			double left, right, x, y;

			Point Place(double width);
			double GetBottom() const;
		};

		void Chip(const std::string& id, Flow& flow, const vl::WString& text, const Color& background, const Color& color, std::function<void()> remove);
		void AddButton(const std::string& id, Flow& flow, const vl::WString& text, std::function<void()> click);
		void Label(Flow& flow, const vl::WString& text);
		void Apply(const std::vector<vl::WString>& ids, const vl::WString& tagId);

		Ui& ui;
		TagUndo& undo;
		vl::Ptr<gacpass::ICodeBookViewModel> codeBook;
		vl::Ptr<gacpass::ITagViewModel> tags;
		TagInput input;
		std::vector<vl::WString> selected, dragged;

		// 当前筛选
		std::vector<gacpass::Tag> filterTags;
		vl::WString filterGroup;
		bool untagged = false;
	};
}
