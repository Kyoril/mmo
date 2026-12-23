// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "load_statistics.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace mmo
{
	namespace
	{
		/// 99 % of the tool's actions have to start within this time after they were due.
		constexpr GameTime MaxScheduleDelay = 100;

		void WriteLatency(std::ostream& out, const char* name, const LatencyStatistics& latency)
		{
			out << "\t\"" << name << "\": { \"count\": " << latency.GetCount()
				<< ", \"p50\": " << latency.GetPercentile(50.0)
				<< ", \"p99\": " << latency.GetPercentile(99.0)
				<< ", \"max\": " << latency.GetMaximum() << " },\n";
		}

		String Escape(const String& text)
		{
			String result;
			for (const char c : text)
			{
				if (c == '"' || c == '\\')
				{
					result += '\\';
				}
				result += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
			}
			return result;
		}
	}

	void LatencyStatistics::Add(const GameTime milliseconds)
	{
		m_values.push_back(milliseconds);
		m_isSorted = false;
	}

	GameTime LatencyStatistics::GetPercentile(const double percent) const
	{
		if (m_values.empty())
		{
			return 0;
		}

		if (!m_isSorted)
		{
			std::sort(m_values.begin(), m_values.end());
			m_isSorted = true;
		}

		const size_t rank = static_cast<size_t>(std::ceil(percent / 100.0 * static_cast<double>(m_values.size())));
		return m_values[std::clamp<size_t>(rank, 1, m_values.size()) - 1];
	}

	GameTime LatencyStatistics::GetMaximum() const
	{
		return GetPercentile(100.0);
	}

	bool IsValid(const LoadReport& report, String& reason)
	{
		std::ostringstream out;
		if (report.fewestInWorld * 100ull < report.clients * 99ull || report.clients == 0)
		{
			out << "only " << report.fewestInWorld << " of " << report.clients << " clients stayed in the world";
		}
		else if (report.lostWhispers > 0)
		{
			out << report.lostWhispers << " whispers were not answered in time";
		}
		else if (report.lostSaves > 0)
		{
			out << report.lostSaves << " saves were not confirmed in time";
		}
		else if (report.scheduleDelay.GetPercentile(99.0) > MaxScheduleDelay)
		{
			out << "the tool itself is too slow: " << report.scheduleDelay.GetPercentile(99.0) << " ms behind its schedule";
		}

		reason = out.str();
		return reason.empty();
	}

	String ToJson(const LoadReport& report)
	{
		String reason;
		const bool isValid = IsValid(report, reason);

		std::ostringstream out;
		out << "{\n"
			<< "\t\"valid\": " << (isValid ? "true" : "false") << ",\n"
			<< "\t\"reason\": \"" << Escape(reason) << "\",\n"
			<< "\t\"clients\": " << report.clients << ",\n"
			<< "\t\"fewestInWorld\": " << report.fewestInWorld << ",\n"
			<< "\t\"durationMs\": " << report.duration << ",\n"
			<< "\t\"loginsPerSecond\": " << report.loginsPerSecond << ",\n"
			<< "\t\"lostWhispers\": " << report.lostWhispers << ",\n"
			<< "\t\"lostSaves\": " << report.lostSaves << ",\n";

		WriteLatency(out, "whisperMs", report.whisper);
		WriteLatency(out, "saveMs", report.save);
		WriteLatency(out, "enterWorldMs", report.enterWorld);
		WriteLatency(out, "mapChangeMs", report.mapChange);
		WriteLatency(out, "scheduleDelayMs", report.scheduleDelay);

		out << "\t\"actions\": {";
		for (size_t i = 0; i < report.actions.size(); ++i)
		{
			out << (i ? ", " : " ") << "\"" << GetName(static_cast<LoadAction>(i)) << "\": " << report.actions[i];
		}
		out << " },\n\t\"failures\": {";
		bool isFirst = true;
		for (const auto& [failure, count] : report.failures)
		{
			out << (isFirst ? " " : ", ") << "\"" << Escape(failure) << "\": " << count;
			isFirst = false;
		}
		out << " }\n}\n";
		return out.str();
	}
}
