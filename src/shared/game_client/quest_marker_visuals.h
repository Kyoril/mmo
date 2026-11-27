// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "game/quest.h"
#include "game/traversal.h"

#include <vector>

namespace mmo
{
	class Scene;
	class SceneNode;
	class ParticleSystem;

	/// @brief An area trigger drawn for players on a quest (a ribbon to fly through, for example).
	struct QuestMarkerVolume
	{
		/// The volume (sphere or yaw-rotated box; strength is unused).
		UpdraftVolume volume;

		/// Quest the marker belongs to.
		uint32 questId = 0;

		/// Requirement index of the objective the marker credits.
		uint32 objectiveIndex = 0;
	};

	/// @brief Whether a quest marker is drawn: its quest is incomplete and its objective has no credit yet.
	[[nodiscard]] constexpr bool IsQuestMarkerVisible(const uint32 questStatus, const uint8 objectiveCounter)
	{
		return questStatus == quest_status::Incomplete && objectiveCounter == 0;
	}

	/// @brief Looks the marker's quest up in the player's quest log (IsQuestMarkerVisible).
	/// @param log The quest log slots.
	/// @param count Number of slots.
	/// @param questId The marker's quest.
	/// @param objectiveIndex The marker's objective (counters index, below 4).
	[[nodiscard]] inline bool IsQuestMarkerVisibleInLog(const QuestField* log, const uint32 count, const uint32 questId, const uint32 objectiveIndex)
	{
		if (objectiveIndex >= 4)
		{
			return false;
		}

		for (uint32 i = 0; i < count; ++i)
		{
			if (log[i].questId == questId)
			{
				return IsQuestMarkerVisible(log[i].status, log[i].counters[objectiveIndex]);
			}
		}

		return false;
	}

	/// @brief One edge of the glowing gate a box quest marker is drawn as.
	struct QuestMarkerGateEdge
	{
		/// Centre of the edge, relative to the marker's centre in its local (unrotated) frame.
		Vector3 offset;

		/// Full size of the edge's emitter box.
		Vector3 extents;

		/// Velocity of the light streaming along the edge.
		Vector3 velocity;
	};

	/// Thickness of a gate edge, in metres.
	constexpr float QuestMarkerGateEdgeThickness = 0.4f;

	/// Speed of the light streaming along a gate edge, in metres per second.
	constexpr float QuestMarkerGateFlowSpeed = 2.5f;

	/// @brief Gets the gate a box quest marker is drawn as: two posts and a lintel standing across the
	///	volume's shorter horizontal axis (the flight runs along it), in the middle of the volume.
	[[nodiscard]] inline std::vector<QuestMarkerGateEdge> GetQuestMarkerGateEdges(const UpdraftVolume& volume)
	{
		const Vector3& half = volume.halfExtents;
		const float t = QuestMarkerGateEdgeThickness;
		const float flow = QuestMarkerGateFlowSpeed;
		std::vector<QuestMarkerGateEdge> edges;
		if (half.x <= half.z)
		{
			// Flight along x: the gate spans z.
			edges.push_back({ Vector3(0.0f, 0.0f, -half.z), Vector3(t, half.y * 2.0f, t), Vector3(0.0f, flow, 0.0f) });
			edges.push_back({ Vector3(0.0f, 0.0f, half.z), Vector3(t, half.y * 2.0f, t), Vector3(0.0f, flow, 0.0f) });
			edges.push_back({ Vector3(0.0f, half.y, 0.0f), Vector3(t, t, half.z * 2.0f), Vector3(0.0f, 0.0f, flow) });
		}
		else
		{
			// Flight along z: the gate spans x.
			edges.push_back({ Vector3(-half.x, 0.0f, 0.0f), Vector3(t, half.y * 2.0f, t), Vector3(0.0f, flow, 0.0f) });
			edges.push_back({ Vector3(half.x, 0.0f, 0.0f), Vector3(t, half.y * 2.0f, t), Vector3(0.0f, flow, 0.0f) });
			edges.push_back({ Vector3(0.0f, half.y, 0.0f), Vector3(half.x * 2.0f, t, t), Vector3(flow, 0.0f, 0.0f) });
		}
		return edges;
	}

	/// @brief Draws quest marker volumes as glowing gates while the local player needs them.
	class QuestMarkerVisuals final : public NonCopyable
	{
	public:
		explicit QuestMarkerVisuals(Scene& scene);

		~QuestMarkerVisuals();

	public:
		/// @brief Replaces the markers (all start hidden until UpdateVisibility).
		void Show(const std::vector<QuestMarkerVolume>& markers);

		/// @brief Destroys all markers.
		void Clear();

		/// @brief Shows the markers the player still needs.
		/// @param log The player's quest log slots.
		/// @param count Number of slots.
		void UpdateVisibility(const QuestField* log, uint32 count);

	private:
		struct Marker
		{
			std::vector<SceneNode*> nodes;
			std::vector<ParticleSystem*> emitters;
			uint32 questId{0};
			uint32 objectiveIndex{0};
			bool visible{false};
		};

		Scene& m_scene;
		std::vector<Marker> m_markers;
	};
}
