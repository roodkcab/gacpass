#include <cstdlib>
#include <new>
#include <openssl/crypto.h>
#ifdef __APPLE__
#include <malloc/malloc.h>
#else
#include <malloc.h>
#endif

// 全局 delete 先清零再释放，界面里的 WString 等对象释放后不会在堆里留下明文。
// 其他形式的 delete（数组、带大小）默认都转到这一个
void operator delete(void* memory) noexcept
{
	if (!memory) return;
#ifdef __APPLE__
	OPENSSL_cleanse(memory, malloc_size(memory));
#elif defined(_WIN32)
	OPENSSL_cleanse(memory, _msize(memory));
#else
	OPENSSL_cleanse(memory, malloc_usable_size(memory));
#endif
	free(memory);
}

#ifdef _WIN32
#include <windows.h>
#include <werapi.h>
#include <exception>

namespace
{
	// Keep unhandled exceptions and CRT aborts out of the default crash reporter.
	LONG WINAPI StopOnCrash(EXCEPTION_POINTERS* exception)
	{
		TerminateProcess(GetCurrentProcess(), exception->ExceptionRecord->ExceptionCode);
		return EXCEPTION_EXECUTE_HANDLER;
	}

	struct ProcessProtection
	{
		ProcessProtection()
		{
			SetUnhandledExceptionFilter(StopOnCrash);
			if (FAILED(WerSetFlags(WER_FAULT_REPORTING_FLAG_NOHEAP))) std::_Exit(EXIT_FAILURE);
			_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
			std::set_terminate([] { std::_Exit(EXIT_FAILURE); });
		}
	} protection;
}
#endif
