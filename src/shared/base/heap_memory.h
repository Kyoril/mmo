// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

namespace mmo
{
	/// @brief Makes the C library take blocks of 64 KB or more straight from the system.
	/// @details Such a block goes back to the system as soon as it is freed. By default glibc does this
	/// from 128 KB on, but raises the limit after the first large block was freed, up to 32 MB. Blocks
	/// below the limit come from the heap, which can only shrink at its end: a server that closed its
	/// large maps would keep their memory. A large block still comes from the heap if a free piece of it
	/// is big enough; then it takes ReleaseUnusedHeap to give it back.
	///
	/// The price: a block of this size costs system calls and fresh pages every time. Code that runs for
	/// every packet or tick must keep such a buffer instead of allocating it anew.
	///
	/// Call it once, before anything large is allocated. Does nothing on platforms without glibc.
	void MapLargeBlocksSeparately();

	/// @brief Gives the memory of freed small blocks back to the system.
	/// @details Takes a millisecond or two on a large heap, more if much was freed. Does nothing on
	/// platforms without glibc.
	void ReleaseUnusedHeap();
}
