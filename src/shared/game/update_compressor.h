// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"

#include <zlib.h>

#include <vector>

namespace mmo
{
	namespace game
	{
		/// @brief Compresses the bodies of object updates, one after the other.
		/// @details zlib needs about 270 KB to compress anything. compress2 takes that memory and gives it back for
		///	         every single call, which costs more than compressing a small body does. This class keeps it.
		///	         The output is the same as that of compress2 with Z_BEST_SPEED.
		class UpdateCompressor final : public NonCopyable
		{
		public:
			UpdateCompressor() = default;

			~UpdateCompressor()
			{
				if (m_initialized)
				{
					deflateEnd(&m_stream);
				}
			}

		public:
			/// @brief Compresses a body into a complete zlib stream.
			/// @param body The bytes to compress.
			/// @param out_compressed Receives the stream, its previous content is lost.
			/// @return Z_OK, or the zlib error. After an error the next call starts over.
			int Compress(const std::vector<char>& body, std::vector<char>& out_compressed)
			{
				const int prepared = m_initialized ? deflateReset(&m_stream) : deflateInit(&m_stream, Z_BEST_SPEED);
				if (prepared != Z_OK)
				{
					return prepared;
				}

				m_initialized = true;
				out_compressed.resize(compressBound(static_cast<uLong>(body.size())));

				m_stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(body.data()));
				m_stream.avail_in = static_cast<uInt>(body.size());
				m_stream.next_out = reinterpret_cast<Bytef*>(out_compressed.data());
				m_stream.avail_out = static_cast<uInt>(out_compressed.size());

				const int result = deflate(&m_stream, Z_FINISH);
				if (result != Z_STREAM_END)
				{
					return result == Z_OK ? Z_BUF_ERROR : result;
				}

				out_compressed.resize(m_stream.total_out);
				return Z_OK;
			}

		private:
			z_stream m_stream{};
			bool m_initialized = false;
		};
	}
}
