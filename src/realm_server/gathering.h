// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "database.h"
#include "node_id.h"

#include "base/clock.h"
#include "base/constants.h"
#include "base/non_copyable.h"
#include "base/signal.h"

#include <functional>
#include <map>
#include <vector>

namespace mmo
{
	/// Waits for the workers and world nodes of the last hub before the services of the next one open. Until then nobody is refused for what the
	/// hub does not know yet.
	///
	/// Main thread only.
	class Gathering final : public NonCopyable
	{
	public:
		/// How long the services wait. A process that lives comes back within seconds.
		static constexpr GameTime Limit = constants::OneSecond * 30;

		/// How long world nodes may come back. Giving one up costs everybody on it the game, and it does not need the hub meanwhile.
		static constexpr GameTime NodeLimit = constants::OneMinute * 2;

		/// @param expected Who was logged in at the last hub.
		explicit Gathering(const std::vector<HubMember>& expected, std::function<GameTime()> now);

	public:
		/// Fired when a worker does not come back, before opened if that has not happened yet.
		signal<void(WorkerId worker)> workerMissing;

		/// Fired when a world node does not come back.
		signal<void(NodeId node)> nodeMissing;

		/// Fired once when the services can open.
		signal<void()> opened;

	public:
		/// Begins to wait. Without anybody to wait for it opens at once.
		void Start();

		/// Somebody has come back and told everything it knows.
		void OnReported(LinkKind kind, uint64 number);

		/// A process that starts has logged in: whoever had its name before is gone.
		void OnJoined(LinkKind kind, const String& name);

		/// Gives up whoever is late. To be called several times a second.
		void Update();

		[[nodiscard]] bool IsOpen() const { return m_isOpen; }

		/// Whether somebody with this name and number may still come back.
		[[nodiscard]] bool IsAwaited(LinkKind kind, const String& name, uint64 number) const;

		/// Gets the world nodes that may still come back.
		[[nodiscard]] std::vector<NodeId> GetAwaitedNodes() const;

	private:
		using Key = std::pair<LinkKind, uint64>;

		void GiveUp(const Key& key);
		void GiveUpAll(LinkKind kind);
		void OpenIfComplete();
		void Open();

	private:
		std::function<GameTime()> m_now;

		/// Whoever has not reported, with its name.
		std::map<Key, String> m_awaited;
		GameTime m_start = 0;
		bool m_isStarted = false;
		bool m_isOpen = false;
	};
}
