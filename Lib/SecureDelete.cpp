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
#else
	OPENSSL_cleanse(memory, malloc_usable_size(memory));
#endif
	free(memory);
}
