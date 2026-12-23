// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "node_id.h"

#include "base/non_copyable.h"
#include "base/typedefs.h"

#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace mmo
{
	/// Knows which world node currently simulates a character.
	///
	/// A node saves a character while removing it. Until it reported the removal, nobody else may
	/// load the character: the load would see old data, and the late save would overwrite the new
	/// session. Used on the io thread only.
	class CharacterOwnership final : public NonCopyable
	{
	public:
		/// Makes a node the owner, right before the character is sent to it.
		/// @param characterGuid The character.
		/// @param node The node that simulates it from now on.
		void Acquire(uint64 characterGuid, NodeId node);

		/// The node saved and removed the character. Ignored unless it is the current owner.
		/// @param characterGuid The character.
		/// @param node The reporting node.
		void Release(uint64 characterGuid, NodeId node);

		/// The node is gone, and with it everything it had not saved yet.
		/// @param node The lost node.
		void ReleaseNode(NodeId node);

		/// Runs a callback as soon as no node owns the character: at once, or after the release.
		/// @param characterGuid The character.
		/// @param released Called exactly once.
		void WhenReleased(uint64 characterGuid, std::function<void()> released);

		/// Gets the node that simulates the character, if any.
		[[nodiscard]] std::optional<NodeId> GetOwner(uint64 characterGuid) const;

	private:
		void NotifyReleased(uint64 characterGuid);

	private:
		std::map<uint64, NodeId> m_owners;
		std::map<uint64, std::vector<std::function<void()>>> m_waiting;
	};
}
