#include "client_context.h"

#include "char_creation/char_create_info.h"
#include "char_creation/char_select.h"
#include "data/client_cache.h"
#include "discord.h"
#include "game_script.h"
#include "client_runtime.h"
#include "client_ui_runtime.h"
#include "systems/action_bar.h"
#include "systems/cooldown_manager.h"
#include "systems/channel_client.h"
#include "systems/friend_client.h"
#include "systems/guild_client.h"
#include "systems/bag_slot_client.h"
#include "systems/bank_client.h"
#include "systems/inventory_client.h"
#include "systems/mail_client.h"
#include "systems/loot_client.h"
#include "systems/party_info.h"
#include "systems/pet_info.h"
#include "systems/quest_client.h"
#include "systems/spell_cast.h"
#include "systems/talent_client.h"
#include "systems/trade_client.h"
#include "systems/trainer_client.h"
#include "systems/tutorial_client.h"
#include "systems/vendor_client.h"
#include "systems/world_merge_client.h"
#include "ui/minimap.h"
#include "ui/world_map.h"
#include "base/timer_queue.h"
#include "shared/audio/audio.h"
#include "audio_settings.h"
#include "game_client/sound_entry_player.h"
#include "client_data/project.h"
#include "game/game_time_component.h"

namespace mmo
{
	/// @copydoc ClientContext::~ClientContext
	ClientContext::~ClientContext() = default;

	/// @copydoc GetClientContext
	ClientContext& GetClientContext()
	{
		static ClientContext context;
		return context;
	}
}
