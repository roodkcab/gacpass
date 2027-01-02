#include "Test.h"
#include "View/Summon.h"
#include "Utf8.h"
#include "ViewModel/CodeBookViewModel.h"
#include "ViewModel/Code.h"
#include "ViewModel/ViewModel.h"
#include <algorithm>

using namespace vl;
using namespace vl::collections;

namespace
{
	int64_t now = 1000;

	struct FakeClipboard : public Object, public IClipboard
	{
		WString text;
		WString Read()override { return text; }
		bool Write(const WString& value)override { text = value; return true; }
	};

	// 注册并登录，走界面用的同一套 ViewModel
	struct App
	{
		TempDir dir;
		Ptr<Session> session = Ptr(new Session(dir, [] { return now; }));
		Ptr<FakeClipboard> clipboard = Ptr(new FakeClipboard);
		Ptr<ViewModel> viewModel = Ptr(new ViewModel(session, clipboard));
		Ptr<gacpass::IRegisterViewModel> registration = viewModel->GetRegisterViewModel();
		Ptr<gacpass::ILoginViewModel> login = viewModel->GetLoginViewModel();
		Ptr<gacpass::ICodeBookViewModel> codeBook = viewModel->GetCodeBookViewModel();
		Ptr<gacpass::ITagViewModel> tags = viewModel->GetTagViewModel();

		void Register(const wchar_t* password)
		{
			registration->SetPassword(password);
			registration->SetConfirmPassword(password);
			registration->Register();
		}

		void Login(const wchar_t* password)
		{
			login->SetPassword(password);
			login->Login();
		}

		void Add(const wchar_t* title, const wchar_t* website)
		{
			auto edit = codeBook->CreateEditCodeViewModel();
			edit->GetCode()->SetTitle(title);
			edit->GetCode()->SetPassword(L"密码🔑");
			edit->GetCode()->AddReference();
			auto reference = GetLazyList<Ptr<gacpass::IReference>>(edit->GetCode()->GetReferences()).First();
			reference->SetContent(website);
			codeBook->AddCode(edit->GetCode());
		}

		std::string Titles()
		{
			std::string result;
			for (auto code : GetLazyList<Ptr<gacpass::ICode>>(codeBook->GetCodes())) result += ToUtf8(code->GetTitle()) + ",";
			return result;
		}

		Ptr<gacpass::ICode> Find(const wchar_t* title)
		{
			for (auto code : GetLazyList<Ptr<gacpass::ICode>>(codeBook->GetCodes())) if (code->GetTitle() == title) return code;
			throw std::runtime_error("no such code");
		}
	};
}

TEST(Register_and_login)
{
	App app;
	CHECK_EQ(app.registration->GetMainPasswordSet(), false);
	app.Register(L"weak");
	CHECK_EQ(app.registration->GetMainPasswordSet(), false);
	app.Register(L"Master-1");
	CHECK_EQ(app.registration->GetMainPasswordSet(), true);
	CHECK_EQ(app.login->GetLoggedIn(), false);

	app.Login(L"Master-2");
	CHECK_EQ(app.login->GetLoggedIn(), false);
	CHECK_EQ(ToUtf8(app.login->GetError()), "Wrong password.");
	app.Login(L"Master-1");
	CHECK_EQ(app.login->GetLoggedIn(), true);
	CHECK_EQ(ToUtf8(app.login->GetError()), "");
	CHECK_EQ(ToUtf8(app.login->GetPassword()), "");
}

TEST(Return_to_browser)
{
	App app;
	app.Register(L"Master-1");
	view::BrowserReturn browser(*app.login.Obj(), [] { return now; });
	int returns = 0;
	auto summon = [&] { browser.Arm([&] { returns++; }); };
	auto unlock = [&]
	{
		app.Login(L"Master-1");
		CHECK_EQ(app.login->GetLoggedIn(), true);
		app.codeBook->Lock();
	};
	summon();
	unlock();
	CHECK_EQ(returns, 1);
	unlock();
	CHECK_EQ(returns, 1);
	summon();
	app.Login(L"Master-2");
	CHECK_EQ(app.login->GetLoggedIn(), false);
	CHECK_EQ(returns, 1);
	unlock();
	CHECK_EQ(returns, 1);
	summon();
	now += 600;
	unlock();
	CHECK_EQ(returns, 1);
	summon();
	browser.Cancel();
	unlock();
	CHECK_EQ(returns, 1);
}

TEST(Draft_tags_commit_and_sync)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	auto& vault = app.session->GetVault();
	auto existing = app.tags->AddTag(L"Work", L"");
	auto draft = app.codeBook->CreateEditCodeViewModel()->GetCode();
	auto id = ToUtf8(draft->GetId());
	CHECK_EQ(id.empty(), false);
	draft->SetTitle(L"Example");
	std::vector<gacpass::Tag> tags{ app.tags->GetTags().front(), app.tags->DraftTag(L" Home ", {}) };
	draft->SetTagChanges({}, tags);
	CHECK_EQ(vault.ListTags().size(), 1u);
	CHECK_EQ(vault.List().size(), 0u);
	app.codeBook->AddCode(draft);
	CHECK_EQ(ToUtf8(app.codeBook->GetError()), "");
	CHECK_EQ(vault.List().front().id, id);
	CHECK_EQ(app.tags->GetCodeTags(app.codeBook->GetSelectedCode()).size(), 2u);

	TempDir peer;
	auto other = Vault::Create(peer, "Master-2");
	CHECK_EQ(other->Merge(vault.VersionsSince({})).changed, true);
	auto names = other->ListTags();
	CHECK_EQ(names.size(), 2u);
	CHECK_EQ(names[1].name, "Home");
	auto own = other->ListEntryTags().at(id);
	CHECK_EQ(own.size(), 2u);
	CHECK_EQ(own.contains(ToUtf8(existing)), true);
	CHECK_EQ(own.contains(names[1].id), true);

	auto edit = app.codeBook->CreateEditCodeViewModel()->GetCode();
	edit->Update(app.codeBook->GetSelectedCode());
	edit->SetTitle(L"Changed");
	auto before = app.tags->GetCodeTags(edit);
	edit->SetTagChanges(before, { before[1] });
	app.codeBook->UpdateCode(edit);
	CHECK_EQ(other->Merge(vault.VersionsSince(other->GetVersionVector())).changed, true);
	CHECK_EQ(other->ListEntryTags().at(id).contains(ToUtf8(existing)), false);
	CHECK_EQ(other->ListEntryTags().at(id).contains(names[1].id), true);
}

TEST(Draft_tag_failure_is_atomic)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	auto draft = app.codeBook->CreateEditCodeViewModel()->GetCode();
	draft->SetTitle(L"Example");
	auto created = app.tags->DraftTag(L"Temporary", {});
	draft->SetTagChanges({}, { created, { L"missing" } });
	app.codeBook->AddCode(draft);
	CHECK_EQ(ToUtf8(app.codeBook->GetError()), "This tag has been deleted on another device.");
	CHECK_EQ(app.session->GetVault().List().size(), 0u);
	CHECK_EQ(app.session->GetVault().ListTags().size(), 0u);
	draft->SetTagChanges({}, { created });
	app.codeBook->AddCode(draft);
	CHECK_EQ(ToUtf8(app.codeBook->GetError()), "");
	CHECK_EQ(app.session->GetVault().ListTags().size(), 1u);
	CHECK_EQ(app.session->GetVault().List().size(), 1u);
}

