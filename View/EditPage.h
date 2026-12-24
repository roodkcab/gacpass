#pragma once
#include "Toast.h"
#include "Ui.h"
#include "ViewModel/GacPass.h"

namespace view
{
	// 新增和编辑条目，从右侧滑入盖住详情
	class EditPage
	{
	public:
		EditPage(Ui& _ui, Toast& _toast, vl::Ptr<gacpass::ICodeBookViewModel> _viewModel);

		// code 为空表示新增
		void Open(vl::Ptr<gacpass::ICode> code);
		void Close();
		// 立即关闭，锁定时用
		void Clear();
		bool IsOpen() const { return open; }

		// 滑到哪里了，返回页面左边界的 x 坐标
		double GetLeft(const Rect& area);
		void Build(const Rect& area);
		// 展开的下拉列表，画在输入框上面
		void BuildTop();

	private:
		// 只写回改过的内容，输入框显示不了的字符不会因此丢掉
		struct Input
		{
			Field field;
			vl::WString original;

			Input(Ui& ui, Font font, int size) : field(ui, font, size) {}
			void Load(const vl::WString& text);
			bool IsChanged() { return field.GetText() != original; }
		};

		struct Reference
		{
			vl::Ptr<gacpass::IReference> reference;
			gacpass::HostType type;
			Input* input;
		};

		void AddReference(vl::Ptr<gacpass::IReference> reference);
		void Save();
		void Roll();
		double BuildInput(const std::string& id, const vl::WString& label, Input& input, double x, double y, double width, const InputStyle& style = {});
		double BuildReferences(double x, double y, double width);
		void BuildGenerator(double x, double y, double width);
		void Slider(const std::string& id, const vl::WString& label, const Rect& rect, vl::vint minimum, vl::vint maximum, vl::vint& value);

		Ui& ui;
		Toast& toast;
		vl::Ptr<gacpass::ICodeBookViewModel> viewModel;
		vl::Ptr<gacpass::IEditCodeViewModel> edit;
		bool open = false, isNew = false, titleMissing = false;
		Input title, username, password, key;
		std::vector<std::unique_ptr<Input>> contents;	// 每个网址一个，关掉后留着重用
		std::vector<Reference> references;

		bool generating = false;
		vl::vint length = 20, special = 3;
		vl::WString generated;
		int64_t rolls = 0;

		int selecting = -1;		// 正在选类型的网址
		Rect selectBox;
	};
}
