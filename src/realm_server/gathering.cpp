// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "gathering.h"

#include "log/default_log_levels.h"

#include <algorithm>
#include <ranges>

namespace mmo
{
	Gathering::Gathering(const std::vector<HubMember>& expected, std::function<GameTime()> now)
		: m_now(std::move(now))
	{
		for (const HubMember& member : expected)
		{
			m_awaited.emplace(Key(member.kind, member.number), member.name);
		}
	}

	void Gathering::Start()
	{
		m_isStarted = true;
		m_start = m_now();
		if (!m_awaited.empty())
		{
			ILOG("Waiting for " << m_awaited.size() << " workers and world nodes of the last hub");
		}
		OpenIfComplete();
	}

	void Gathering::OnReported(const LinkKind kind, const uint64 number)
	{
		m_awaited.erase(Key(kind, number));
		OpenIfComplete();
	}

	void Gathering::OnJoined(const LinkKind kind, const String& name)
	{
		const auto it = std::ranges::find_if(m_awaited, [kind, &name](const auto& entry) { return entry.first.first == kind && entry.second == name; });
		if (it != m_awaited.end())
		{
			GiveUp(Key(it->first));
			OpenIfComplete();
		}
	}

	void Gathering::Update()
	{
		if (!m_isStarted || m_awaited.empty())
		{
			return;
		}

		const GameTime waited = m_now() - m_start;
		if (waited >= Limit)
		{
			GiveUpAll(LinkKind::Worker);
			Open();
		}
		if (waited >= NodeLimit)
		{
			GiveUpAll(LinkKind::Node);
		}
	}

	bool Gathering::IsAwaited(const LinkKind kind, const String& name, const uint64 number) const
	{
		const auto it = m_awaited.find(Key(kind, number));
		return it != m_awaited.end() && it->second == name;
	}

	std::vector<NodeId> Gathering::GetAwaitedNodes() const
	{
		std::vector<NodeId> nodes;
		for (const Key& key : m_awaited | std::views::keys)
		{
			if (key.first == LinkKind::Node)
			{
				nodes.push_back(key.second);
			}
		}
		return nodes;
	}

	void Gathering::GiveUp(const Key& key)
	{
		const auto entry = m_awaited.extract(key);
		WLOG((key.first == LinkKind::Worker ? "Worker " : "World node ") << entry.mapped() << " of the last hub does not come back");
		if (key.first == LinkKind::Worker)
		{
			workerMissing(static_cast<WorkerId>(key.second));
		}
		else
		{
			nodeMissing(key.second);
		}
	}

	void Gathering::GiveUpAll(const LinkKind kind)
	{
		const auto isOfKind = [kind](const auto& entry) { return entry.first.first == kind; };
		for (auto it = std::ranges::find_if(m_awaited, isOfKind); it != m_awaited.end(); it = std::ranges::find_if(m_awaited, isOfKind))
		{
			GiveUp(Key(it->first));
		}
	}

	void Gathering::OpenIfComplete()
	{
		if (m_isStarted && m_awaited.empty())
		{
			Open();
		}
	}

	void Gathering::Open()
	{
		if (!m_isOpen)
		{
			m_isOpen = true;
			opened();
		}
	}
}
