// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "message_ids.h"

#include "binary_io/reader.h"
#include "binary_io/writer.h"

namespace mmo
{
	/// To a worker, once per hub: the services know everything they need and answer from now on.
	struct ServicesOpen
	{
		static constexpr MessageId Id = MessageId::ServicesOpen;

		void Write(io::Writer&) const {}
		[[nodiscard]] bool Read(io::Reader&) { return true; }
	};
}
