// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// Page streaming of the world editor: files are read and parsed on background threads, and the main thread creates the
// objects in small steps with a time limit per frame.

#include "world_editor_instance.h"
#include "world_model_preloader.h"

#include "assets/asset_registry.h"
#include "binary_io/reader.h"
#include "binary_io/stream_source.h"
#include "editor_host.h"
#include "game_common/world_entity_loader.h"
#include "log/default_log_levels.h"
#include "material_graph/material_shader_refresher.h"
#include "terrain/page.h"
#include "world_editor.h"

#include <algorithm>
#include <chrono>
#include <deque>

namespace mmo
{
	namespace
	{
		/// Main-thread time per frame for loading while the user moves the camera or edits, in milliseconds.
		constexpr double BusyStreamingBudget = 6.0;

		/// The same while the user does nothing: loading is what they wait for then, and the editor still reacts.
		constexpr double IdleStreamingBudget = 40.0;

		/// Threads that read and parse page files.
		constexpr size_t ReaderThreadCount = 3;
	}

	/// The terrain of a page, or its entities and plants, on the way into the world.
	struct WorldEditorInstance::PendingPage
	{
		struct LoadedEntity
		{
			String file;
			WorldEntityLoader::MapEntity entity;
		};

		explicit PendingPage(const PagePosition& pagePosition)
			: position(pagePosition)
		{
		}

		const PagePosition position;
		/// The terrain page to parse, or null for entities and plants.
		terrain::Page* terrainPage = nullptr;
		/// Entity files to read.
		std::vector<String> files;
		/// Whether the plants are read.
		bool readFoliage = false;
		/// Set when the page left before it was complete. Main thread only.
		bool cancelled = false;

		/// Set by the reading thread when it is done with everything below.
		std::atomic<bool> ready{ false };
		bool terrainParsed = false;
		std::deque<LoadedEntity> entities;
		std::vector<InstancedFoliageInstance> foliage;
		/// Materials seen for the first time; their shaders are brought up to date before they are loaded.
		std::vector<std::string> materials;
		size_t nextMaterial = 0;

		/// Loads the world model at the front of the entities. Main thread only.
		std::unique_ptr<WorldModelPreloader> preloader;
	};

	void WorldEditorInstance::StartPageReaders()
	{
		m_readQueueWork = std::make_unique<asio::io_service::work>(m_readQueue);
		for (size_t i = 0; i < ReaderThreadCount; ++i)
		{
			m_readerThreads.emplace_back([this]() { m_readQueue.run(); });
		}
	}

	void WorldEditorInstance::StopPageReaders()
	{
		m_stopReading = true;
		m_readQueueWork.reset();
		m_readQueue.stop();
		for (std::thread& thread : m_readerThreads)
		{
			thread.join();
		}
		m_readerThreads.clear();

		for (const auto& pending : m_pendingPages)
		{
			if (pending->terrainPage)
			{
				pending->terrainPage->AbortPrepare();
			}
		}
		m_pendingPages.clear();
	}

	void WorldEditorInstance::ReadPendingPage(PendingPage& pending) const
	{
		std::vector<std::string> prefetched;
		if (pending.terrainPage)
		{
			pending.terrainParsed = pending.terrainPage->PrepareParse();
			if (pending.terrainParsed)
			{
				AssetRegistry::PrefetchReferences(m_terrain->GetPageFilename(pending.position.x(), pending.position.y()), &prefetched);
			}
		}

		for (const String& file : pending.files)
		{
			if (m_stopReading)
			{
				return;
			}

			const std::unique_ptr<std::istream> stream = AssetRegistry::OpenFile(file);
			if (!stream)
			{
				ELOG("Failed to open file " << file << "!");
				continue;
			}

			io::StreamSource source{ *stream };
			io::Reader reader{ source };
			WorldEntityLoader loader;
			if (!loader.Read(reader))
			{
				ELOG("Failed to read file " << file << "!");
				continue;
			}

			pending.entities.push_back({ file, loader.GetEntity() });
			AssetRegistry::PrefetchReferences(file, &prefetched);
		}

		if (pending.readFoliage)
		{
			const uint8 x = static_cast<uint8>(pending.position.x());
			const uint8 y = static_cast<uint8>(pending.position.y());
			pending.foliage = ReadPageFoliage(x, y);
			if (!pending.foliage.empty())
			{
				AssetRegistry::PrefetchReferences(GetPageFoliageFileName(x, y), &prefetched);
			}
		}

		for (std::string& file : prefetched)
		{
			if (file.ends_with(".hmat"))
			{
				pending.materials.push_back(std::move(file));
			}
		}
	}

