#pragma once
#include "Ui.h"
#include "ViewModel/GacPass.h"

namespace view
{
	// 输入标签名，下面列出可选的标签，没有同名的可以新建
	class TagInput
	{
	public:
		TagInput(Ui& _ui, vl::Ptr<gacpass::ITagViewModel> _tags);

		static constexpr double Width = 130, Height = 28;

		struct Draft
		{
			std::vector<gacpass::Tag> own;
			std::function<void()> changed;
			double bottom = 0;
		};

		// owner 区分用在哪里。不列出 code 已有的标签，code 为空时全部列出。选定后调用 pick，参数是标签的 id
		void Open(const std::string& _owner, vl::Ptr<gacpass::ICode> _code, std::function<void(const vl::WString&)> _pick, Draft* _draft = nullptr);
		void Close();
		bool IsOpen(const std::string& _owner) const { return open && owner == _owner; }
		// 选完一个接着选
		void Restart();

		// 还没有输入时按退格
		std::function<void()> erase;

		void Build(double x, double y);
		void BuildTop();

	private:
		struct Option
		{
			gacpass::Tag tag;		// 没有 id 表示用输入的名称新建
			vl::WString group;		// 所在分组的名称
		};

		std::vector<Option> GetOptions();
		void AcceptTypedName();
		// id 为空时用输入的名称新建
		void Pick(vl::WString id);

		Ui& ui;
		vl::Ptr<gacpass::ITagViewModel> tags;
		Field field;
		Draft* draft = nullptr;
		bool open = false;
		std::string owner;
		vl::Ptr<gacpass::ICode> code;
		std::function<void(const vl::WString&)> pick;
		std::vector<Option> options;	// 画面上列出的
		size_t current = 0;		// 方向键选中的
		Rect box;
	};
}