TEST(Unchanged_edit_is_read_only)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	app.Add(L" Name ", L"  ");
	auto& vault = app.session->GetVault();
	auto code = app.codeBook->GetSelectedCode();
	auto edit = app.codeBook->CreateEditCodeViewModel()->GetCode();
	edit->Update(code);
	auto history = app.codeBook->GetHistory(code);
	auto known = vault.GetVersionVector();
	auto count = vault.GetChangeCount();
	app.codeBook->UpdateCode(edit);
	CHECK_EQ(vault.GetChangeCount(), count);
	CHECK_EQ(vault.VersionsSince(known).size(), 0u);
	auto saved = app.codeBook->GetHistory(code);
	CHECK_EQ(saved.size(), history.size());
	CHECK_EQ(saved.front().time, history.front().time);
	CHECK_EQ(vault.List().front().references.front().content, "  ");
}

TEST(Add_edit_remove_search)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	app.Add(L"乙", L"b.example.com");
	app.Add(L"甲", L"a.example.org");
	CHECK_EQ(app.Titles(), "乙,甲,");

	// 与界面相同：先复制到编辑窗口，确定后提交
	auto edit = app.codeBook->CreateEditCodeViewModel();
	edit->GetCode()->Update(app.Find(L"乙"));
	edit->GetCode()->SetTitle(L"乙2");
	auto reference = GetLazyList<Ptr<gacpass::IReference>>(edit->GetCode()->GetReferences()).First();
	edit->GetCode()->RemoveReference(reference);
	edit->GetCode()->AddReference();
	GetLazyList<Ptr<gacpass::IReference>>(edit->GetCode()->GetReferences()).First()->SetContent(L"server.example.net");
	// 确定之前不影响列表
	CHECK_EQ(app.Titles(), "乙,甲,");
	app.codeBook->UpdateCode(edit->GetCode());
	CHECK_EQ(app.Titles(), "乙2,甲,");

	app.codeBook->SetSearch(L"example.com");
	CHECK_EQ(app.Titles(), "");
	app.codeBook->SetSearch(L"example.net");
	CHECK_EQ(app.Titles(), "乙2,");
	app.codeBook->SetSearch(L"");

	app.codeBook->RemoveCode(app.Find(L"甲"));
	CHECK_EQ(app.Titles(), "乙2,");

	app.codeBook->Lock();
	app.Login(L"Master-1");
	CHECK_EQ(app.Titles(), "乙2,");
	auto saved = app.Find(L"乙2");
	CHECK_EQ(ToUtf8(saved->GetPassword()), "密码🔑");
	CHECK_EQ(saved->GetReferences()->GetCount(), 1);
	CHECK_EQ(ToUtf8(GetLazyList<Ptr<gacpass::IReference>>(saved->GetReferences()).First()->GetContent()), "server.example.net");
}

TEST(Lock_clears_entries)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	app.Add(L"a", L"a.example.com");
	app.codeBook->SetSelectedCode(app.Find(L"a"));
	app.codeBook->SetSearch(L"example");
	auto edit = app.codeBook->CreateEditCodeViewModel();
	bool closing = false;
	edit->Closing.Add([&] { closing = true; });

	app.codeBook->Lock();
	CHECK_EQ(app.login->GetLoggedIn(), false);
	CHECK_EQ(app.Titles(), "");
	CHECK_EQ(app.codeBook->GetSelectedCode().Obj() == nullptr, true);
	CHECK_EQ(ToUtf8(app.codeBook->GetSearch()), "");
	CHECK_EQ(closing, true);

	// 锁定后的操作报错，不写入
	app.codeBook->AddCode(edit->GetCode());
	CHECK_EQ(ToUtf8(app.codeBook->GetError()), "The vault is locked.");
	app.Login(L"Master-1");
	CHECK_EQ(app.Titles(), "a,");
}

TEST(Idle_auto_lock)
{
	App app;
	app.Register(L"Master-1");
	now = 5000;
	app.Login(L"Master-1");
	now += 599;
	app.session->CheckIdle();
	CHECK_EQ(app.login->GetLoggedIn(), true);
	app.session->NotifyActivity();
	now += 599;
	app.session->CheckIdle();
	CHECK_EQ(app.login->GetLoggedIn(), true);
	now += 1;
	app.session->CheckIdle();
	CHECK_EQ(app.login->GetLoggedIn(), false);

	// 修改后立即生效，重新登录后仍有效
	app.Login(L"Master-1");
	auto settings = app.codeBook->CreateSettingsViewModel();
	CHECK_EQ(ToUtf8(settings->GetAutoLockMinutes()), "10");
	settings->SetAutoLockMinutes(L"abc");
	settings->SaveAutoLock();
	CHECK_EQ(ToUtf8(settings->GetMessage()), "Auto lock should be between 1 and 1440 minutes.");
	CHECK_EQ(settings->GetResult() == gacpass::SettingsResult::AutoLockFailed, true);
	settings->SetAutoLockMinutes(L"2");
	settings->SaveAutoLock();
	CHECK_EQ(settings->GetResult() == gacpass::SettingsResult::AutoLockSaved, true);
	for (int i = 0; i < 2; i++)
	{
		now += 119;
		app.session->CheckIdle();
		CHECK_EQ(app.login->GetLoggedIn(), true);
		now += 1;
		app.session->CheckIdle();
		CHECK_EQ(app.login->GetLoggedIn(), false);
		app.Login(L"Master-1");
	}
}

TEST(Change_master_password)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	auto settings = app.codeBook->CreateSettingsViewModel();
	auto change = [&](const wchar_t* current, const wchar_t* next, const wchar_t* confirm)
	{
		settings->SetCurrentPassword(current);
		settings->SetNewPassword(next);
		settings->SetConfirmPassword(confirm);
		settings->ChangePassword();
		return ToUtf8(settings->GetMessage());
	};
	CHECK_EQ(change(L"Master-9", L"Master-2", L"Master-2"), "Wrong password.");
	CHECK_EQ(settings->GetResult() == gacpass::SettingsResult::PasswordFailed, true);
	CHECK_EQ(change(L"Master-1", L"Master-2", L"Master-3"), "Confirm Password should be equal\nto Password.");
	CHECK_EQ(change(L"Master-1", L"Master-2", L"Master-2"), "Password changed.");
	CHECK_EQ(settings->GetResult() == gacpass::SettingsResult::PasswordChanged, true);
	app.codeBook->Lock();
	app.Login(L"Master-1");
	CHECK_EQ(app.login->GetLoggedIn(), false);
	app.Login(L"Master-2");
	CHECK_EQ(app.login->GetLoggedIn(), true);
}

TEST(Google_code_refreshes_every_period)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	app.Add(L"none", L"x");
	auto edit = app.codeBook->CreateEditCodeViewModel();
	edit->GetCode()->SetGoogleKey(L"JBSWY3DPEHPK3PXP");
	app.codeBook->AddCode(edit->GetCode());

	std::string updates;
	app.codeBook->GetCodes()->ItemChanged.Add([&](vint start, vint, vint) { updates += std::to_string(start) + ","; });
	app.viewModel->RefreshGoogleCodes(3000);
	app.viewModel->RefreshGoogleCodes(3029);
	CHECK_EQ(updates, "1,");
	app.viewModel->RefreshGoogleCodes(3030);
	CHECK_EQ(updates, "1,1,");
}

