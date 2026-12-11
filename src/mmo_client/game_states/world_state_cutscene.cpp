// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The world state's side of cutscenes: it gives the camera, the ui and the player's input to the
// CutscenePlayer while a cutscene plays and takes them back afterwards, and it makes sure the world
// is loaded where the camera cuts to. See docs/cutscenes.md.

#include "world_state.h"

#include "loading_screen.h"
#include "player_controller.h"
#include "systems/cutscene_player.h"

#include "deferred_shading/deferred_renderer.h"
#include "frame_ui/frame_mgr.h"
#include "game_client/game_unit_c.h"
#include "game_client/object_mgr.h"
#include "game_client/world_streaming_utils.h"
#include "log/default_log_levels.h"
#include "scene_graph/camera.h"
#include "terrain/page.h"
#include "terrain/far_terrain.h"
#include "terrain/terrain.h"

#include <chrono>
#include <thread>

namespace mmo
{
	namespace
	{
		/// The picture stays black at least this long after a cut: the server has to notice the cut and
		/// send the units there.
		constexpr float CutsceneMinHoldSeconds = 0.5f;

		/// The picture stays black at most this long for units whose models are still being read.
		constexpr float CutsceneMaxHoldSeconds = 1.5f;

		/// How much further away than during play objects are still drawn.
		constexpr float CutsceneRenderingDistanceScale = 4.0f;

		/// Radius in chunks grass is placed around the camera during a cutscene.
		constexpr int32 CutsceneFoliageRadius = 5;

		/// Middle of a terrain page in world space.
		Vector3 GetPageCenter(const PagePosition& page)
		{
			constexpr float pageSize = static_cast<float>(terrain::constants::PageSize);
			return Vector3(
				(static_cast<float>(page.x()) - 31.5f) * pageSize,
				0.0f,
				(static_cast<float>(page.y()) - 31.5f) * pageSize);
		}
	}

	bool WorldState::IsCutsceneActive() const
	{
		return m_cutscenePlayer && (m_cutscenePlayer->IsPlaying() || m_cutscenePlayer->HasPending());
	}

	bool WorldState::IsWorldLoadedAround(const Vector3& position) const
	{
		// The world is loaded three pages wide around that page at least
		const PagePosition centerPage = GetStreamingPage();
		const int32 pageX = static_cast<int32>(GetTerrainPageIndex(position.x));
		const int32 pageZ = static_cast<int32>(GetTerrainPageIndex(position.z));

		return std::abs(pageX - static_cast<int32>(centerPage.x())) <= 1 &&
			std::abs(pageZ - static_cast<int32>(centerPage.y())) <= 1;
	}

	bool WorldState::IsTerrainLoadedAt(const Vector3& position) const
	{
		if (!m_worldInstance || !m_worldInstance->HasTerrain())
		{
			return true;
		}

		const terrain::Terrain* terrain = m_worldInstance->GetTerrain();

		int32 pageX = 0, pageZ = 0;
		if (!terrain->GetPageIndexByWorldPosition(position, pageX, pageZ))
		{
			return true;
		}

		const terrain::Page* page = terrain->GetPage(static_cast<uint32>(pageX), static_cast<uint32>(pageZ));
		return page != nullptr && page->IsLoaded();
	}

	void WorldState::UpdateCutscene(const float deltaSeconds)
	{
		if (!m_cutscenePlayer || !m_playerController)
		{
			return;
		}

		const bool worldReady = m_worldLoaded && m_timeSyncResponseSent && m_playerController->GetControlledUnit();

		if (m_cutscenePlayer->HasPending() && worldReady)
		{
			BeginPendingCutscene();
		}
		else if (m_cutscenePlayer->IsPlaying())
		{
			m_cutscenePlayer->Update(deltaSeconds);
			ApplyCutsceneView(deltaSeconds);
		}

		// The loading screen was kept up for a cutscene that never began (the server took it back)
		if (m_cutsceneHoldsLoadingScreen && !IsCutsceneActive())
		{
			m_cutsceneHoldsLoadingScreen = false;
			LoadingScreen::Hide();
		}
	}

