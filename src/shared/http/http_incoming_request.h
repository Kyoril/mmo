// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "network/receive_state.h"
#include "binary_io/reader.h"
#include "binary_io/memory_source.h"

#include <map>
#include <functional>

namespace mmo
{
	namespace net
	{
		namespace http
		{
			struct IncomingRequest : io::Reader
			{
				enum Type
				{
					Head,
					Get,
					Post,
					Options,

					Unknown_
				};

				/// Most bytes the request line and the headers may have together.
				static constexpr size_t MaxHeaderSize = 16 * 1024;

				/// Most bytes the body may have. The largest real requests are a few kilobytes.
				static constexpr size_t MaxBodySize = 1024 * 1024;

				typedef std::map<String, String> Headers;
				typedef std::map<String, String> Arguments;
					
				[[nodiscard]] uint8 GetId() const { return 0; }
				[[nodiscard]] uint32 GetSize() const { return 0; }

				IncomingRequest();
				Type getType() const;
				const String &getPath() const;
				const String &getHost() const;
				const String &getPostData() const;
				const Headers &getHeaders() const;
				const Arguments &getPathArguments() const { return m_pathArguments; }
				const Arguments& getPostFormArguments() const { return m_postFormArguments; }

				/// Reads a request once it has arrived completely. Cheap to call for every received chunk:
				/// nothing is parsed before the end of the headers is there.
				/// @returns Malformed also for a request that is larger than the limits above.
				static ReceiveState Start(IncomingRequest &packet, io::MemorySource &source);

			private:

				Type m_type;
				String m_path;
				String m_host;
				String m_postData;
				Headers m_headers;
				Arguments m_pathArguments;
				Arguments m_postFormArguments;
			};


			bool authorize(
			    const IncomingRequest &request,
			    const std::function<bool (const std::string &, const std::string &)> &checkCredentials);
		}
	}
}