TEST(Search)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	auto add = [&](const wchar_t* title, const wchar_t* username, const wchar_t* website)
	{
		auto edit = app.codeBook->CreateEditCodeViewModel();
		edit->GetCode()->SetTitle(title);
		edit->GetCode()->SetUsername(username);
		edit->GetCode()->AddReference();
		auto reference = GetLazyList<Ptr<gacpass::IReference>>(edit->GetCode()->GetReferences()).First();
		reference->SetContent(website);
		app.codeBook->AddCode(edit->GetCode());
		CHECK_EQ(app.codeBook->GetSelectedCode()->GetTitle() == title, true);
	};
	add(L"a", L"Lin", L"mail.example.com");
	add(L"b", L"root", L"203.0.113.24");
	add(L"c", L"LINDA", L"db.example.net");

	auto search = [&](const wchar_t* text)
	{
		app.codeBook->SetSearch(text);
		return app.Titles();
	};
	CHECK_EQ(search(L"lin"), "a,c,");
	CHECK_EQ(search(L"EXAMPLE"), "a,c,");
	CHECK_EQ(search(L"B"), "b,c,");
	CHECK_EQ(search(L"nothing"), "");
	CHECK_EQ(app.codeBook->GetSelectedCode().Obj() == nullptr, true);
	CHECK_EQ(search(L""), "a,b,c,");

	// 选中的条目被筛掉后改选剩下的第一项
	app.codeBook->SetSelectedCode(app.Find(L"a"));
	CHECK_EQ(search(L"example.net"), "c,");
	CHECK_EQ(ToUtf8(app.codeBook->GetSelectedCode()->GetTitle()), "c");
}

TEST(Stored_type_is_kept)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	app.Add(L"a", L"a.example.com");
	auto stored = [&] { return app.session->GetVault().List()[0].references[0]; };
	auto id = stored().id;
	CHECK_EQ(stored().type, 0);
	auto edit = [&](const std::function<void(Ptr<gacpass::ICode>, Ptr<gacpass::IReference>)>& change)
	{
		auto editing = app.codeBook->CreateEditCodeViewModel();
		editing->GetCode()->Update(app.Find(L"a"));
		auto reference = GetLazyList<Ptr<gacpass::IReference>>(editing->GetCode()->GetReferences()).First();
		change(editing->GetCode(), reference);
		app.codeBook->UpdateCode(editing->GetCode());
		CHECK_EQ(ToUtf8(app.codeBook->GetError()), "");
	};
	for (int64_t type : { -1, 1, 2, 3, 1000000 })
	{
		// 来自另一台设备
		app.session->GetVault().Merge({ { RecordKind::Reference, id, "type", std::to_string(type), app.session->GetVault().VersionsSince({}).back().hlc + 1, "other" } });
		app.session->DataChanged();
		CHECK_EQ(stored().type, type);
		auto content = "x" + std::to_string(type) + ".example.com";
		edit([&](auto code, auto reference)
		{
			code->SetUsername(FromUtf8(content));
			reference->SetContent(FromUtf8(content));
		});
		CHECK_EQ(stored().content, content);
		CHECK_EQ(stored().type, type);
	}
}

TEST(Clipboard_is_cleared)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	auto after = [&](int64_t seconds)
	{
		now += seconds;
		app.viewModel->CheckTime();
		return ToUtf8(app.clipboard->text);
	};
	CHECK_EQ(app.codeBook->Copy(L"密码"), true);
	CHECK_EQ(after(30), "密码");
	CHECK_EQ(after(1), "");

	// 又复制一次，重新计时
	app.codeBook->Copy(L"one");
	CHECK_EQ(after(20), "one");
	app.codeBook->Copy(L"two");
	CHECK_EQ(after(20), "two");
	CHECK_EQ(after(11), "");

	// 用户后来复制的内容不动
	app.codeBook->Copy(L"one");
	app.clipboard->text = L"other";
	CHECK_EQ(after(31), "other");
	app.codeBook->Copy(L"one");
	app.clipboard->text = L"other";
	app.codeBook->Lock();
	CHECK_EQ(ToUtf8(app.clipboard->text), "other");

	// 锁定时立即清空，退出时也走锁定
	app.Login(L"Master-1");
	app.codeBook->Copy(L"one");
	app.codeBook->Lock();
	CHECK_EQ(ToUtf8(app.clipboard->text), "");
}

TEST(Remove_can_be_undone)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	app.Add(L"a", L"a.example.com");
	app.Add(L"b", L"b.example.com");
	app.Add(L"c", L"c.example.com");
	auto versions = [&] { return app.session->GetVault().VersionsSince({}).size(); };
	auto stored = [&] { return app.session->GetVault().List().size(); };
	auto before = versions();

	// 撤销之前不写库，撤销后全部版本不变
	app.codeBook->SetSelectedCode(app.Find(L"b"));
	app.codeBook->RemoveCode(app.Find(L"b"));
	CHECK_EQ(app.Titles(), "a,c,");
	CHECK_EQ(app.tags->GetTotalCount(), 2);
	CHECK_EQ(ToUtf8(app.codeBook->GetSelectedCode()->GetTitle()), "c");
	now += 6;
	app.viewModel->CheckTime();
	CHECK_EQ(versions(), before);
	app.codeBook->UndoRemove();
	CHECK_EQ(app.Titles(), "a,b,c,");
	CHECK_EQ(ToUtf8(app.codeBook->GetSelectedCode()->GetTitle()), "b");
	CHECK_EQ(ToUtf8(app.Find(L"b")->GetPassword()), "密码🔑");
	CHECK_EQ(app.Find(L"b")->GetReferences()->GetCount(), 1);
	now += 100;
	app.viewModel->CheckTime();
	CHECK_EQ(versions(), before);
	CHECK_EQ(stored(), 3u);

	// 过了 6 秒真正删除，撤销无效
	app.codeBook->RemoveCode(app.Find(L"b"));
	now += 7;
	app.viewModel->CheckTime();
	CHECK_EQ(stored(), 2u);
	app.codeBook->UndoRemove();
	CHECK_EQ(app.Titles(), "a,c,");

	// 接着删下一条时，前一条立即删除，只能撤销最后一条
	app.codeBook->RemoveCode(app.Find(L"a"));
	app.codeBook->RemoveCode(app.Find(L"c"));
	CHECK_EQ(stored(), 1u);
	app.codeBook->UndoRemove();
	CHECK_EQ(app.Titles(), "c,");

	// 锁定时删除，退出时也走锁定
	app.codeBook->RemoveCode(app.Find(L"c"));
	app.codeBook->Lock();
	app.Login(L"Master-1");
	CHECK_EQ(stored(), 0u);
}

/***********************************************************************
标签和分组
***********************************************************************/

namespace
{
	// 和原型里“用了一阵”差不多的数据
	struct TagApp : App
	{
		WString own, infra, common, work, live, test;

		TagApp()
		{
			Register(L"Master-1");
			Login(L"Master-1");
			for (auto title : { L"GitHub", L"MySQL", L"NAS", L"Steam" }) Add(title, L"x.example.com");
			own = tags->AddGroup(L"归属");
			infra = tags->AddGroup(L"设施");
			common = tags->AddTag(L" 常用　", L"");
			work = tags->AddTag(L"Work", own);
			live = tags->AddTag(L"生产", infra);
			test = tags->AddTag(L"测试", infra);
			tags->SetTagged(Find(L"GitHub"), common, true);
			tags->SetTagged(Find(L"GitHub"), work, true);
			tags->SetTagged(Find(L"MySQL"), work, true);
			tags->SetTagged(Find(L"MySQL"), live, true);
			tags->SetTagged(Find(L"NAS"), test, true);
			CHECK_EQ(Sidebar(), Start);
		}

