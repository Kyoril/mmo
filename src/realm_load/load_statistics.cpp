// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "load_statistics.h"

#include "log/default_log_levels.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>

namespace mmo
{
	namespace
	{
		void WriteDistribution(std::ostream& out, const char* name, const LatencyStatistics& latency)
		{
			out << "\"" << name << "\": { \"count\": " << latency.GetCount()
				<< ", \"p50\": " << latency.GetPercentile(50.0)
				<< ", \"p99\": " << latency.GetPercentile(99.0)
				<< ", \"max\": " << latency.GetMaximum() << " }";
		}

		void WriteLatency(std::ostream& out, const char* name, const LatencyStatistics& latency)
		{
			out << "\t";
			WriteDistribution(out, name, latency);
			out << ",\n";
		}

		void WriteRequests(std::ostream& out, const char* name, const LoadReport::RequestLatencies& requests)
		{
			out << "\t\"" << name << "\": {\n";
			for (size_t i = 0; i < requests.size(); ++i)
			{
				out << "\t\t";
				WriteDistribution(out, GetName(static_cast<HubRequest>(i)), requests[i]);
				out << (i + 1 < requests.size() ? ",\n" : "\n");
			}
			out << "\t},\n";
		}

		String Escape(const String& text);

		void WriteFailures(std::ostream& out, const std::map<String, uint64>& failures)
		{
			out << "\t\"failures\": {";
			bool isFirst = true;
			for (const auto& [failure, count] : failures)
			{
				out << (isFirst ? " " : ", ") << "\"" << Escape(failure) << "\": " << count;
				isFirst = false;
			}
			out << " }\n";
		}

		template<typename Report>
		bool PublishReport(const Report& report, const String& fileName)
		{
			const String json = ToJson(report);
			std::cout << json << std::flush;
			if (!fileName.empty())
			{
				std::ofstream file(fileName, std::ios::trunc);
				file << json;
				if (!file)
				{
					ELOG("Could not write the report to " << fileName);
				}
			}

			String reason;
			const bool isValid = IsValid(report, reason);
			if (!isValid)
			{
				ELOG("The run does not count: " << reason);
			}
			return isValid;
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

	const char* GetName(const HubRequest request)
	{
		switch (request)
		{
		case HubRequest::Verify: return "verify";
		case HubRequest::OpenSession: return "openSession";
		case HubRequest::Claim: return "claim";
		case HubRequest::OpenFriends: return "openFriends";
		case HubRequest::OpenGroup: return "openGroup";
		case HubRequest::Place: return "place";
		case HubRequest::Hold: return "hold";
		case HubRequest::Find: return "find";
		default: return "unknown";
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
		const auto isTooMany = [&report](const uint32 count) { return count * 100ull > report.clients; };

		std::ostringstream out;
		if (report.clients == 0 || isTooMany(report.clients - std::min(report.fewestInWorld, report.clients)))
		{
			out << "only " << report.fewestInWorld << " of " << report.clients << " clients stayed in the world";
		}
		else if (report.duration == 0)
		{
			out << "nothing was measured";
		}
		else if (isTooMany(report.lostClients))
		{
			out << report.lostClients << " of " << report.clients << " clients lost their connection";
		}
		else if (isTooMany(report.withoutGroup))
		{
			out << report.withoutGroup << " clients were not in the group they should have";
		}
		else if (report.failedSaves > 0)
		{
			out << "the realm could not save " << report.failedSaves << " times";
		}
		else if (report.lostWhispers > 0)
		{
			out << report.lostWhispers << " whispers were not answered in time";
		}
		else if (report.lostSaves > 0)
		{
			out << report.lostSaves << " saves were not confirmed in time";
		}
		else if (report.unansweredRequests > 0)
		{
			out << report.unansweredRequests << " requests were not answered";
		}
		else if (report.scheduleDelay.GetPercentile(99.0) > report.maxScheduleDelay)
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
			<< "\t\"lostClients\": " << report.lostClients << ",\n"
			<< "\t\"withoutGroup\": " << report.withoutGroup << ",\n"
			<< "\t\"durationMs\": " << report.duration << ",\n"
			<< "\t\"loginsPerSecond\": " << report.loginsPerSecond << ",\n"
			<< "\t\"lostWhispers\": " << report.lostWhispers << ",\n"
			<< "\t\"lostSaves\": " << report.lostSaves << ",\n"
			<< "\t\"unwrittenSaves\": " << report.unwrittenSaves << ",\n"
			<< "\t\"failedSaves\": " << report.failedSaves << ",\n"
			<< "\t\"skippedActions\": " << report.skippedActions << ",\n";

		WriteLatency(out, "whisperMs", report.whisper);
		WriteLatency(out, "saveMs", report.save);
		WriteLatency(out, "enterWorldMs", report.enterWorld);
		WriteLatency(out, "mapChangeMs", report.mapChange);
		WriteLatency(out, "scheduleDelayMs", report.scheduleDelay);

		if (std::ranges::any_of(report.requests, [](const LatencyStatistics& latency) { return latency.GetCount() > 0; }))
		{
			out << "\t\"unansweredRequests\": " << report.unansweredRequests << ",\n";
			WriteRequests(out, "requestMs", report.requests);
			WriteRequests(out, "loginRequestMs", report.loginRequests);
		}

		out << "\t\"actions\": {";
		for (size_t i = 0; i < report.actions.size(); ++i)
		{
			out << (i ? ", " : " ") << "\"" << GetName(static_cast<LoadAction>(i)) << "\": " << report.actions[i];
		}
		out << " },\n";
		WriteFailures(out, report.failures);
		out << "}\n";
		return out.str();
	}

	bool IsValid(const LoginReport& report, String& reason)
	{
		uint64 failed = 0;
		for (const auto& [failure, count] : report.failures)
		{
			failed += count;
		}

		std::ostringstream out;
		if (report.duration == 0 || report.login.GetCount() == 0)
		{
			out << "nobody logged in";
		}
		else if (failed > 0 || report.login.GetCount() != report.started)
		{
			out << report.started - report.login.GetCount() << " of " << report.started << " logins failed";
		}
		else if (report.scheduleDelay.GetPercentile(99.0) > LoginReport::MaxScheduleDelay)
		{
			out << "the tool itself is too slow: " << report.scheduleDelay.GetPercentile(99.0) << " ms behind its schedule";
		}

		reason = out.str();
		return reason.empty();
	}

	String ToJson(const LoginReport& report)
	{
		String reason;
		const bool isValid = IsValid(report, reason);

		std::ostringstream out;
		out << "{\n"
			<< "\t\"valid\": " << (isValid ? "true" : "false") << ",\n"
			<< "\t\"reason\": \"" << Escape(reason) << "\",\n"
			<< "\t\"loginsPerSecond\": " << report.loginsPerSecond << ",\n"
			<< "\t\"durationMs\": " << report.duration << ",\n"
			<< "\t\"started\": " << report.started << ",\n";
		WriteLatency(out, "loginMs", report.login);
		WriteLatency(out, "scheduleDelayMs", report.scheduleDelay);
		WriteFailures(out, report.failures);
		out << "}\n";
		return out.str();
	}

	bool Publish(const LoadReport& report, const String& fileName) { return PublishReport(report, fileName); }
	bool Publish(const LoginReport& report, const String& fileName) { return PublishReport(report, fileName); }
}
