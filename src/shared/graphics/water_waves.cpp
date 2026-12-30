// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "water_waves.h"

#include <chrono>
#include <optional>

namespace mmo
{
	namespace water_waves
	{
		namespace
		{
			using Clock = std::chrono::steady_clock;

			/// How long the waves keep moving after the last surface was drawn. Several renderers
			/// (editor viewports) share the mark, so it is a time and not a frame.
			constexpr std::chrono::milliseconds keepAlive { 500 };

			/// Only the render thread draws, so this needs no lock.
			std::optional<Clock::time_point> s_lastDrawn;
		}

		void NotifyDrawn()
		{
			s_lastDrawn = Clock::now();
		}

		bool WereDrawnRecently()
		{
			return s_lastDrawn && Clock::now() - *s_lastDrawn < keepAlive;
		}
	}
}
