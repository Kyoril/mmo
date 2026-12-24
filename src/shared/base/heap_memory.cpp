// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "heap_memory.h"

// Defines __GLIBC__ where the C library is glibc
#include <cstdlib>

#ifdef __GLIBC__
#	include <malloc.h>
#endif

namespace mmo
{
	void MapLargeBlocksSeparately()
	{
#ifdef __GLIBC__
		// Setting the limit also keeps glibc from raising it.
		mallopt(M_MMAP_THRESHOLD, 64 * 1024);
#endif
	}

	void ReleaseUnusedHeap()
	{
#ifdef __GLIBC__
		malloc_trim(0);
#endif
	}
}