	void WorldEditorInstance::QueuePendingPage(std::shared_ptr<PendingPage> pending)
	{
		m_pendingPages.push_back(pending);
		m_readQueue.post([this, pending = std::move(pending)]()
		{
			ReadPendingPage(*pending);
			pending->ready.store(true, std::memory_order_release);
		});
	}

	void WorldEditorInstance::RequestPageTerrain(const PagePosition& position, terrain::Page& page)
	{
		if (page.BeginPrepare())
		{
			auto pending = std::make_shared<PendingPage>(position);
			pending->terrainPage = &page;
			QueuePendingPage(std::move(pending));
			return;
		}

		if (!page.IsPreparing())
		{
			EnsurePageIsLoaded(position);
			return;
		}

		// It left and came back while it was still being read.
		for (const auto& pending : m_pendingPages)
		{
			if (pending->terrainPage == &page)
			{
				pending->cancelled = false;
			}
		}
	}

	void WorldEditorInstance::RequestPageContent(const PagePosition& position, std::vector<String> entityFiles, const bool foliage)
	{
		if (entityFiles.empty() && !foliage)
		{
			return;
		}

		auto pending = std::make_shared<PendingPage>(position);
		pending->files = std::move(entityFiles);
		pending->readFoliage = foliage;
		QueuePendingPage(std::move(pending));
	}

	void WorldEditorInstance::CancelPendingPage(const PagePosition& position)
	{
		// Entities are checked one by one when their turn comes: some of them stand on other pages too.
		for (const auto& pending : m_pendingPages)
		{
			if (pending->position == position)
			{
				pending->cancelled = true;
			}
		}
	}

	bool WorldEditorInstance::IsPlacementWanted(const PagePosition& position, const uint64 uniqueId) const
	{
		const uint16 pageIndex = BuildPageIndex(static_cast<uint8>(position.x()), static_cast<uint8>(position.y()));
		return m_reachingPlacements.IsReaching(uniqueId, pageIndex) ? m_reachingPlacements.IsWanted(uniqueId) : m_entityPages.contains(pageIndex);
	}

	bool WorldEditorInstance::StepPageContent(PendingPage& pending)
	{
		if (!pending.entities.empty())
		{
			const PendingPage::LoadedEntity& loaded = pending.entities.front();

			// One with unsaved changes stayed when its page went, and a page that came back is read twice.
			if (!IsPlacementWanted(pending.position, loaded.entity.uniqueId) || FindMapEntity(loaded.entity.uniqueId))
			{
				pending.preloader.reset();
				pending.entities.pop_front();
				return false;
			}

			if (loaded.entity.entityType == WorldEntityType::WorldModel)
			{
				if (!pending.preloader)
				{
					pending.preloader = std::make_unique<WorldModelPreloader>(loaded.entity.meshName, loaded.entity.kitPaths);
				}
				if (!pending.preloader->Step())
				{
					return false;
				}
			}

			CreateLoadedEntity(loaded.entity, loaded.file);
			pending.preloader.reset();
			pending.entities.pop_front();
			return false;
		}

		if (!pending.cancelled && m_foliage && !pending.foliage.empty())
		{
			for (const InstancedFoliageInstance& instance : pending.foliage)
			{
				m_foliage->AddInstance(instance);
			}
			m_foliage->RebuildDirtyCells();
		}
		return true;
	}

