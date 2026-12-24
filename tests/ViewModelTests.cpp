#include "Test.h"
#include "Utf8.h"
#include "ViewModel/CodeBookViewModel.h"
#include "ViewModel/Code.h"
#include "ViewModel/ViewModel.h"

using namespace vl;
using namespace vl::collections;

namespace
{
	int64_t now = 1000;

	// 注册并登录，走界面用的同一套 ViewModel
	struct App
	{
		TempDir dir;
		Ptr<Session> session = Ptr(new Session(dir, [] { return now; }));
		Ptr<ViewModel> viewModel = Ptr(new ViewModel(session));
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

// GacUI 要求程序提供这个入口，测试不启动界面
void GuiMain()
{
}

int main(int argc, char** argv)
{
	return RunTest(argc, argv);
}
