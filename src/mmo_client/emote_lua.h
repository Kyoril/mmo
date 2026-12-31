// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "client_locale.h"

#include "luabind/luabind.hpp"
#include "shared/client_data/proto_client/emotes.pb.h"

namespace mmo
{
	/// Returns the name of an emote in the language of the client.
	inline const String& GetEmoteName(const proto_client::EmoteEntry& emote)
	{
		return GetLocalizedString(emote.name(), emote.name_loc(), GetClientLocale());
	}

	/// Builds the table UI scripts get for an emote, or nil for nullptr:
	/// { id, name, command, commands, icon, type, keywords }. "command" is the first chat command without
	/// slash, "commands" are all of them separated by spaces, "type" is an emote_type.
	inline luabind::object MakeEmoteObject(lua_State* luaState, const proto_client::EmoteEntry* emote)
	{
		if (!emote)
		{
			return luabind::object();
		}

		String commands;
		for (const auto& alias : emote->aliases())
		{
			commands += (commands.empty() ? "" : " ") + alias;
		}

		luabind::object result = luabind::newtable(luaState);
		result["id"] = emote->id();
		result["name"] = GetEmoteName(*emote);
		result["command"] = emote->aliases_size() > 0 ? emote->aliases(0) : "";
		result["commands"] = commands;
		result["icon"] = emote->icon();
		result["type"] = emote->emotetype();
		result["keywords"] = GetLocalizedString(emote->keywords(), emote->keywords_loc(), GetClientLocale());
		return result;
	}
}