		// 例：全部4 常用0:1 [归属1 Work1:1] 没有标签的1
		std::string Sidebar()
		{
			auto row = [](const gacpass::Tag& tag) { return " " + ToUtf8(tag.name) + std::to_string(tag.color) + ":" + std::to_string(tag.count); };
			std::string result = "全部" + std::to_string(tags->GetTotalCount());
			for (auto& tag : tags->GetTags()) if (tag.group == L"") result += row(tag);
			for (auto& group : tags->GetGroups())
			{
				result += " [" + ToUtf8(group.name) + std::to_string(group.count) + (group.collapsed ? "…" : "");
				for (auto& tag : tags->GetTags()) if (tag.group == group.id) result += row(tag);
				result += "]";
			}
			return result + " 没有标签的" + std::to_string(tags->GetUntaggedCount());
		}
		std::string TagsOn(const wchar_t* title)
		{
			std::string result;
			for (auto& tag : tags->GetCodeTags(Find(title))) result += ToUtf8(tag.name) + ",";
			return result;
		}
		std::string Undoable() { return ToUtf8(tags->GetUndoMessage()); }
		// 只看库里的内容
		std::string Stored()
		{
			std::string result;
			auto& vault = session->GetVault();
			auto all = vault.ListTags();
			for (auto& tag : all) result += tag.name + (tag.group.empty() ? "" : "*") + " ";
			for (auto& [id, own] : vault.ListEntryTags()) result += std::to_string(own.size());
			std::sort(result.end() - 4, result.end());
			return result;
		}
		void Wait(int64_t seconds)
		{
			now += seconds;
			viewModel->CheckTime();
		}

		static constexpr const char* Start = "全部4 常用0:1 [归属2 Work1:2] [设施2 生产2:1 测试3:1] 没有标签的1";
		static constexpr const char* StartStored = "常用 Work* 生产* 测试* 0122";
	};
}

TEST(Tag_filter)
{
	TagApp app;
	auto& tags = app.tags;
	CHECK_EQ(app.Titles(), "GitHub,MySQL,NAS,Steam,");
	tags->ShowTag(app.work, false);
	CHECK_EQ(app.Titles(), "GitHub,MySQL,");
	// 同时满足
	tags->ShowTag(app.live, true);
	CHECK_EQ(app.Titles(), "MySQL,");
	CHECK_EQ(tags->GetFilter().tags.size(), 2u);
	tags->ShowTag(app.work, true);
	CHECK_EQ(app.Titles(), "MySQL,");
	CHECK_EQ(tags->GetFilter().tags.size(), 1u);
	// 不保留时换成只看这一个，再点取消
	tags->ShowTag(app.work, true);
	tags->ShowTag(app.work, false);
	CHECK_EQ(app.Titles(), "GitHub,MySQL,");
	tags->ShowTag(app.work, false);
	CHECK_EQ(app.Titles(), "GitHub,MySQL,NAS,Steam,");

	tags->ShowGroup(app.infra);
	CHECK_EQ(app.Titles(), "MySQL,NAS,");
	CHECK_EQ(tags->GetFilter().group == app.infra, true);
	tags->ShowTag(app.common, true);
	CHECK_EQ(app.Titles(), "GitHub,");
	tags->ShowGroup(app.infra);
	tags->ShowGroup(app.infra);
	CHECK_EQ(app.Titles(), "GitHub,MySQL,NAS,Steam,");
	tags->ShowUntagged();
	CHECK_EQ(app.Titles(), "Steam,");
	tags->ShowUntagged();
	CHECK_EQ(app.Titles(), "GitHub,MySQL,NAS,Steam,");
	tags->ShowUntagged();
	tags->ShowAll();
	CHECK_EQ(app.Titles(), "GitHub,MySQL,NAS,Steam,");

	// 筛选的标签没有了就不再筛选；新建的条目要看得见
	tags->ShowTag(app.common, false);
	tags->RemoveTag(app.common);
	CHECK_EQ(app.Titles(), "GitHub,MySQL,NAS,Steam,");
	tags->ShowGroup(app.own);
	tags->RemoveGroup(app.own);
	CHECK_EQ(app.Titles(), "GitHub,MySQL,NAS,Steam,");
	tags->ShowTag(app.live, false);
	app.Add(L"new", L"x");
	CHECK_EQ(app.Titles(), "GitHub,MySQL,NAS,Steam,new,");
}

TEST(Tag_counts_follow_entries)
{
	TagApp app;
	app.codeBook->RemoveCode(app.Find(L"MySQL"));
	const std::string removed = "全部3 常用0:1 [归属1 Work1:1] [设施1 生产2:0 测试3:1] 没有标签的1";
	CHECK_EQ(app.Sidebar(), removed);
	app.session->DataChanged();
	CHECK_EQ(app.Sidebar(), removed);
	// 撤销删除后标签都在
	app.codeBook->UndoRemove();
	CHECK_EQ(app.Sidebar(), TagApp::Start);
	CHECK_EQ(app.TagsOn(L"MySQL"), "Work,生产,");
	app.codeBook->RemoveCode(app.Find(L"MySQL"));
	app.Wait(7);
	CHECK_EQ(app.Sidebar(), removed);
	app.Add(L"new", L"x");
	CHECK_EQ(app.Sidebar(), "全部4 常用0:1 [归属1 Work1:1] [设施1 生产2:0 测试3:1] 没有标签的2");
}

TEST(Tag_search)
{
	TagApp app;
	const std::pair<const wchar_t*, const char*> cases[] = {
		{ L"#wORk", "GitHub,MySQL," },
		{ L"#生", "MySQL," },
		{ L"#work #常", "GitHub," },
		{ L"  sql　#work ", "MySQL," },
		{ L"git sql", "" },
		{ L"g t", "GitHub," },
		{ L"#", "GitHub,MySQL,NAS," },
		{ L"#sql", "" },
		{ L"work", "" },
		{ L"example.com", "GitHub,MySQL,NAS,Steam," },
	};
	for (auto& [text, expected] : cases)
	{
		app.codeBook->SetSearch(text);
		CHECK_EQ(ToUtf8(text) + "=" + app.Titles(), ToUtf8(text) + "=" + expected);
	}
	// 和筛选同时起作用
	app.tags->ShowTag(app.live, false);
	app.codeBook->SetSearch(L"#work");
	CHECK_EQ(app.Titles(), "MySQL,");
}

TEST(Tag_edit)
{
	TagApp app;
	auto& tags = app.tags;
	tags->RenameTag(app.live, L" 线上 ");
	tags->RenameTag(app.live, L"  ");
	tags->SetTagColor(app.live, 7);
	tags->RenameGroup(app.infra, L"机房");
	CHECK_EQ(app.Sidebar(), "全部4 常用0:1 [归属2 Work1:2] [机房2 线上7:1 测试3:1] 没有标签的1");
	tags->MoveTag(app.test, app.infra, app.live);
	tags->MoveTag(app.common, app.own, L"");
	CHECK_EQ(app.Sidebar(), "全部4 [归属2 Work1:2 常用0:1] [机房2 测试3:1 线上7:1] 没有标签的1");
	tags->MoveGroup(app.infra, false);
	tags->MoveGroup(app.infra, true);
	tags->MoveGroup(app.infra, true);
	auto third = tags->AddGroup(L"三");
	tags->MoveGroup(app.infra, false);
	CHECK_EQ(app.Sidebar(), "全部4 [归属2 Work1:2 常用0:1] [机房2 测试3:1 线上7:1] [三0] 没有标签的1");
	tags->MoveGroup(app.infra, false);
	tags->SetCollapsed(third, true);
	CHECK_EQ(app.Sidebar(), "全部4 [归属2 Work1:2 常用0:1] [三0…] [机房2 测试3:1 线上7:1] 没有标签的1");
	tags->SetTagged(app.Find(L"MySQL"), app.live, false);
	CHECK_EQ(app.TagsOn(L"MySQL"), "Work,");

	// 已有同名的不另建，新建的自动选没用过的颜色，用完了用最后一种
	CHECK_EQ(tags->AddTag(L"wORK", app.own) == app.work, true);
	CHECK_EQ(ToUtf8(tags->AddTag(L" ", L"")), "");
	std::string colors;
	for (auto name : { L"1", L"2", L"3", L"4", L"5", L"6" }) tags->AddTag(name, third);
	for (auto& tag : tags->GetTags()) if (tag.group == third) colors += std::to_string(tag.color);
	CHECK_EQ(colors, "245677");

	// 重新登录后都在
	auto before = app.Sidebar();
	app.codeBook->Lock();
	app.Login(L"Master-1");
	CHECK_EQ(app.Sidebar(), before);
}

