// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "texture.h"

#include "base/non_copyable.h"
#include "base/utilities.h"

#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <string>

#include "buffer_base.h"


namespace mmo
{
	/// The texture manager class can be used to avoid loading a single texture multiple
	/// times when referencing it by a filename. It also makes loading texture a lot
	/// easier.
	class TextureManager final : public NonCopyable
	{
	private:
		TextureManager()
			: m_memoryBudget(1024 * 1024 * 512)	// 512 MB budget for now
			, m_memoryUsage(0)
		{}

	public:
		/// Singleton getter method.
		static TextureManager& Get();

	public:
		/// Creates a new texture from a file or returns a shared pointer to it if it has
		/// already been loaded before. The assets library is used for loading, so the file
		/// name should be relative to the asset repository.
		/// @param filename The filename of the texture.
		TexturePtr CreateOrRetrieve(const std::string& filename);

		/// @brief Creates the texture of a file that was read ahead, so that CreateOrRetrieve only has to take it.
		///        Works on any thread if the graphics device can do that (CanCreateTexturesOnAnyThread).
		/// @details One look of a figure has dozens of textures. Creating them all in the frame in which a group of figures
		///          comes into view takes a tenth of a second.
		/// @return False if it is no texture or there is no room for it, so the content is still needed.
		bool CreateAhead(const std::string& filename, const std::shared_ptr<const std::string>& content);

		/// @brief Drops all textures created ahead that nobody asked for yet.
		void ClearAhead();

		TexturePtr CreateManual(const std::string& name, uint16 width, uint16 height, PixelFormat format, BufferUsage usage);

		void RemoveAllUnreferenced();

		/// @brief Drops the manager's reference to a named texture if nobody else holds it any more.
		/// @remark Manual textures (CreateManual) never count towards the memory budget, so the budget
		///         never evicts them: their owners must release them when they are done, or the manager
		///         keeps every one ever created.
		void ReleaseIfUnreferenced(const std::string& name);

	private:
		/// Takes a texture that was created ahead, if there is one.
		TexturePtr TakeAhead(const std::string& filename);

		/// Checks if the memory budget is exceeded and if so, tries to free some memory
		/// by removing textures that are not referenced anymore.
		void EnsureMemoryBudget();

	public:
		/// Gets the current memory budget.
		inline size_t GetMemoryBudget() const { return m_memoryBudget; }
		/// Gets the memory usage in bytes.
		inline size_t GetMemoryUsage() const { return m_memoryUsage; }
		/// Sets the new memory budget in bytes.
		void SetMemoryBudget(size_t newBudget);

	private:
		/// A list of textures associated to their case-insensitive filenames. Note that we only
		/// keep weak_ptr references since we don't want to own the loaded textures ourself here
		/// to make unloading texture less complicated.
		std::map<std::string, TexturePtr, StrCaseIComp> m_texturesByName;
		/// The memory budget in bytes.
		size_t m_memoryBudget;
		/// The current memory usage in bytes.
		size_t m_memoryUsage;

		struct AheadTexture
		{
			TexturePtr texture;
			std::chrono::steady_clock::time_point time;
		};

		/// Guards the textures created ahead, which come from other threads.
		std::mutex m_aheadMutex;
		std::map<std::string, AheadTexture, StrCaseIComp> m_ahead;
		size_t m_aheadBytes { 0 };
	};
}
