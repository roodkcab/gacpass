#pragma once
#include "Session.h"
#include <optional>

// 标签、分组和按标签筛选。条目列表由 CodeBookViewModel 管，它按这里的条件决定显示哪些
class TagViewModel : public vl::Object, public virtual gacpass::ITagViewModel
{
private:
	// 还能撤销的操作：只改了界面上的样子，尚未写库
	struct Pending
	{
		enum class Kind { RemoveTag, MergeTag, RemoveGroup, TagCodes };
		Kind kind;
		std::string id;						// 标签，解散时是分组
		std::string target;					// 合并到的标签
		std::vector<std::string> entries;	// 要加标签的条目
		vl::WString label;
		int64_t since;
	};

	vl::Ptr<Session> session;
	std::vector<gacpass::Tag> tags;
	std::vector<gacpass::TagGroup> groups;
	std::map<std::string, std::set<std::string>> entryTags;		// 每个条目的标签，没有标签的条目也在内
	std::string removing;			// 等待撤销删除的条目，不计入条目数
	gacpass::TagFilter filter;
	std::optional<Pending> pending;
	vl::WString error;

	void Load();
	// 执行后重新读取，再通知界面。返回是否成功
	bool Update(const std::function<void(Vault&)>& action);
	// 让等待撤销的操作生效，没写成时返回 false
	bool Commit();
	// 先让之前的操作生效，再写库。标签和分组会重新读取，参数可能就引用着旧的内容，action 只能用事先复制好的
	void Write(const std::function<void(Vault&)>& action);
	void Defer(Pending::Kind kind, const vl::WString& id, const vl::WString& target, std::vector<std::string> entries, const vl::WString& label);
	void Merge(const vl::WString& id, const gacpass::Tag& target);
	const std::set<std::string>& TagsOf(const std::string& entryId);
	const gacpass::Tag* Find(const vl::WString& id);
	// 分组已删除时返回空，按不分组算
	vl::WString ScopeOf(const vl::WString& group);
	const gacpass::Tag* FindName(const vl::WString& name, const vl::WString& group, const vl::WString& except = {});

public:
	static constexpr int64_t UndoSeconds = 6;

	TagViewModel(vl::Ptr<Session> _session);
	// 由定时器调用，到时间就真正写库
	void CheckTime();
	// 条目增减后调用；entryId 是等待撤销删除的条目
	void Refresh(const std::string& entryId = {});
	bool IsVisible(const std::string& entryId);
	// text 是“标签”或“分组/标签”，条目有没有名称包含它的标签，不分大小写
	bool HasTagNamed(const std::string& entryId, const vl::WString& text);

	const std::vector<gacpass::Tag>& GetTags()override;
	const std::vector<gacpass::TagGroup>& GetGroups()override;
	vl::vint GetTotalCount()override;
	vl::vint GetUntaggedCount()override;
	std::vector<gacpass::Tag> GetCodeTags(vl::Ptr<gacpass::ICode> code)override;

	const gacpass::TagFilter& GetFilter()override;
	void ShowAll()override;
	void ShowUntagged()override;
	void ShowTag(const vl::WString& id, bool combine)override;
	void ShowGroup(const vl::WString& id)override;

	std::vector<gacpass::Tag> Suggest(const vl::WString& text, vl::Ptr<gacpass::ICode> code)override;
	gacpass::Tag DraftTag(const vl::WString& text, const std::vector<gacpass::Tag>& pending)override;
	bool IsNewName(const vl::WString& text)override;
	bool HasTag(const vl::WString& name, const vl::WString& group)override;
	vl::WString AddTag(const vl::WString& name, const vl::WString& group)override;
	void RenameTag(const vl::WString& id, const vl::WString& name)override;
	void SetTagColor(const vl::WString& id, vl::vint color)override;
	void MoveTag(const vl::WString& id, const vl::WString& group, const vl::WString& before)override;
	void RemoveTag(const vl::WString& id)override;
	void SetTagged(vl::Ptr<gacpass::ICode> code, const vl::WString& id, bool tagged)override;
	void TagCodes(const std::vector<vl::Ptr<gacpass::ICode>>& codes, const vl::WString& id)override;

	vl::WString AddGroup(const vl::WString& name)override;
	void RenameGroup(const vl::WString& id, const vl::WString& name)override;
	void MoveGroup(const vl::WString& id, bool up)override;
	void SetCollapsed(const vl::WString& id, bool collapsed)override;
	void RemoveGroup(const vl::WString& id)override;

	vl::WString GetUndoMessage()override;
	void Undo()override;
	vl::WString GetError()override;
};