TEST(Tag_suggest)
{
	TagApp app;
	auto suggest = [&](const wchar_t* text, Ptr<gacpass::ICode> code)
	{
		std::string result;
		for (auto& tag : app.tags->Suggest(text, code)) result += ToUtf8(tag.name) + ",";
		return result + (app.tags->IsNewName(text) ? "+" : "");
	};
	CHECK_EQ(suggest(L"", app.Find(L"GitHub")), "生产,测试,");
	CHECK_EQ(suggest(L"", nullptr), "常用,Work,生产,测试,");
	CHECK_EQ(suggest(L" wo", nullptr), "Work,+");
	CHECK_EQ(suggest(L"WORK ", nullptr), "Work,");
	CHECK_EQ(suggest(L"账", nullptr), "+");
}

TEST(Tag_undo)
{
	struct { std::function<void(TagApp&)> action; std::string message; std::string after; std::string stored; } const cases[] = {
		{ [](TagApp& app) { app.tags->RemoveTag(app.work); }, "已删除标签「Work」，条目都还在",
			"全部4 常用0:1 [归属0] [设施2 生产2:1 测试3:1] 没有标签的1", "常用 生产* 测试* 0111" },
		{ [](TagApp& app) { app.tags->RemoveGroup(app.infra); }, "已解散分组，标签都还在",
			"全部4 常用0:1 生产2:1 测试3:1 [归属2 Work1:2] 没有标签的1", "常用 Work* 生产 测试 0122" },
		{ [](TagApp& app) { app.tags->RenameTag(app.test, L"生产 "); }, "已合并到「生产」",
			"全部4 常用0:1 [归属2 Work1:2] [设施2 生产2:2] 没有标签的1", "常用 Work* 生产* 0122" },
		{ [](TagApp& app) { app.tags->TagCodes({ app.Find(L"GitHub"), app.Find(L"Steam"), app.Find(L"NAS") }, app.test); }, "已给 3 条加上「测试」",
			"全部4 常用0:1 [归属2 Work1:2] [设施4 生产2:1 测试3:3] 没有标签的0", "常用 Work* 生产* 测试* 1123" },
	};
	for (auto& item : cases)
	{
		TagApp app;
		auto versions = [&] { return app.session->GetVault().VersionsSince({}).size(); };
		auto before = versions();
		CHECK_EQ(app.Undoable(), "");

		// 6 秒内撤销，库里什么都没写过
		item.action(app);
		CHECK_EQ(app.Undoable(), item.message);
		CHECK_EQ(app.Sidebar(), item.after);
		app.Wait(6);
		CHECK_EQ(app.Undoable(), item.message);
		app.session->DataChanged();
		CHECK_EQ(app.Sidebar(), item.after);
		CHECK_EQ(versions(), before);
		app.tags->Undo();
		CHECK_EQ(app.Undoable(), "");
		CHECK_EQ(app.Sidebar(), TagApp::Start);
		app.Wait(100);
		CHECK_EQ(versions(), before);
		CHECK_EQ(app.Stored(), TagApp::StartStored);

		// 过了 6 秒写库，不能再撤销
		item.action(app);
		app.Wait(7);
		CHECK_EQ(app.Undoable(), "");
		app.tags->Undo();
		CHECK_EQ(app.Sidebar(), item.after);
		CHECK_EQ(app.Stored(), item.stored);
	}

	// 等待期间锁定，退出时也走锁定，按已执行处理
	for (auto& item : cases)
	{
		TagApp app;
		item.action(app);
		app.codeBook->Lock();
		CHECK_EQ(app.Undoable(), "");
		app.Login(L"Master-1");
		CHECK_EQ(app.Stored(), item.stored);
	}
}

TEST(Tag_undo_covers_last_operation)
{
	TagApp app;
	// 又改了标签，前一个操作立即生效，新操作以它的结果为准
	app.tags->RemoveTag(app.work);
	auto created = app.tags->AddTag(L"work", L"");
	CHECK_EQ(created == app.work, false);
	CHECK_EQ(app.Undoable(), "");
	CHECK_EQ(app.Stored(), "常用 生产* 测试* work 0111");
	app.tags->TagCodes({ app.Find(L"Steam") }, created);
	app.tags->SetTagged(app.Find(L"Steam"), created, false);
	app.Wait(100);
	CHECK_EQ(app.TagsOn(L"Steam"), "");
	app.tags->RemoveTag(app.common);
	app.tags->RemoveTag(app.test);
	app.tags->Undo();
	CHECK_EQ(app.Stored(), "生产* 测试* work 0011");
	// 折叠不影响撤销
	app.tags->RemoveTag(app.test);
	app.tags->SetCollapsed(app.infra, true);
	CHECK_EQ(app.Undoable(), "已删除标签「测试」，条目都还在");
}

TEST(Tag_operations_take_ids_from_the_list)
{
	// 前一个操作还在等撤销，这时会重新读取标签和分组；参数直接引用列表里的元素
	auto tag = [](TagApp& app, const WString& id) -> const gacpass::Tag& { return *std::ranges::find(app.tags->GetTags(), id, &gacpass::Tag::id); };
	auto group = [](TagApp& app, const WString& id) -> const gacpass::TagGroup& { return *std::ranges::find(app.tags->GetGroups(), id, &gacpass::TagGroup::id); };
	struct { std::function<void(TagApp&)> action; std::string undoable; std::string after; } const cases[] = {
		{ [&](TagApp& app)
			{
				app.session->GetVault().RenameTag(ToUtf8(app.common), "work");
				app.session->DataChanged();
				app.tags->MoveTag(tag(app, app.common).id, group(app, app.own).id, L"");
			}, "已合并到「归属 / Work」",
			"全部4 [归属2 Work1:2] [设施1 生产2:1] 没有标签的2" },
		{ [&](TagApp& app) { app.tags->RemoveTag(tag(app, app.work).id); }, "已删除标签「Work」，条目都还在",
			"全部4 常用0:1 [归属0] [设施1 生产2:1] 没有标签的2" },
		{ [&](TagApp& app) { app.tags->RemoveGroup(group(app, app.infra).id); }, "已解散分组，标签都还在",
			"全部4 常用0:1 生产2:1 [归属2 Work1:2] 没有标签的2" },
		{ [&](TagApp& app) { app.tags->TagCodes({ app.Find(L"Steam"), app.Find(L"NAS") }, tag(app, app.live).id); }, "已给 2 条加上「生产」",
			"全部4 常用0:1 [归属2 Work1:2] [设施3 生产2:3] 没有标签的0" },
		{ [&](TagApp& app) { app.tags->MoveTag(tag(app, app.common).id, group(app, app.infra).id, tag(app, app.live).id); }, "",
			"全部4 [归属2 Work1:2] [设施2 常用0:1 生产2:1] 没有标签的2" },
		{ [&](TagApp& app) { app.tags->RenameTag(tag(app, app.live).id, L"线上"); }, "",
			"全部4 常用0:1 [归属2 Work1:2] [设施1 线上2:1] 没有标签的2" },
		{ [&](TagApp& app) { app.tags->SetTagColor(tag(app, app.live).id, 7); }, "",
			"全部4 常用0:1 [归属2 Work1:2] [设施1 生产7:1] 没有标签的2" },
		{ [&](TagApp& app) { app.tags->SetTagged(app.Find(L"Steam"), tag(app, app.live).id, true); }, "",
			"全部4 常用0:1 [归属2 Work1:2] [设施2 生产2:2] 没有标签的1" },
		{ [&](TagApp& app) { app.tags->AddTag(L"新", group(app, app.infra).id); }, "",
			"全部4 常用0:1 [归属2 Work1:2] [设施1 生产2:1 新3:0] 没有标签的2" },
		{ [&](TagApp& app) { app.tags->RenameGroup(group(app, app.infra).id, L"机房"); }, "",
			"全部4 常用0:1 [归属2 Work1:2] [机房1 生产2:1] 没有标签的2" },
		{ [&](TagApp& app) { app.tags->MoveGroup(group(app, app.infra).id, true); }, "",
			"全部4 常用0:1 [设施1 生产2:1] [归属2 Work1:2] 没有标签的2" },
	};
	for (auto& item : cases)
	{
		TagApp app;
		app.tags->RemoveTag(tag(app, app.test).id);
		item.action(app);
		CHECK_EQ(ToUtf8(app.tags->GetError()), "");
		CHECK_EQ(app.Undoable(), item.undoable);
		CHECK_EQ(app.Sidebar(), item.after);
		app.Wait(7);
		CHECK_EQ(app.Sidebar(), item.after);
	}
}

