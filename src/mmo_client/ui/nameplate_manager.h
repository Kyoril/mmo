// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "frame_ui/frame.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>

namespace mmo
{
	class Camera;
	class GamePlayerC;
	class GameUnitC;
	class NameplateFrame;
	class UnitNameFrame;

	/// Manages the in-world unit nameplates: decides per frame which nearby units should
	/// show a plate (based on the Nameplate* console variables), creates and removes the
	/// plate frames accordingly and keeps them positioned over their units.
	///
	/// The plates live in a dedicated full-screen container frame under the WorldFrame so
	/// they render below the regular UI but stay clickable above the chat bubbles.
	class NameplateManager final : public NonCopyable
	{
	public:
		/// Callback invoked when a plate is right-clicked, mirroring a right-click on the
		/// unit itself. Passed on to every created plate frame.
		using InteractHandler = std::function<void(GameUnitC&)>;

	public:
		/// Sets the handler invoked when a nameplate is right-clicked.
		void SetInteractHandler(InteractHandler handler) { m_interactHandler = std::move(handler); }

		/// Per-frame update driven by WorldState::OnIdle.
		void Update(float elapsed, Camera& camera);

		/// Gets the top edge (in ui units) of the label currently shown above a unit, as of the last
		/// Update: its nameplate, or the floating name text of the selected unit.
		/// @returns nullopt if the unit shows neither.
		[[nodiscard]] std::optional<float> GetVisibleLabelTop(ObjectGuid unitGuid) const;

		/// Releases all plate frames and the container layer. Must be called before the
		/// frame tree is torn down (world leave / UI reload) so the shared_ptrs don't
		/// keep the old WorldFrame alive.
		void Clear();

	private:
		/// Snapshot of the nameplate console variable values for one update.
		struct Filters
		{
			bool enemyNpcs = true;
			bool enemyPlayers = true;
			bool friendlyNpcs = false;
			bool friendlyPlayers = false;
			bool enemyPets = false;
			bool friendlyPets = false;
			float maxDistance = 40.0f;
			bool hideOccluded = true;
		};

		/// Reads the current console variable values.
		[[nodiscard]] static Filters ReadFilters();

		/// Determines whether the given unit should currently show a nameplate.
		[[nodiscard]] static bool ShouldShowNameplate(GameUnitC& unit, const GamePlayerC& player, const Filters& filters);

		/// Tests a few units per frame, in turn, for geometry between them and the camera and advances
		/// the fade of all plates.
		void UpdateOcclusion(float elapsed, const Camera& camera, bool hideOccluded);

		/// Lazily creates the container frame under the WorldFrame.
		/// @returns false if the WorldFrame doesn't exist (yet).
		bool EnsureLayer();

	private:
		/// Container frame parented under the WorldFrame so nameplates render above the
		/// 3D world (and the chat bubbles) but below the regular UI.
		FramePtr m_layer;

		/// All active nameplates, keyed by the unit GUID they follow.
		std::map<ObjectGuid, std::shared_ptr<NameplateFrame>> m_nameplates;

		/// Unit whose sight was tested last. The next test goes on with the unit behind it.
		ObjectGuid m_lastSightTest = 0;

		/// Sight tests that are due, with the fraction left over from earlier frames.
		float m_pendingSightTests = 0.0f;

		/// Name text of the selected unit, shown while it has no visible nameplate.
		std::shared_ptr<UnitNameFrame> m_unitName;

		/// Counter used to give every created plate frame a unique name.
		uint32 m_nameplateCounter = 0;

		/// Handler passed to every created plate frame for right-click interactions.
		InteractHandler m_interactHandler;
	};
}