	void WorldState::BeginPendingCutscene()
	{
		const proto_client::CutsceneEntry* cutscene = m_cutscenePlayer->GetPending();
		ASSERT(cutscene);

		// A cutscene that opens somewhere else is loaded behind the loading screen, so that its first
		// picture is the finished world and not terrain streaming in.
		CutscenePlayer::View start;
		const bool hasStart = CutscenePlayer::GetStartView(*cutscene, start) && start.weight >= 1.0f;
		const bool farAway = hasStart && !IsWorldLoadedAround(start.position);
		const bool loadFirst = EnterCutsceneShot(*cutscene, start.shot) || farAway;

		if (farAway)
		{
			LoadingScreen::Show();
		}

		if (hasStart && loadFirst)
		{
			m_playerController->SetCameraOverride(start.position, start.orientation, 1.0f, start.fov);
			LoadCutsceneShot(start.position);
		}

		m_cutsceneShot = start.shot;
		m_cutscenePlayer->Begin();

		// The server sends the units around the camera only from now on. A picture that fades in waits
		// for them.
		if (hasStart && start.fade >= 1.0f)
		{
			m_cutscenePlayer->HoldBlack();
			m_cutsceneHoldTime = 0.0f;
		}

		ApplyCutsceneView(0.0f);

		if (farAway || m_cutsceneHoldsLoadingScreen)
		{
			m_cutsceneHoldsLoadingScreen = false;
			LoadingScreen::Hide();
		}
	}

	void WorldState::ApplyCutsceneView(const float deltaSeconds)
	{
		CutscenePlayer::View view;
		if (!m_cutscenePlayer->GetView(view))
		{
			return;
		}

		const proto_client::CutsceneEntry& cutscene = *m_cutscenePlayer->GetCurrent();
		bool loadNow = false;
		bool farAway = false;

		if (view.shot != m_cutsceneShot)
		{
			// A cut. If the last shot faded to black, the next one is prepared behind that black picture,
			// starting with the next frame: this one may be the first that is entirely black.
			const bool black = cutscene.shots(m_cutsceneShot).fade_out() > 0;
			farAway = view.weight >= 1.0f && !IsWorldLoadedAround(view.position);

			m_cutsceneShot = view.shot;
			if (DeferredRenderer* renderer = GetWorldDeferredRenderer())
			{
				renderer->RefreshAllShadowCascades();
			}

			const bool needsLoad = EnterCutsceneShot(cutscene, view.shot) || farAway;

			if (black)
			{
				m_cutscenePlayer->HoldBlack();
				m_cutsceneHoldTime = 0.0f;
				m_cutsceneLoadPending = needsLoad;
			}
			else
			{
				loadNow = needsLoad;
			}
		}
		else if (m_cutsceneLoadPending)
		{
			m_cutsceneLoadPending = false;
			loadNow = true;
		}
		else if (m_cutsceneHoldTime >= 0.0f)
		{
			m_cutsceneHoldTime += deltaSeconds;
			if ((m_cutsceneHoldTime >= CutsceneMinHoldSeconds && !HasPendingUnitModels()) || m_cutsceneHoldTime >= CutsceneMaxHoldSeconds)
			{
				m_cutsceneHoldTime = -1.0f;
				m_cutscenePlayer->Reveal();
			}
		}

		m_playerController->SetCameraOverride(view.position, view.orientation, view.weight, view.fov);

		if (!loadNow)
		{
			return;
		}

		if (farAway)
		{
			LoadingScreen::Show();
		}

		const auto loadStart = std::chrono::steady_clock::now();
		LoadCutsceneShot(view.position);
		m_cutscenePlayer->SkipAhead(std::chrono::duration<float>(std::chrono::steady_clock::now() - loadStart).count());

		if (farAway)
		{
			LoadingScreen::Hide();
		}
	}