TEST(Tag_undo_meets_other_device)
{
	// 等着撤销时，另一台设备删除了相关的标签
	auto removeElsewhere = [](TagApp& app, const WString& id)
	{
		app.session->GetVault().RemoveTag(ToUtf8(id));
		app.session->DataChanged();
	};
	{
		// 合并的目标没有了就不合并，条目还留着原来的标签
		TagApp app;
		app.tags->RenameTag(app.test, L"生产");
		removeElsewhere(app, app.live);
		CHECK_EQ(app.Undoable(), "");
		app.Wait(7);
		CHECK_EQ(ToUtf8(app.tags->GetError()), "");
		CHECK_EQ(app.TagsOn(L"NAS"), "测试,");
	}
	{
		TagApp app;
		app.tags->RemoveTag(app.work);
		removeElsewhere(app, app.work);
		app.Wait(7);
		CHECK_EQ(ToUtf8(app.tags->GetError()), "");
		CHECK_EQ(app.Stored(), "常用 生产* 测试* 0111");
	}
	{
		// 期间收到的条目和标签改动也算进来
		TagApp app;
		app.tags->RemoveTag(app.work);
		auto& vault = app.session->GetVault();
		vault.SetTagged({ ToUtf8(app.Find(L"Steam")->GetId()) }, ToUtf8(app.work), true);
		app.session->DataChanged();
		CHECK_EQ(app.TagsOn(L"Steam"), "");
		app.tags->Undo();
		CHECK_EQ(app.TagsOn(L"Steam"), "Work,");
	}
}

/***********************************************************************
不同分组的同名标签
***********************************************************************/

namespace
{
	struct ScopeApp : App
	{
		WString work, home, workSite, workMail, homeSite, homeNote;

		ScopeApp()
		{
			Register(L"Master-1");
			Login(L"Master-1");
			for (auto title : { L"a", L"b", L"c" }) Add(title, L"x");
			auto edit = codeBook->CreateEditCodeViewModel();
			edit->GetCode()->SetTitle(L"d");
			edit->GetCode()->SetUsername(L"me@example.com");
			codeBook->AddCode(edit->GetCode());
			work = tags->AddGroup(L"工作");
			home = tags->AddGroup(L"个人");
			workSite = tags->AddTag(L"网站", work);
			workMail = tags->AddTag(L"邮箱", work);
			homeSite = tags->AddTag(L"网站", home);
			homeNote = tags->AddTag(L"笔记", home);
			tags->SetTagged(Find(L"a"), workSite, true);
			tags->SetTagged(Find(L"b"), workMail, true);
			tags->SetTagged(Find(L"b"), homeSite, true);
			tags->SetTagged(Find(L"c"), homeSite, true);
			tags->SetTagged(Find(L"c"), workSite, true);
			CHECK_EQ(Shown(), Start);
			CHECK_EQ(Stored(), Start);
		}

		// 界面上的标签和各条目的标签
		std::string Shown()
		{
			std::map<std::string, std::set<std::string>> own;
			for (auto code : GetLazyList<Ptr<gacpass::ICode>>(codeBook->GetCodes()))
			{
				auto& ids = own[ToUtf8(code->GetId())];
				for (auto& tag : tags->GetCodeTags(code)) ids.insert(ToUtf8(tag.id));
			}
			std::vector<Tag> all;
			for (auto& tag : tags->GetTags()) all.push_back({ ToUtf8(tag.id), ToUtf8(tag.name), tag.color, ToUtf8(tag.group) });
			std::vector<TagGroup> groups;
			for (auto& group : tags->GetGroups()) groups.push_back({ ToUtf8(group.id), ToUtf8(group.name) });
			return Describe(all, groups, own);
		}
		// 库里的
		std::string Stored()
		{
			auto& vault = session->GetVault();
			return Describe(vault.ListTags(), vault.ListGroups(), vault.ListEntryTags());
		}
		std::string Describe(const std::vector<Tag>& all, std::vector<TagGroup> groups, std::map<std::string, std::set<std::string>> own)
		{
			std::string result;
			std::map<std::string, std::string> names;
			groups.insert(groups.begin(), TagGroup());
			for (auto& group : groups)
			{
				result += group.name + "[";
				for (auto& tag : all) if (tag.group == group.id) result += (names[tag.id] = group.name + tag.name) + " ";
				result += "]";
			}
			for (auto& entry : session->GetVault().List())
			{
				result += " " + entry.title + ":";
				for (auto& tag : all) if (own[entry.id].contains(tag.id)) result += names[tag.id] + ",";
			}
			return result;
		}
		size_t Versions() { return session->GetVault().VersionsSince({}).size(); }
		std::string Undoable() { return ToUtf8(tags->GetUndoMessage()); }
		void Wait(int64_t seconds)
		{
			now += seconds;
			viewModel->CheckTime();
		}

		static constexpr const char* Start = "[]工作[工作网站 工作邮箱 ]个人[个人网站 个人笔记 ] a:工作网站, b:工作邮箱,个人网站, c:工作网站,个人网站, d:";
	};

	// 合并前后、撤销后、到时间写库后都核对
	void CheckMerge(const std::function<void(ScopeApp&)>& action, const std::string& message, const std::string& after)
	{
		ScopeApp app;
		auto before = app.Versions();
		action(app);
		CHECK_EQ(app.Undoable(), message);
		CHECK_EQ(app.Shown(), after);
		app.Wait(6);
		app.tags->Undo();
		CHECK_EQ(app.Shown(), ScopeApp::Start);
		app.Wait(100);
		CHECK_EQ(app.Stored(), ScopeApp::Start);
		CHECK_EQ(app.Versions(), before);

		action(app);
		app.Wait(7);
		CHECK_EQ(app.Undoable(), "");
		CHECK_EQ(app.Shown(), after);
		CHECK_EQ(app.Stored(), after);
		CHECK_EQ(ToUtf8(app.tags->GetError()), "");
	}
}

