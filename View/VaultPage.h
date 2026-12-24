#pragma once
#include "Silk.h"
#include "Toast.h"
#include "Ui.h"
#include "ViewModel/GacPass.h"

namespace view
{
	// 密码里字母、数字、符号用不同颜色
	const Color& GetCharColor(const Palette& palette, wchar_t c);
	// 条目头像的底色按 id 选，首字取自名称
	size_t GetTile(const std::string& id);
	vl::WString GetInitial(const vl::WString& title);
	void DrawTile(Ui& ui, const Rect& rect, double radius, double size, size_t tile, const vl::WString& initial);

	// 主界面的列表和详情
	class VaultPage
	{
	public:
		VaultPage(Ui& _ui, Toast& _toast, vl::Ptr<gacpass::ICodeBookViewModel> _viewModel);

		std::function<void()> addEntry;
		std::function<void()> editEntry;
		// 用户改选了条目
		std::function<void()> select;

		// 从 ViewModel 取出要显示的内容。锁定后仍按最后的内容淡出，所以不直接引用 ViewModel
		void Reload();
		// 锁定时立即丢掉密码；淡出结束后丢掉其余内容
		void HidePassword();
		void Clear();

		// 窄窗口里详情单独占一屏
		void ShowDetail(bool value);

		// silk 决定各部分的不透明度；coverList、coverDetail 是右侧滑入的页面的左边界，被它盖住的部分不响应
		void Build(const Rect& area, const Silk& silk, double alpha, double coverList, double coverDetail);
		// 解锁动画按这个顺序走线，坐标是最近一次布局的结果
		std::vector<Silk::Stop> GetStops() const;

	private:
		struct Row
		{
			vl::WString id, title, username, code, initial;
			size_t tile = 0;
		};

		struct Detail : Row
		{
			vl::WString password;
			bool totp = false;
			std::vector<std::pair<vl::WString, vl::WString>> references;	// 网址，类型
			std::vector<gacpass::Change> history;
		};

		void BuildList(const Rect& area, double cover);
		void BuildDetail(const Rect& area);
		double BuildCard(double x, double y, double width);
		double BuildReferences(double x, double y, double width);
		double BuildHistory(double x, double y, double width);
		void Part(const std::string& name);
		void AddStop(const std::string& part, const Rect& rect, double radius);
		void CopyButton(const std::string& id, double x, double y, const vl::WString& text, const vl::WString& name);
		void Copy(const std::string& id, const vl::WString& text, const vl::WString& name);
		void Secret(double x, double y, double width, const std::vector<vl::WString>& lines);
		vl::WString GetShownPassword();
		void Select(const vl::WString& id);

		Ui& ui;
		Toast& toast;
		vl::Ptr<gacpass::ICodeBookViewModel> viewModel;
		Field search;

		std::vector<Row> rows;
		Detail detail;
		bool detailShown = false;
		int64_t period = 0;			// 验证码属于哪个 30 秒
		int64_t visits = 0;			// 每次换条目加一
		bool passwordShown = false;
		int64_t reveals = 0;
		bool historyShown = false;
		std::string copied;
		int64_t copies = 0;
		double copiedAt = 0;

		// 只在 Build 期间有效
		const Silk* silk = nullptr;
		double alpha = 1;
		Rect panel;
		std::vector<Silk::Stop> stops;
	};
}
