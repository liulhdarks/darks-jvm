#include "stdafx.h"
#include "vm/executor/vmpool.h"

#include <cstdlib>
#include <cstring>
#include <pthread.h>

namespace
{
const size_t kHeaderSize = 16;
const int kClassCount = 32;   // 16, 32, ... 512 bytes
const int kCacheLimit = 1024; // blocks per class per thread

// Zero-initialised, trivially destructible state: every access compiles to a
// plain %fs-relative load or store.  A constructor or destructor would make
// the compiler emit a __tls_init guard call on every access, and the
// interpreter allocates and releases these blocks for every Java call.
struct ThreadPool
{
	void *free_list[kClassCount];
	int cached[kClassCount];
};

thread_local ThreadPool g_pool;
thread_local bool t_pool_cleanup = false;
pthread_key_t g_pool_key;
pthread_once_t g_pool_key_once = PTHREAD_ONCE_INIT;

// The cached blocks are released when their thread exits; the key destructor
// keeps the same bound without putting a guarded thread_local in the hot path.
void PoolReleaseAll(void *arg)
{
	ThreadPool *pool = static_cast<ThreadPool *>(arg);
	for (int i = 0; i < kClassCount; i++)
	{
		void *block = pool->free_list[i];
		while (block)
		{
			void *next = *(void **)block;
			std::free(block);
			block = next;
		}
	}
}

void PoolCreateKey()
{
	pthread_key_create(&g_pool_key, PoolReleaseAll);
}

inline void PoolRegisterCleanup()
{
	if (t_pool_cleanup)
	{
		return;
	}
	t_pool_cleanup = true;
	pthread_once(&g_pool_key_once, PoolCreateKey);
	pthread_setspecific(g_pool_key, &g_pool);
}

inline int ClassOf(size_t size)
{
	return static_cast<int>((size + 15) / 16) - 1;
}

inline size_t ClassSize(int cls)
{
	return static_cast<size_t>(cls + 1) * 16;
}
}

void *VmPoolAlloc(size_t size)
{
	if (size == 0 || size > kVmPoolMaxSmallSize)
	{
		return NULL;
	}
	int cls = ClassOf(size);
	void *block = g_pool.free_list[cls];
	if (block)
	{
		g_pool.free_list[cls] = *(void **)block;
		g_pool.cached[cls]--;
	}
	else
	{
		PoolRegisterCleanup();
		block = std::malloc(kHeaderSize + ClassSize(cls));
		if (!block)
		{
			return NULL;
		}
	}
	*(size_t *)block = static_cast<size_t>(cls + 1);
	return static_cast<char *>(block) + kHeaderSize;
}

void VmPoolFree(void *ptr)
{
	if (!ptr)
	{
		return;
	}
	char *block = static_cast<char *>(ptr) - kHeaderSize;
	int cls = static_cast<int>(*(size_t *)block) - 1;
	if (cls < 0 || cls >= kClassCount)
	{
		// Not a pool block; should be unreachable, but never leak it.
		std::free(block);
		return;
	}
	if (g_pool.cached[cls] >= kCacheLimit)
	{
		std::free(block);
		return;
	}
	*(void **)block = g_pool.free_list[cls];
	g_pool.free_list[cls] = block;
	g_pool.cached[cls]++;
}

size_t VmPoolCachedBytes()
{
	size_t total = 0;
	for (int i = 0; i < kClassCount; i++)
	{
		total += static_cast<size_t>(g_pool.cached[i]) * ClassSize(i);
	}
	return total;
}