TEST(Scope_add_name_of_other_group)
{
	ScopeApp app;
	CHECK_EQ(app.tags->HasTag(L"笔记", app.work), false);
	app.tags->AddTag(L"笔记", app.work);
	CHECK_EQ(app.tags->HasTag(L"网站", L""), false);
	app.tags->AddTag(L"网站", L"");
	CHECK_EQ(app.Stored(), "[网站 ]工作[工作网站 工作邮箱 工作笔记 ]个人[个人网站 个人笔记 ] a:工作网站, b:工作邮箱,个人网站, c:工作网站,个人网站, d:");
}

TEST(Scope_add_name_of_same_group)
{
	ScopeApp app;
	auto before = app.Versions();
	CHECK_EQ(app.tags->HasTag(L" 网站 ", app.home), true);
	CHECK_EQ(app.tags->AddTag(L" 网站 ", app.home) == app.homeSite, true);
	CHECK_EQ(app.Versions(), before);
}

TEST(Scope_rename_to_name_of_same_group)
{
	CheckMerge([](ScopeApp& app) { app.tags->RenameTag(app.workSite, L"邮箱"); }, "已合并到「邮箱」",
		"[]工作[工作邮箱 ]个人[个人网站 个人笔记 ] a:工作邮箱, b:工作邮箱,个人网站, c:工作邮箱,个人网站, d:");
}

TEST(Scope_rename_to_name_of_other_group)
{
	ScopeApp app;
	app.tags->RenameTag(app.homeNote, L"邮箱");
	CHECK_EQ(app.Undoable(), "");
	CHECK_EQ(app.Stored(), "[]工作[工作网站 工作邮箱 ]个人[个人网站 个人邮箱 ] a:工作网站, b:工作邮箱,个人网站, c:工作网站,个人网站, d:");
}

TEST(Scope_dissolve_keeps_same_names)
{
	ScopeApp app;
	app.tags->MoveTag(app.homeSite, L"", L"");
	app.tags->RemoveGroup(app.work);
	const std::string after = "[网站 邮箱 网站 ]个人[个人笔记 ] a:网站, b:邮箱,网站, c:网站,网站, d:";
	CHECK_EQ(app.Shown(), after);
	app.Wait(7);
	CHECK_EQ(app.Stored(), after);
}

// 不分组的有两个“网站”
TEST(Scope_same_names_left_in_group)
{
	ScopeApp app;
	app.tags->RemoveGroup(app.work);
	app.tags->RemoveGroup(app.home);
	app.Wait(7);
	auto before = app.Versions();
	// 点了改名但没改字
	app.tags->RenameTag(app.workSite, L" 网站 ");
	CHECK_EQ(app.Undoable(), "");
	CHECK_EQ(app.Versions(), before);
	// 组内排序，分组已删除也按不分组算
	app.tags->MoveTag(app.homeSite, L"", app.workSite);
	CHECK_EQ(app.Undoable(), "");
	app.tags->MoveTag(app.homeNote, app.work, app.workMail);
	CHECK_EQ(app.Undoable(), "");
	CHECK_EQ(app.tags->GetTags()[0].id == app.homeSite, true);
	CHECK_EQ(app.Stored(), "[网站 网站 笔记 邮箱 ] a:网站, b:网站,邮箱, c:网站,网站, d:");
}

TEST(Scope_move_to_group_with_same_name)
{
	// 拖到某个标签前面和用菜单移动，都合并到那个分组原有的标签，位置不变
	const std::string after = "[]工作[工作网站 工作邮箱 ]个人[个人笔记 ] a:工作网站, b:工作网站,工作邮箱, c:工作网站, d:";
	CheckMerge([](ScopeApp& app) { app.tags->MoveTag(app.homeSite, app.work, app.workMail); }, "已合并到「工作 / 网站」", after);
	CheckMerge([](ScopeApp& app) { app.tags->MoveTag(app.homeSite, app.work, L""); }, "已合并到「工作 / 网站」", after);

	// 等待撤销时锁定按已执行处理；目标在另一台设备上没有了就不合并
	{
		ScopeApp app;
		app.tags->MoveTag(app.homeSite, app.work, L"");
		app.codeBook->Lock();
		app.Login(L"Master-1");
		CHECK_EQ(app.Stored(), after);
	}
	{
		ScopeApp app;
		app.tags->MoveTag(app.homeSite, app.work, L"");
		app.session->GetVault().RemoveTag(ToUtf8(app.workSite));
		app.session->DataChanged();
		app.Wait(7);
		CHECK_EQ(app.Stored(), "[]工作[工作邮箱 ]个人[个人网站 个人笔记 ] a: b:工作邮箱,个人网站, c:个人网站, d:");
	}
	{
		ScopeApp app;
		app.tags->MoveTag(app.homeSite, app.work, L"");
		app.session->GetVault().RemoveGroup(ToUtf8(app.work));
		app.session->DataChanged();
		app.Wait(7);
		CHECK_EQ(app.Stored(), "[网站 邮箱 ]个人[个人笔记 ] a:网站, b:网站,邮箱, c:网站, d:");
	}
}

TEST(Scope_labels)
{
	ScopeApp app;
	auto labels = [&]
	{
		std::string result;
		for (auto& tag : app.tags->GetTags()) result += ToUtf8(tag.label) + ",";
		return result;
	};
	CHECK_EQ(labels(), "工作 / 网站,邮箱,个人 / 网站,笔记,");
	CHECK_EQ(ToUtf8(app.tags->GetCodeTags(app.Find(L"b"))[1].label), "个人 / 网站");
	app.tags->AddTag(L"网站", L"");
	app.tags->AddTag(L"Mail", app.work);
	app.tags->AddTag(L"mAIL", app.home);
	CHECK_EQ(labels(), "工作 / 网站,邮箱,个人 / 网站,笔记,网站,工作 / Mail,个人 / mAIL,");
	// 分组改名、解散后跟着变，不再重名时恢复
	app.tags->RenameGroup(app.home, L"家");
	app.tags->RemoveGroup(app.work);
	CHECK_EQ(labels(), "网站,邮箱,家 / 网站,笔记,网站,Mail,家 / mAIL,");
	app.tags->RenameTag(app.homeSite, L"论坛");
	app.tags->RemoveTag(app.homeNote);
	CHECK_EQ(labels(), "网站,邮箱,论坛,网站,Mail,家 / mAIL,");
}

TEST(Scope_undo_messages)
{
	ScopeApp app;
	app.tags->RemoveTag(app.homeSite);
	CHECK_EQ(app.Undoable(), "已删除标签「个人 / 网站」，条目都还在");
	app.tags->Undo();
	app.tags->TagCodes({ app.Find(L"a"), app.Find(L"d") }, app.homeSite);
	CHECK_EQ(app.Undoable(), "已给 2 条加上「个人 / 网站」");
	app.tags->TagCodes({ app.Find(L"d") }, app.workMail);
	CHECK_EQ(app.Undoable(), "已给 1 条加上「邮箱」");
}

TEST(Scope_suggest)
{
	ScopeApp app;
	auto options = app.tags->Suggest(L"网站", app.Find(L"a"));
	CHECK_EQ(options.size(), 1u);
	CHECK_EQ(options[0].id == app.homeSite, true);
	CHECK_EQ(app.tags->Suggest(L"网站", nullptr).size(), 2u);
	// 任何分组已有就不出现“新建”
	CHECK_EQ(app.tags->IsNewName(L"笔记"), false);
	CHECK_EQ(app.tags->IsNewName(L"笔"), true);
}

