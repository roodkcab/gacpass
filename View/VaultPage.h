#pragma once
#include "EntryTags.h"
#include "LocalizedText.h"
#include "Silk.h"

namespace view
{
	// 密码里字母、数字、符号用不同颜色
	const Color& GetCharColor(const Palette& palette, wchar_t c);
	// 条目头像的底色按 id 选，首字取自名称
	size_t GetTile(const std::string& id);
	vl::WString GetInitial(const vl::WString& title);
	void DrawTile(Ui& ui, const Rect& rect, double radius, double size, size_t tile, const vl::WString& initial);

	struct EntryLayout
	{
		static constexpr double Top = 78, Tile = 72, Title = 90, Tags = 18, BelowTags = 20;
		static constexpr double Row = 69, Inset = 19, Gap = 14, Label = 20, Value = 26;
		double x, width;
		EntryLayout(const Ui& ui, const Rect& area);
	};
	void DrawCountdown(Ui& ui, Point center, double radius, double remaining, double urgent);

	// 主界面的列表和详情
	class VaultPage
	{
	public:
		VaultPage(Ui& _ui, Toast& _toast, EntryTags& _entryTags, vl::Ptr<gacpass::ICodeBookViewModel> _viewModel, vl::Ptr<gacpass::ITagViewModel> _tags);

		std::function<void()> addEntry;
		std::function<void()> editEntry;
		// 用户改选了条目
		std::function<void(std::function<void()>)> select;
		bool adding = false;

		// 从 ViewModel 取出要显示的内容
		void Reload();
		// 锁定时立即丢掉全部内容，只剩空的界面淡出
		void Clear();

		// 窄窗口里详情单独占一屏
		void ShowDetail(bool value);

		// silk 决定各部分的不透明度；coverList、coverDetail 是右侧滑入的页面的左边界，被它盖住的部分不响应
		void Build(const Rect& area, const Silk& silk, double alpha, double coverList, double coverDetail);
		// 解锁动画按这个顺序走线，坐标是最近一次布局的结果
		std::vector<Silk::Stop> GetStops() const;

	private:
		friend struct WindowTest;
		struct Row
		{
			vl::WString id, title, username, code, initial;
			size_t tile = 0;
			std::vector<gacpass::Tag> tags;
		};

		struct Detail : Row
		{
			vl::Ptr<gacpass::ICode> source;
			vl::WString password;
			bool totp = false;
			std::vector<vl::WString> references;
			std::vector<gacpass::Change> history;
		};

		void BuildList(const Rect& area, double cover);
		void BuildDetail(const Rect& area);
		double BuildCard(double x, double y, double width);
		double BuildReferences(double x, double y, double width);
		double BuildHistory(double x, double y, double width);
		void Part(const std::string& name);
		void AddStop(const std::string& part, const Rect& rect, double radius);
		void CopyButton(const std::string& id, double x, double y, const vl::WString& text, i18n::Id name);
		void Copy(const std::string& id, const vl::WString& text, i18n::Id name);
		void Secret(double x, double y, double width, const std::vector<vl::WString>& lines);
		vl::WString GetShownPassword();
		void Select(const vl::WString& id);

		Ui& ui;
		Toast& toast;
		EntryTags& entryTags;
		vl::Ptr<gacpass::ICodeBookViewModel> viewModel;
		vl::Ptr<gacpass::ITagViewModel> tags;
		Field search;

		bool loaded = false;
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
