// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_registry.h"

#include "base/utilities.h"
#include "log/default_log_levels.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace mmo
{
	CharacterRegistry::CharacterRegistry(RaiseNumber raise, FindNode findNode)
		: m_raise(std::move(raise))
		, m_findNode(std::move(findNode))
	{
	}

	void CharacterRegistry::Claim(const uint64 character, const WorkerId worker, const uint64 claim, Answer answer)
	{
		if (m_isGathering)
		{
			answer(std::nullopt);
			return;
		}

		std::deque<Claimant>& claims = m_claims[character];
		claims.push_back({ worker, claim, std::move(answer) });
		if (claims.size() == 1)
		{
			Grant(character);
		}
	}

	void CharacterRegistry::Release(const uint64 character, const WorkerId worker, const uint64 claim, const std::optional<Keeper>& keeper)
	{
		if (m_isGathering)
		{
			m_untilOpen.emplace_back([=, this]() { Release(character, worker, claim, keeper); });
			return;
		}

		const auto it = m_claims.find(character);
		if (it == m_claims.end())
		{
			return;
		}

		std::deque<Claimant>& claims = it->second;
		const auto released = std::ranges::find_if(claims, [&](const Claimant& claimant) { return claimant.worker == worker && claimant.claim == claim; });
		if (released == claims.end())
		{
			return;
		}

		if (const Answer answer = std::exchange(released->answer, nullptr))
		{
			answer(std::nullopt);
		}

		switch (released->state)
		{
		case State::Waiting:
			claims.erase(released);
			break;
		case State::AwaitingNode:
			RemoveFirst(character);
			break;
		case State::AskingNode:
		case State::Raising:
			released->isReleased = true;
			break;
		case State::Held:
			released->keeper = keeper;
			Forget(character, keeper ? std::optional(keeper->node) : std::nullopt);
			if (keeper)
			{
				Settle(character);
			}
			else
			{
				RemoveFirst(character);
			}
			break;
		default:
			// It is over already.
			break;
		}
	}

	void CharacterRegistry::Grant(const uint64 character)
	{
		if (m_awaitedNodes.empty())
		{
			Raise(character);
			return;
		}

		Claimant& first = m_claims.at(character).front();
		first.state = State::AskingNode;
		m_findNode(character, [this, character, worker = first.worker, claim = first.claim](const std::optional<NodeId> node) { OnNodeFound(character, worker, claim, node); });
	}

	void CharacterRegistry::OnNodeFound(const uint64 character, const WorkerId worker, const uint64 claim, const std::optional<NodeId> node)
	{
		const auto it = m_claims.find(character);
		if (it == m_claims.end())
		{
			return;
		}

		// The node may have returned meanwhile and brought the character. Then it is asked for again later.
		Claimant& first = it->second.front();
		if (first.state != State::AskingNode || first.worker != worker || first.claim != claim)
		{
			return;
		}

		if (first.isReleased)
		{
			RemoveFirst(character);
		}
		else if (!node)
		{
			OnRaised(character, std::nullopt);
		}
		else if (m_awaitedNodes.contains(*node))
		{
			ILOG("Character " << log_hex_digit(character) << " may be on world node " << *node << ", which has not returned yet");
			first.state = State::AwaitingNode;
			m_onAwaitedNodes[character] = *node;
		}
		else
		{
			Raise(character);
		}
	}

	void CharacterRegistry::Raise(const uint64 character)
	{
		m_claims.at(character).front().state = State::Raising;
		m_raise(character, 0, [this, character](const std::optional<uint64> session) { OnRaised(character, session); });
	}

	void CharacterRegistry::OnRaised(const uint64 character, const std::optional<uint64> session)
	{
		Claimant& first = m_claims.at(character).front();
		first.state = State::Held;
		first.session = session.value_or(0);
		if (first.isReleased)
		{
			RemoveFirst(character);
			return;
		}

		// Whoever is refused still releases the claim.
		std::exchange(first.answer, nullptr)(first.session != 0 ? session : std::nullopt);
	}

	void CharacterRegistry::RemoveWorker(const WorkerId worker)
	{
		if (m_isGathering)
		{
			m_untilOpen.emplace_back([=, this]() { RemoveWorker(worker); });
			return;
		}

		std::vector<uint64> lost;
		std::vector<uint64> unwanted;
		for (auto& [character, claims] : m_claims)
		{
			std::erase_if(claims, [worker](const Claimant& claimant) { return claimant.worker == worker && claimant.state == State::Waiting; });
			Claimant& first = claims.front();
			if (first.worker != worker)
			{
				continue;
			}

			if (first.state == State::AwaitingNode)
			{
				unwanted.push_back(character);
			}
			else if (first.state == State::AskingNode || first.state == State::Raising)
			{
				first.answer = nullptr;
				first.isReleased = true;
			}
			else if (first.state == State::Held)
			{
				lost.push_back(character);
			}
		}

		for (const uint64 character : lost)
		{
			Settle(character);
		}
		for (const uint64 character : unwanted)
		{
			RemoveFirst(character);
		}
	}

	void CharacterRegistry::OnWorkerLinkLost(const NodeId node, const WorkerLinkReport& report)
	{
		if (m_isGathering)
		{
			m_untilOpen.emplace_back([=, this]() { OnWorkerLinkLost(node, report); });
			return;
		}

		std::vector<std::pair<uint64, CharacterStay>> needed;
		for (const auto& [character, stay] : report.kept)
		{
			if (IsNeeded(node, { character, stay }))
			{
				needed.emplace_back(character, stay);
			}
			else
			{
				forgetKept(node, { character, stay });
			}
		}
		m_kept.OnReport(node, report.worker, report.link, needed);
		AdvanceAll();
	}

	void CharacterRegistry::OnKeptWritten(const NodeId node, const KeptStay& kept)
	{
		if (m_isGathering)
		{
			m_untilOpen.emplace_back([=, this]() { OnKeptWritten(node, kept); });
			return;
		}

		const NodeStay written{ kept.stay, node };
		m_kept.Remove(kept.character, written);
		if (!m_settling.contains(kept.character))
		{
			return;
		}

		Claimant& first = m_claims.at(kept.character).front();
		if (first.state == State::Writing && first.writer == written)
		{
			first.state = State::Settling;
			Advance(kept.character);
		}
	}

	void CharacterRegistry::OnNodeLost(const NodeId node)
	{
		if (m_isGathering)
		{
			m_untilOpen.emplace_back([=, this]() { OnNodeLost(node); });
			return;
		}

		m_kept.OnNodeLost(node);
		for (const uint64 character : m_settling)
		{
			Claimant& first = m_claims.at(character).front();
			if (first.state == State::Writing && first.writer.node == node)
			{
				first.state = State::Settling;
			}
		}
		AdvanceAll();
		StopAwaiting(node);
	}

	void CharacterRegistry::OnNodeCharacter(const WorkerId worker, const Keeper& keeper, const KeptStay& stay)
	{
		Claimant* const first = FindFromNodes(stay);
		if (!first)
		{
			// What the node keeps of it is not needed when it reports the link.
			return;
		}

		// The first node that tells of it is enough to wait for. A second one means that the character has changed nodes.
		first->keeper = first->worker == 0 ? std::optional(keeper) : std::nullopt;
		first->worker = worker;
	}

	void CharacterRegistry::OnKeptReturned(const NodeId node, const KeptStay& kept)
	{
		if (!FindFromNodes(kept) && !IsNeeded(node, kept))
		{
			forgetKept(node, kept);
			return;
		}

		m_kept.Add(kept.character, { kept.stay, node });
		if (m_settling.contains(kept.character))
		{
			Advance(kept.character);
		}
	}

	CharacterRegistry::Claimant* CharacterRegistry::FindFromNodes(const KeptStay& stay)
	{
		if (IsTaken(stay.character))
		{
			Claimant& first = m_claims.at(stay.character).front();
			if (!first.isFromNodes || stay.stay.session < first.session)
			{
				return nullptr;
			}
			if (stay.stay.session > first.session)
			{
				Forget(stay.character);
				first.session = stay.stay.session;
				first.worker = 0;
				first.keeper.reset();
			}
			return &first;
		}

		std::deque<Claimant>& claims = m_claims[stay.character];
		if (!claims.empty())
		{
			// It waits behind this one now, and asks again when it is its turn.
			m_onAwaitedNodes.erase(stay.character);
			claims.front().state = State::Waiting;
			if (claims.front().isReleased)
			{
				claims.pop_front();
			}
		}

		// Nobody advances it yet: more nodes may tell of it.
		Claimant& claimant = claims.emplace_front();
		claimant.state = State::Settling;
		claimant.session = stay.stay.session;
		claimant.isFromNodes = true;
		m_settling.insert(stay.character);
		return &claimant;
	}

	void CharacterRegistry::OnClaimReturned(const uint64 character, const WorkerId worker, const uint64 claim, const uint64 session)
	{
		std::deque<Claimant>& claims = m_claims[character];
		if (!claims.empty())
		{
			// The database takes nothing from the one with the lower number.
			const bool isLater = session > claims.front().session;
			const WorkerId loser = isLater ? claims.front().worker : worker;
			WLOG("Workers " << claims.front().worker << " and " << worker << " both have character " << log_hex_digit(character) << ", worker " << loser << " loses it");
			displaced(loser, character);
			if (!isLater)
			{
				return;
			}
			claims.pop_front();
		}

		Claimant& claimant = claims.emplace_front();
		claimant.worker = worker;
		claimant.claim = claim;
		claimant.state = State::Held;
		claimant.session = session;
	}

	bool CharacterRegistry::IsTaken(const uint64 character) const
	{
		const auto it = m_claims.find(character);
		return it != m_claims.end() && it->second.front().state > State::AwaitingNode;
	}

	void CharacterRegistry::OnNodeReturned(const NodeId node)
	{
		StopAwaiting(node);
	}

	void CharacterRegistry::StopAwaiting(const NodeId node)
	{
		m_awaitedNodes.erase(node);
		std::vector<uint64> characters;
		for (const auto& [character, of] : m_onAwaitedNodes)
		{
			if (of == node)
			{
				characters.push_back(character);
			}
		}
		for (const uint64 character : characters)
		{
			m_onAwaitedNodes.erase(character);
			Raise(character);
		}
		AdvanceAll();
	}

	void CharacterRegistry::Open(const std::vector<NodeId>& awaited)
	{
		m_isGathering = false;
		if (m_findNode)
		{
			m_awaitedNodes = { awaited.begin(), awaited.end() };
		}
		for (const std::function<void()>& work : std::exchange(m_untilOpen, {}))
		{
			work();
		}
		AdvanceAll();
	}

	void CharacterRegistry::Update()
	{
		for (const uint64 character : std::exchange(m_failed, {}))
		{
			Advance(character);
		}
	}

	void CharacterRegistry::Settle(const uint64 character)
	{
		m_claims.at(character).front().state = State::Settling;
		m_settling.insert(character);
		Advance(character);
	}

	void CharacterRegistry::Advance(const uint64 character)
	{
		Claimant& first = m_claims.at(character).front();
		if (m_isGathering || first.state != State::Settling || (first.isFromNodes && !m_awaitedNodes.empty()) ||
			!(first.keeper ? m_kept.IsSettled(first.worker, first.keeper->node, first.keeper->link) : m_kept.IsSettled(first.worker)))
		{
			return;
		}

		if (!m_kept.GetNext(character))
		{
			RemoveFirst(character);
			return;
		}

		// Whoever wrote for it before may still be at it, and must not get in between.
		m_failed.erase(character);
		first.state = State::RaisingToWrite;
		m_raise(character, first.session, [this, character](const std::optional<uint64> session) { OnRaisedToWrite(character, session); });
	}

	void CharacterRegistry::OnRaisedToWrite(const uint64 character, const std::optional<uint64> session)
	{
		Claimant& first = m_claims.at(character).front();
		first.state = State::Settling;
		if (!session)
		{
			WLOG("What the nodes keep of character " << log_hex_digit(character) << " cannot be written yet, the database has failed");
			m_failed.insert(character);
			return;
		}
		if (*session == 0)
		{
			WLOG("What the nodes keep of character " << log_hex_digit(character) << " is older than its last session, or it does not exist. It is forgotten");
			Forget(character);
		}

		// The node may be gone by now.
		const std::optional<NodeStay> next = m_kept.GetNext(character);
		if (!next)
		{
			RemoveFirst(character);
			return;
		}

		ILOG("World node " << next->node << " is told to have written what it keeps of character " << log_hex_digit(character));
		first.state = State::Writing;
		first.writer = *next;
		writeKept(next->node, { character, next->stay }, *session);
	}

	void CharacterRegistry::AdvanceAll()
	{
		// They leave it on the way.
		for (const uint64 character : std::vector<uint64>(m_settling.begin(), m_settling.end()))
		{
			Advance(character);
		}
	}

	bool CharacterRegistry::IsNeeded(const NodeId node, const KeptStay& kept) const
	{
		const auto it = m_claims.find(kept.character);
		if (it == m_claims.end())
		{
			return false;
		}

		// Otherwise the character was given back in order, and the node only did not hear of it.
		const Claimant& first = it->second.front();
		return first.session == kept.stay.session && (first.isFromNodes || !first.keeper || first.keeper->node == node);
	}

	void CharacterRegistry::Forget(const uint64 character, const std::optional<NodeId> except)
	{
		for (const NodeStay& kept : m_kept.Get(character))
		{
			if (kept.node != except)
			{
				m_kept.Remove(character, kept);
				forgetKept(kept.node, { character, kept.stay });
			}
		}
	}

	void CharacterRegistry::RemoveFirst(const uint64 character)
	{
		m_settling.erase(character);
		m_failed.erase(character);
		m_onAwaitedNodes.erase(character);
		const auto it = m_claims.find(character);
		it->second.pop_front();
		if (it->second.empty())
		{
			m_claims.erase(it);
			return;
		}
		Grant(character);
	}
}