TEST(Scope_search)
{
	ScopeApp app;
	app.tags->SetTagged(app.Find(L"d"), app.tags->AddTag(L"TCP/IP", L""), true);
	app.tags->SetTagged(app.Find(L"d"), app.tags->AddTag(L"CI", app.tags->AddGroup(L"Dev")), true);
	auto check = [&](const std::vector<std::pair<const wchar_t*, const char*>>& cases)
	{
		for (auto& [text, expected] : cases)
		{
			app.codeBook->SetSearch(text);
			CHECK_EQ(ToUtf8(text) + "=" + app.Titles(), ToUtf8(text) + "=" + expected);
		}
	};
	check({
		{ L"#网站", "a,b,c," },
		// b 有“工作 / 邮箱”和“个人 / 网站”，没有一个标签同时满足
		{ L"#工作/网站", "a,c," },
		{ L"#工作／网站", "a,c," },
		{ L"#工作、网站", "a,c," },
		{ L"#作/站", "a,c," },
		{ L"#工作/", "a,b,c," },
		{ L"#个人/", "b,c," },
		{ L"#工作/笔记", "" },
		{ L"#网站/工作", "" },
		// 不分组的标签不属于任何分组
		{ L"#/网站", "a,b,c," },
		{ L"#/", "a,b,c,d," },
		// 标签名本身带分隔符
		{ L"#tcp/ip", "d," },
		{ L"#p/i", "d," },
		{ L"#tcp/", "d," },
		{ L"#dEV/ci", "d," },
		{ L"#工作/邮箱 #个人/网站", "b," },
		{ L"#工作/网站 #个人/网站", "c," },
		{ L"#工作/网站 a", "a," },
		{ L"@example.com", "d," },
		{ L"@工作", "" },
	});
	app.tags->ShowTag(app.homeSite, false);
	check({ { L"#工作/网站", "c," }, { L"#工作/", "b,c," } });
	app.tags->ShowAll();

	// 解散后还能撤销时，和界面一样当作没有这个分组
	app.codeBook->SetSearch(L"#工作/网站");
	app.tags->RemoveGroup(app.work);
	CHECK_EQ(app.Titles(), "");
	check({ { L"#网站", "a,b,c," }, { L"#工作/", "" }, { L"#个人/网站", "b,c," }, { L"#工作/网站", "" } });
	app.tags->Undo();
	CHECK_EQ(app.Titles(), "a,c,");
}

TEST(Lock_clears_tags)
{
	TagApp app;
	auto code = app.Find(L"GitHub");
	app.tags->ShowTag(app.work, false);
	app.tags->RemoveTag(app.common);
	std::string seen;
	app.tags->Changed.Add([&] { seen = app.Sidebar(); });
	app.codeBook->Lock();
	CHECK_EQ(app.tags->GetTags().size(), 0u);
	CHECK_EQ(app.tags->GetGroups().size(), 0u);
	CHECK_EQ(app.tags->GetCodeTags(code).size(), 0u);
	CHECK_EQ(app.tags->GetFilter().tags.size(), 0u);
	CHECK_EQ(app.Undoable(), "");
	// 界面收到了清空的通知
	CHECK_EQ(seen, "全部0 没有标签的0");

	// 锁定后的操作报错，也不留下等待撤销的操作
	CHECK_EQ(ToUtf8(app.tags->AddTag(L"x", L"")), "");
	CHECK_EQ(ToUtf8(app.tags->GetError()), "The vault is locked.");
	app.tags->RemoveGroup(app.own);
	CHECK_EQ(app.Undoable(), "");
	app.Login(L"Master-1");
	CHECK_EQ(app.Sidebar(), "全部4 [归属2 Work1:2] [设施2 生产2:1 测试3:1] 没有标签的1");
	CHECK_EQ(app.Titles(), "GitHub,MySQL,NAS,Steam,");
}

TEST(Generator_range)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	auto edit = app.codeBook->CreateEditCodeViewModel();
	CHECK_EQ(ToUtf8(edit->GetCode()->GetPassword()), "");
	auto check = [&](vint length, vint special, size_t expectedLength, vint expectedSpecial)
	{
		auto password = ToUtf8(edit->GeneratePassword(length, special));
		CHECK_EQ(password.size(), expectedLength);
		CHECK_EQ(std::count_if(password.begin(), password.end(), [](unsigned char c) { return !isalnum(c); }), expectedSpecial);
	};
	check(8, 0, 8, 0);
	check(8, 8, 8, 8);
	check(40, 8, 40, 8);
	check(7, -1, 8, 0);
	check(41, 9, 40, 8);
	CHECK_EQ(edit->GetStrength(20, 0), 119);
	CHECK_EQ(edit->GetStrength(20, 3), 114);
}

TEST(History_names_changed_fields)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	app.Add(L"other", L"other.example.com");
	app.Add(L"a", L"a.example.com");
	auto id = ToUtf8(app.Find(L"a")->GetId());
	auto reference = GetLazyList<Ptr<gacpass::IReference>>(app.Find(L"a")->GetReferences()).First();
	auto created = app.codeBook->GetHistory(app.Find(L"a"));
	CHECK_EQ(created.size(), 1u);
	CHECK_EQ(created[0].text, "新增");
	CHECK_EQ(created[0].local, true);

	// 相隔很久的修改，一部分来自另一台设备
	int64_t start = created[0].time;
	auto change = [&](RecordKind kind, const std::string& record, const char* name, const char* value, int minutes, const char* device)
	{
		app.session->GetVault().Merge({ { kind, record, name, value, (start + minutes * 60000) << 16, device } });
	};
	change(RecordKind::Entry, id, "password", "new secret", 10, "other");
	change(RecordKind::Entry, id, "username", "user", 10, "other");
	change(RecordKind::Entry, id, "title", "a2", 20, "other");
	change(RecordKind::Entry, id, "google_key", "KEY", 30, "other");
	change(RecordKind::Entry, id, "google_key", "KEY2", 40, "other");
	change(RecordKind::Entry, id, "google_key", "", 50, "other");
	change(RecordKind::Reference, ToUtf8(reference->GetId()), "content", "b.example.com", 60, "other");
	change(RecordKind::Reference, ToUtf8(reference->GetId()), "", "", 70, "other");
	app.session->DataChanged();
	std::string text;
	for (auto& item : app.codeBook->GetHistory(app.Find(L"a2")))
	{
		text += std::to_string((item.time - start) / 60000) + item.text + (item.local ? "（本机）" : "") + ";";
	}
	const std::string expected = "70移除了网址;60修改了网址;50移除了验证码;40更换了验证码;30添加了验证码;20修改了名称;10更换了密码、修改了用户名;0新增（本机）;";
	CHECK_EQ(text, expected);

	// 加减标签不算修改
	auto tag = app.tags->AddTag(L"x", L"");
	app.tags->SetTagged(app.Find(L"a2"), tag, true);
	change(RecordKind::Entry, id, ("tag:" + ToUtf8(tag)).c_str(), "", 80, "other");
	app.session->DataChanged();
	CHECK_EQ(app.tags->GetCodeTags(app.Find(L"a2")).size(), 0u);
	CHECK_EQ(app.codeBook->GetHistory(app.Find(L"a2")).size(), 8u);
	CHECK_EQ(app.codeBook->GetHistory(app.Find(L"a2"))[0].text, "移除了网址");
}

// GacUI 要求程序提供这个入口，测试不启动界面
void GuiMain()
{
}

int main(int argc, char** argv)
{
	return RunTest(argc, argv);
}
