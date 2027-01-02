// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "texture_mgr.h"
#include "graphics_device.h"

#include "assets/asset_registry.h"
#include "assets/shared_memory_stream.h"

#include <algorithm>
#include <exception>
#include <stdexcept>

#include "log/default_log_levels.h"
#include "base/profiler.h"


namespace mmo
{
	TextureManager & TextureManager::Get()
	{
		static TextureManager s_textureMgr;
		return s_textureMgr;
	}

	TexturePtr TextureManager::CreateOrRetrieve(const std::string & filename)
	{
		PROFILE_SCOPE("Load: Texture");
		// Try to find the texture by name and see if it is still loaded
		auto it = m_texturesByName.find(filename);
		if (it != m_texturesByName.end())
		{
			return it->second;
		}

		// If the texture was loaded, this could would be unreachable, so we will simply
		// load the texture from here on.

		TexturePtr texture = TakeAhead(filename);
		if (!texture)
		{
			// Try to load the requested file
			auto file = AssetRegistry::OpenFile(filename);
			if (!file)
			{
				ELOG("Failed to open file " << filename);
				return nullptr;
			}

			// Create a new texture object
			texture = GraphicsDevice::Get().CreateTexture();
			texture->SetDebugName(filename);
			texture->Load(file);
		}

		// Add it to the list of textures
		m_texturesByName[filename] = texture;

		// Increase the memory usage and ensure we are still within the memory budget. Since we still hold
		// a shared_ptr on the texture in this function, this should not remove the texture
		m_memoryUsage += texture->GetMemorySize();
		EnsureMemoryBudget();

		// Ensure that the new texture is still references more than once after memory budget adjustments
		ASSERT(texture.use_count() > 1);

		// Return the loaded texture
		return texture;
	}

	bool TextureManager::CreateAhead(const std::string& filename, const std::shared_ptr<const std::string>& content)
	{
		constexpr size_t aheadByteLimit = 256 * 1024 * 1024;

		if (!StringEndsWithCaseInsensitive(filename, ".htex"))
		{
			return false;
		}

		{
			std::scoped_lock lock{ m_aheadMutex };

			const auto now = std::chrono::steady_clock::now();
			for (auto it = m_ahead.begin(); it != m_ahead.end();)
			{
				if (now - it->second.time > AssetRegistry::PrefetchLifetime)
				{
					m_aheadBytes -= it->second.texture->GetMemorySize();
					it = m_ahead.erase(it);
				}
				else
				{
					++it;
				}
			}

			if (m_aheadBytes >= aheadByteLimit || m_ahead.contains(filename))
			{
				return false;
			}
		}

		PROFILE_SCOPE("Stream: create texture");

		auto texture = GraphicsDevice::Get().CreateTexture();
		texture->SetDebugName(filename);
		try
		{
			std::unique_ptr<std::istream> stream = std::make_unique<SharedMemoryStream>(content);
			texture->Load(stream);
		}
		catch (const std::exception&)
		{
			// Whoever asks for the texture finds out the same way as without reading ahead
			return false;
		}

		std::scoped_lock lock{ m_aheadMutex };
		if (!AssetRegistry::WasOpened(filename))
		{
			m_aheadBytes += texture->GetMemorySize();
			m_ahead.emplace(filename, AheadTexture{ std::move(texture), std::chrono::steady_clock::now() });
		}
		return true;
	}

	void TextureManager::ClearAhead()
	{
		std::scoped_lock lock{ m_aheadMutex };
		m_ahead.clear();
		m_aheadBytes = 0;
	}

	TexturePtr TextureManager::TakeAhead(const std::string& filename)
	{
		std::string name = filename;
		std::replace(name.begin(), name.end(), '\\', '/');

		TexturePtr texture;
		{
			std::scoped_lock lock{ m_aheadMutex };
			const auto it = m_ahead.find(name);
			if (it == m_ahead.end())
			{
				return nullptr;
			}

			texture = std::move(it->second.texture);
			m_aheadBytes -= texture->GetMemorySize();
			m_ahead.erase(it);
		}

		AssetRegistry::MarkOpened(name);
		return texture;
	}

	TexturePtr TextureManager::CreateManual(const std::string& name, uint16 width, uint16 height, PixelFormat format, BufferUsage usage)
	{
		// Try to find the texture by name and see if it is still loaded
		auto it = m_texturesByName.find(name);
		if (it != m_texturesByName.end())
		{
			return it->second;
		}

		auto texture = GraphicsDevice::Get().CreateTexture(width, height, usage);
		texture->SetDebugName(name);

		m_texturesByName[name] = texture;

		return texture;
	}

	void TextureManager::ReleaseIfUnreferenced(const std::string& name)
	{
		const auto it = m_texturesByName.find(name);
		if (it != m_texturesByName.end() && it->second.use_count() == 1)
		{
			m_texturesByName.erase(it);
		}
	}

	void TextureManager::RemoveAllUnreferenced()
	{
		size_t erasedCount = 0;

		auto it = m_texturesByName.begin();
		while (it != m_texturesByName.end() && m_memoryUsage > m_memoryBudget)
		{
			// Use count of 1 means the texture manager is the only one referencing this texture
			// right now, so we can safely erase it now.
			if (it->second.use_count() == 1)
			{
				// Reduce current memory usage
				auto usage = it->second->GetMemorySize();
				m_memoryUsage -= usage;
				erasedCount++;

				// Remove reference
				it = m_texturesByName.erase(it);
			}
			else
			{
				++it;
			}
		}

		DLOG("Removed " << erasedCount << " unreferenced textures");
	}

	void TextureManager::EnsureMemoryBudget()
	{
		if (m_memoryUsage < m_memoryBudget)
			return;

		// TODO: Implement a proper strategy

		auto it = m_texturesByName.begin();
		while (it != m_texturesByName.end() && m_memoryUsage > m_memoryBudget)
		{
			// Use count of 1 means the texture manager is the only one referencing this texture
			// right now, so we can safely erase it now.
			if (it->second.use_count() == 1)
			{
				// Reduce current memory usage
				auto usage = it->second->GetMemorySize();
				m_memoryUsage -= usage;

				// Remove reference
				it = m_texturesByName.erase(it);
			}
			else
			{
				++it;
			}
		}
	}

	void TextureManager::SetMemoryBudget(size_t newBudget)
	{
		m_memoryBudget = newBudget;

		EnsureMemoryBudget();
	}
}