	bool WorldState::EnterCutsceneShot(const proto_client::CutsceneEntry& cutscene, const int32 shot)
	{
		// A cutscene that glides in from the player's own camera or back to it shares the picture with
		// normal play, where a change of streaming or detail would itself be the visible jump.
		if (cutscene.blend_in() > 0 || cutscene.blend_out() > 0 || !m_worldInstance)
		{
			return false;
		}

		const PagePosition previousPage = GetStreamingPage();
		const bool hadDetail = m_cutsceneDetail;

		GetCutsceneShotViewpoints(cutscene.shots(shot), m_cutsceneViewpoints);
		ASSERT(!m_cutsceneViewpoints.empty());

		// A path too long for one page streams along with the camera
		int32 pageX = static_cast<int32>(previousPage.x());
		int32 pageZ = static_cast<int32>(previousPage.y());
		PagePosition page(
			static_cast<uint32>(GetTerrainPageIndex(m_cutsceneViewpoints.front().x)),
			static_cast<uint32>(GetTerrainPageIndex(m_cutsceneViewpoints.front().z)));
		m_cutscenePage.reset();
		if (FindFixedStreamingPage(m_cutsceneViewpoints, pageX, pageZ))
		{
			page = PagePosition(static_cast<uint32>(pageX), static_cast<uint32>(pageZ));
			m_cutscenePage = page;
		}

		SetCutsceneDetail(true);

		if (!hadDetail || page.x() != previousPage.x() || page.y() != previousPage.y())
		{
			return true;
		}

		// The right page, but maybe not streamed in completely yet
		constexpr float pageSize = static_cast<float>(terrain::constants::PageSize);
		for (int32 z = -LoadedPageRadius; z <= LoadedPageRadius; ++z)
		{
			for (int32 x = -LoadedPageRadius; x <= LoadedPageRadius; ++x)
			{
				if (!IsTerrainLoadedAt(GetPageCenter(page) + Vector3(static_cast<float>(x) * pageSize, 0.0f, static_cast<float>(z) * pageSize)))
				{
					return true;
				}
			}
		}

		return false;
	}

	void WorldState::LoadCutsceneShot(const Vector3& position)
	{
		LoadWorldAround(m_cutscenePage ? GetPageCenter(*m_cutscenePage) : position);

		if (!m_farTerrain)
		{
			return;
		}

		// The distant terrain is selected for the whole shot at once and read in the background
		const auto waitStart = std::chrono::steady_clock::now();
		UpdateFarTerrain();
		while (m_farTerrain->GetLoadingPageCount() > 0)
		{
			if (std::chrono::steady_clock::now() - waitStart > std::chrono::seconds(3))
			{
				WLOG("Cutscene: gave up waiting for " << m_farTerrain->GetLoadingPageCount() << " distant terrain pages");
				break;
			}

			if (!m_dispatcher.poll_one() && !m_workQueue.poll_one())
			{
				std::this_thread::yield();
			}

			LoadingScreen::Present();
			UpdateFarTerrain();
		}
	}

	bool WorldState::HasPendingUnitModels()
	{
		bool pending = false;
		ObjectMgr::ForEachUnit([&pending](const GameUnitC& unit)
		{
			pending = pending || unit.IsDisplayPending();
		});

		return pending;
	}

	void WorldState::SetCutsceneDetail(const bool enabled)
	{
		if (m_cutsceneDetail == enabled)
		{
			return;
		}

		m_cutsceneDetail = enabled;

		if (m_playerController)
		{
			m_playerController->GetCamera().SetRenderingDistanceScale(enabled ? CutsceneRenderingDistanceScale : 1.0f);
		}

		if (m_foliage)
		{
			FoliageSettings settings = m_foliage->GetSettings();
			settings.loadRadius = enabled ? CutsceneFoliageRadius : FoliageLoadRadius;
			m_foliage->SetSettings(settings);
			m_foliage->InvalidateActiveChunks();
		}

		ApplyTerrainDetailSettings();
	}

	void WorldState::OnCutsceneStarted(const proto_client::CutsceneEntry& cutscene)
	{
		// The world streams in around the camera and out everywhere else, also under the player's
		// own character. It is not simulated until the ground is back, or it would fall through.
		if (const auto& unit = m_playerController->GetControlledUnit())
		{
			unit->SetMovementSuspended(true);
		}

		m_playerController->SetInputLocked(true);
		FrameManager::Get().SetUiHidden(true);

		if (cutscene.music() != 0)
		{
			m_cutsceneMusic = true;
			m_zoneMusic.SetSound(cutscene.music());
		}

		FrameManager::Get().TriggerLuaEvent("CUTSCENE_STARTED", cutscene.id());
	}

