// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "macros.h"
#include "non_copyable.h"

#include <array>
#include <cstddef>
#include <memory>
#include <vector>

namespace mmo
{
	/// @brief A two-dimensional grid of which only a few places are used.
	/// @details Memory is taken in blocks of BlockLength x BlockLength places, when something is first
	/// put into one. Finding an element costs two array accesses. Elements never move and live as long
	/// as the grid. Not thread safe.
	/// @tparam T The type of the elements, default constructible.
	template <class T>
	class SparseGrid final : public NonCopyable
	{
	public:
		/// Number of places along each side of a block.
		static constexpr size_t BlockLength = 32;

		/// @brief Creates an empty grid.
		/// @param width Number of places along x.
		/// @param height Number of places along y.
		SparseGrid(const size_t width, const size_t height)
			: m_width(width)
			, m_height(height)
			, m_blocksPerRow((width + BlockLength - 1) / BlockLength)
			, m_blocks(m_blocksPerRow * ((height + BlockLength - 1) / BlockLength))
		{
		}

	public:
		/// @brief Number of places along x.
		[[nodiscard]] size_t GetWidth() const { return m_width; }

		/// @brief Number of places along y.
		[[nodiscard]] size_t GetHeight() const { return m_height; }

		/// @brief Number of elements that exist.
		[[nodiscard]] size_t GetCount() const { return m_count; }

		/// @brief Gets the element at a place.
		/// @return nullptr if there is none, or if the place lies outside the grid.
		[[nodiscard]] T* Find(const size_t x, const size_t y) const
		{
			if (x >= m_width || y >= m_height)
			{
				return nullptr;
			}

			const auto& block = m_blocks[GetBlockIndex(x, y)];
			return block ? (*block)[GetPlaceIndex(x, y)].get() : nullptr;
		}

		/// @brief Gets the element at a place and creates it if there is none.
		/// @param x Column, less than GetWidth().
		/// @param y Row, less than GetHeight().
		T& GetOrCreate(const size_t x, const size_t y)
		{
			ASSERT(x < m_width);
			ASSERT(y < m_height);

			auto& block = m_blocks[GetBlockIndex(x, y)];
			if (!block)
			{
				block = std::make_unique<Block>();
			}

			auto& element = (*block)[GetPlaceIndex(x, y)];
			if (!element)
			{
				element = std::make_unique<T>();
				++m_count;
			}

			return *element;
		}

		/// @brief Calls a handler for every element, block by block.
		/// @param handler Called with a T&. It may create elements; whether those are visited, too, is
		///        not defined.
		template <class Handler>
		void ForEach(Handler&& handler) const
		{
			for (const auto& block : m_blocks)
			{
				if (!block)
				{
					continue;
				}

				for (const auto& element : *block)
				{
					if (element)
					{
						handler(*element);
					}
				}
			}
		}

	private:
		using Block = std::array<std::unique_ptr<T>, BlockLength * BlockLength>;

		[[nodiscard]] size_t GetBlockIndex(const size_t x, const size_t y) const
		{
			return x / BlockLength + y / BlockLength * m_blocksPerRow;
		}

		[[nodiscard]] static size_t GetPlaceIndex(const size_t x, const size_t y)
		{
			return x % BlockLength + y % BlockLength * BlockLength;
		}

	private:
		const size_t m_width;
		const size_t m_height;
		const size_t m_blocksPerRow;

		/// Never resized, so that ForEach stays valid while its handler creates elements.
		std::vector<std::unique_ptr<Block>> m_blocks;
		size_t m_count = 0;
	};
}
