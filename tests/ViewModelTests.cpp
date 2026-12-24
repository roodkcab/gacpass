#include "Test.h"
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
			reference->SetType(gacpass::HostType::Database);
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
	CHECK_EQ(static_cast<int>(reference->GetType()), static_cast<int>(gacpass::HostType::Database));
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
	settings->SetAutoLockMinutes(L"2");
	settings->SaveAutoLock();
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
	CHECK_EQ(change(L"Master-1", L"Master-2", L"Master-3"), "Confirm Password should be equal\nto Password.");
	CHECK_EQ(change(L"Master-1", L"Master-2", L"Master-2"), "Password changed.");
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

TEST(Search_and_filter)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	auto add = [&](const wchar_t* title, const wchar_t* username, const wchar_t* website, gacpass::HostType type)
	{
		auto edit = app.codeBook->CreateEditCodeViewModel();
		edit->GetCode()->SetTitle(title);
		edit->GetCode()->SetUsername(username);
		edit->GetCode()->AddReference();
		auto reference = GetLazyList<Ptr<gacpass::IReference>>(edit->GetCode()->GetReferences()).First();
		reference->SetType(type);
		reference->SetContent(website);
		app.codeBook->AddCode(edit->GetCode());
		CHECK_EQ(app.codeBook->GetSelectedCode()->GetTitle() == title, true);
	};
	add(L"a", L"Lin", L"mail.example.com", gacpass::HostType::Website);
	add(L"b", L"root", L"203.0.113.24", gacpass::HostType::Server);
	add(L"c", L"LINDA", L"db.example.net", gacpass::HostType::Database);
	CHECK_EQ(app.codeBook->GetCount({}), 3);
	CHECK_EQ(app.codeBook->GetCount({ gacpass::HostType::Server }), 1);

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

	app.codeBook->SetSelectedCode(app.Find(L"a"));
	app.codeBook->SetFilter({ gacpass::HostType::Database });
	CHECK_EQ(app.Titles(), "c,");
	CHECK_EQ(ToUtf8(app.codeBook->GetSelectedCode()->GetTitle()), "c");
}

TEST(Unknown_type_is_website)
{
	App app;
	app.Register(L"Master-1");
	app.Login(L"Master-1");
	app.Add(L"a", L"a.example.com");
	auto stored = [&] { return app.session->GetVault().List()[0].references[0]; };
	auto id = stored().id;
	auto edit = [&](const std::function<void(Ptr<gacpass::ICode>, Ptr<gacpass::IReference>)>& change)
	{
		auto editing = app.codeBook->CreateEditCodeViewModel();
		editing->GetCode()->Update(app.Find(L"a"));
		auto reference = GetLazyList<Ptr<gacpass::IReference>>(editing->GetCode()->GetReferences()).First();
		CHECK_EQ(static_cast<int64_t>(reference->GetType()), 0);
		change(editing->GetCode(), reference);
		app.codeBook->UpdateCode(editing->GetCode());
		CHECK_EQ(ToUtf8(app.codeBook->GetError()), "");
	};
	for (int64_t type : { -1, 3, 1000000 })
	{
		// 来自另一台设备
		app.session->GetVault().Merge({ { RecordKind::Reference, id, "type", std::to_string(type), app.session->GetVault().VersionsSince({}).back().hlc + 1, "other" } });
		app.session->DataChanged();
		CHECK_EQ(stored().type, type);
		CHECK_EQ(app.codeBook->GetCount({ gacpass::HostType::Website }), 1);
		CHECK_EQ(app.codeBook->GetCount({ gacpass::HostType::Server }), 0);
		CHECK_EQ(app.codeBook->GetCount({ gacpass::HostType::Database }), 0);
		app.codeBook->SetFilter({ gacpass::HostType::Website });
		CHECK_EQ(app.Titles(), "a,");
		app.codeBook->SetFilter({});

		auto content = "x" + std::to_string(type) + ".example.com";
		edit([&](auto code, auto reference)
		{
			code->SetUsername(FromUtf8(content));
			reference->SetContent(FromUtf8(content));
		});
		CHECK_EQ(stored().content, content);
		CHECK_EQ(stored().type, type);
	}
	edit([](auto, auto reference) { reference->SetType(gacpass::HostType::Database); });
	CHECK_EQ(stored().type, 2);
	CHECK_EQ(app.codeBook->GetCount({ gacpass::HostType::Database }), 1);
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
	CHECK_EQ(app.codeBook->GetCount({}), 2);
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
	CHECK_EQ(text, "70移除了网址;60修改了网址;50移除了验证码;40更换了验证码;30添加了验证码;20修改了名称;10更换了密码、修改了用户名;0新增（本机）;");
}

// GacUI 要求程序提供这个入口，测试不启动界面
void GuiMain()
{
}

int main(int argc, char** argv)
{
	return RunTest(argc, argv);
}