	void WorldState::OnCutsceneEnded(const proto_client::CutsceneEntry& cutscene, const cutscene_end_reason::Type reason)
	{
		// The camera returns to the character. If the cutscene left off far away, the world around
		// the character has been unloaded in the meantime. Measured before the camera moves back:
		// the loaded pages are the ones around the last picture of the cutscene.
		const auto unit = m_playerController->GetControlledUnit();
		const bool farAway = unit && m_worldLoaded && !IsWorldLoadedAround(unit->GetPosition());
		const PagePosition lastPage = GetStreamingPage();
		const bool cutBack = !m_cutsceneViewpoints.empty();

		RestoreAfterCutscene();

		if (unit)
		{
			if (farAway)
			{
				LoadingScreen::Show();
				LoadWorldAround(unit->GetPosition());
				LoadingScreen::Hide();
			}
			else if (m_worldLoaded && (!IsTerrainLoadedAt(unit->GetPosition()) ||
				(cutBack && (GetTerrainPageIndex(unit->GetPosition().x) != static_cast<int32>(lastPage.x()) ||
					GetTerrainPageIndex(unit->GetPosition().z) != static_cast<int32>(lastPage.y())))))
			{
				// The camera flew back to the character, but streaming has not caught up under its
				// feet yet, or it cut back from another page. A short hitch without the loading screen;
				// nothing is visibly missing afterwards.
				LoadWorldAround(unit->GetPosition());
			}

			// Only now is there ground to stand on again
			unit->SetMovementSuspended(false);
		}

		FrameManager::Get().TriggerLuaEvent("CUTSCENE_ENDED", cutscene.id(), static_cast<int32>(reason));
	}

	void WorldState::RestoreAfterCutscene()
	{
		if (m_playerController)
		{
			m_playerController->ClearCameraOverride();
			m_playerController->SetInputLocked(false);
		}

		m_cutsceneViewpoints.clear();
		m_cutscenePage.reset();
		m_cutsceneLoadPending = false;
		m_cutsceneHoldTime = -1.0f;
		SetCutsceneDetail(false);

		FrameManager::Get().SetUiHidden(false);

		if (m_cutsceneMusic)
		{
			m_cutsceneMusic = false;
			m_zoneMusic.SetSound(ResolveZoneSound(m_project.zones.getById(m_lastZoneId), true));
		}
	}

	void WorldState::AbortCutscene()
	{
		if (m_cutscenePlayer)
		{
			m_cutscenePlayer->Reset();
		}

		RestoreAfterCutscene();

		if (m_playerController)
		{
			if (const auto& unit = m_playerController->GetControlledUnit())
			{
				unit->SetMovementSuspended(false);
			}
		}

		m_cutsceneHoldsLoadingScreen = false;
	}

	PacketParseResult WorldState::OnCutsceneStart(game::IncomingPacket& packet)
	{
		uint32 cutsceneId = 0;
		if (!(packet >> io::read<uint32>(cutsceneId)))
		{
			ELOG("Failed to read CutsceneStart packet!");
			return PacketParseResult::Disconnect;
		}

		if (m_cutscenePlayer)
		{
			m_cutscenePlayer->Request(cutsceneId);
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult WorldState::OnCutsceneEnd(game::IncomingPacket& packet)
	{
		uint32 cutsceneId = 0;
		uint8 reason = 0;
		if (!(packet >> io::read<uint32>(cutsceneId) >> io::read<uint8>(reason)))
		{
			ELOG("Failed to read CutsceneEnd packet!");
			return PacketParseResult::Disconnect;
		}

		if (m_cutscenePlayer && reason < cutscene_end_reason::Count_)
		{
			m_cutscenePlayer->OnServerEnded(cutsceneId, static_cast<cutscene_end_reason::Type>(reason));
		}

		return PacketParseResult::Pass;
	}

	void WorldState::Command_Cutscene(const std::string& cmd, const std::string& args) const
	{
		const uint32 cutsceneId = static_cast<uint32>(std::strtoul(args.c_str(), nullptr, 10));
		if (cutsceneId == 0)
		{
			ELOG("Usage: cutscene <cutsceneId>");
			return;
		}

		m_realmConnector.PlayCutscene(cutsceneId);
	}
}
