// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "water_waves.h"

#include "base/render_clock.h"

#include <chrono>
#include <optional>

namespace mmo
{
	namespace water_waves
	{
		namespace
		{
			/// How long the waves keep moving after the last surface was drawn. Several renderers
			/// (editor viewports) share the mark, so it is a time and not a frame.
			constexpr std::chrono::milliseconds keepAlive { 500 };

			/// Only the render thread draws, so this needs no lock.
			std::optional<std::chrono::steady_clock::time_point> s_lastDrawn;
		}

		void NotifyDrawn()
		{
			s_lastDrawn = RenderClock::Now();
		}

		bool WereDrawnRecently()
		{
			return s_lastDrawn && RenderClock::Now() - *s_lastDrawn < keepAlive;
		}
	}
}