	bool WorldEditorInstance::StepPendingPages()
	{
		if (m_pendingPages.empty())
		{
			return false;
		}

		MaterialShaderRefresher* const refresher = m_editor.GetHost().GetShaderRefresher();
		if (refresher)
		{
			refresher->Update();
		}

		const PagePosition center = GetPagePositionFromCamera();
		size_t best = m_pendingPages.size();
		int64 bestRank = 0;
		for (size_t i = 0; i < m_pendingPages.size(); ++i)
		{
			PendingPage& pending = *m_pendingPages[i];
			if (!pending.ready.load(std::memory_order_acquire))
			{
				continue;
			}

			// All outdated shaders of all pages first, so that the background threads have something to do.
			if (refresher && pending.nextMaterial < pending.materials.size())
			{
				refresher->Warm(pending.materials[pending.nextMaterial++]);
				return true;
			}

			if (refresher && refresher->GetCompilingCount() > 0 && std::any_of(pending.materials.begin(), pending.materials.end(),
				[refresher](const std::string& material) { return refresher->IsCompiling(material); }))
			{
				continue;
			}

			// Terrain first, then what is nearest to the camera.
			const int64 dx = static_cast<int64>(pending.position.x()) - static_cast<int64>(center.x());
			const int64 dy = static_cast<int64>(pending.position.y()) - static_cast<int64>(center.y());
			const int64 rank = dx * dx + dy * dy + (pending.terrainPage ? 0 : 1000000);
			if (best == m_pendingPages.size() || rank < bestRank)
			{
				best = i;
				bestRank = rank;
			}
		}

		if (best == m_pendingPages.size())
		{
			return false;
		}

		const std::shared_ptr<PendingPage> pending = m_pendingPages[best];
		if (pending->terrainPage)
		{
			m_pendingPages.erase(m_pendingPages.begin() + static_cast<std::ptrdiff_t>(best));
			if (!pending->terrainParsed)
			{
				pending->terrainPage->AbortPrepare();
				return true;
			}

			pending->terrainPage->FinalizePrepare();
			if (!pending->cancelled)
			{
				EnsurePageIsLoaded(pending->position);
			}
			return true;
		}

		if (StepPageContent(*pending))
		{
			m_pendingPages.erase(m_pendingPages.begin() + static_cast<std::ptrdiff_t>(best));
		}
		return true;
	}

	void WorldEditorInstance::FinishPendingPages()
	{
		while (!m_pendingPages.empty())
		{
			if (!StepPendingPages())
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
		}
	}

	bool WorldEditorInstance::PumpStreaming()
	{
		return m_dispatcher.poll_one() > 0 || StepPendingPages();
	}

	void WorldEditorInstance::PumpStreamingForFrame(const bool userIsBusy)
	{
		const double budget = userIsBusy ? BusyStreamingBudget : IdleStreamingBudget;
		const auto start = std::chrono::steady_clock::now();
		while (PumpStreaming())
		{
			if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() >= budget)
			{
				break;
			}
		}
	}

	void WorldEditorInstance::DrawStreamingStatus(ImDrawList& drawList, const ImVec2& viewportMin, const ImVec2& viewportSize) const
	{
		if (m_pendingPages.empty())
		{
			return;
		}

		size_t objects = 0;
		bool reading = false;
		for (const auto& pending : m_pendingPages)
		{
			const bool ready = pending->ready.load(std::memory_order_acquire);
			reading = reading || !ready;
			objects += ready ? pending->entities.size() : pending->files.size();
		}

		const MaterialShaderRefresher* const refresher = m_editor.GetHost().GetShaderRefresher();
		const size_t compiling = refresher ? refresher->GetCompilingCount() : 0;
		String text = "Loading the surroundings: " + std::to_string(objects) + " object(s) left";
		if (compiling > 0)
		{
			text += ", compiling the shaders of " + std::to_string(compiling) + " material(s)";
		}
		else if (reading)
		{
			text += ", reading files";
		}

		const ImVec2 size = ImGui::CalcTextSize(text.c_str());
		const ImVec2 position(viewportMin.x + 12.0f, viewportMin.y + viewportSize.y - size.y - 40.0f);
		drawList.AddRectFilled(ImVec2(position.x - 6.0f, position.y - 4.0f), ImVec2(position.x + size.x + 6.0f, position.y + size.y + 4.0f), IM_COL32(0, 0, 0, 150), 4.0f);
		drawList.AddText(position, IM_COL32(255, 255, 255, 230), text.c_str());
	}
}
