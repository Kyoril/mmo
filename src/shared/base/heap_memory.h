// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

namespace mmo
{
	/// @brief Makes the C library take every block of 64 KB or more straight from the system.
	/// @details Such a block goes back to the system as soon as it is freed. By default glibc does this
	/// from 128 KB on, but raises the limit after the first large block was freed, up to 32 MB. Blocks
	/// below the limit come from the heap, which can only shrink at its end: a server that closed its
	/// large maps would keep their memory. Call it once, before anything large is allocated. Does
	/// nothing on platforms without glibc.
	void MapLargeBlocksSeparately();

	/// @brief Gives the memory of freed small blocks back to the system.
	/// @details Takes a millisecond or two on a large heap, more if much was freed. Does nothing on
	/// platforms without glibc.
	void ReleaseUnusedHeap();
}
