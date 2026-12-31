#pragma once

#include "base/signal.h"
#include "systems/bug_report_client.h"
#include "systems/subsystem_client.h"

#include <fstream>
#include <memory>

#include <asio/io_service.hpp>

namespace mmo
{
	namespace proto_client
	{
		class Project;
	}

	class GameScript;
	class Minimap;
	class WorldMap;
	class TimerQueue;
	class IAudio;
	class AudioSettings;
	class SoundEntryPlayer;
	class LootClient;
	class VendorClient;
	class BagSlotClient;
	class BankClient;
	class MailClient;
	class TrainerClient;
	class InventoryClient;
	class ClientCache;
	class ActionBar;
	class SpellCast;
	class CooldownManager;
	class QuestClient;
	class PartyInfo;
	class GuildClient;
	class FriendClient;
	class TutorialClient;
	class WorldMergeClient;
	class ChannelClient;
	class CharCreateInfo;
	class CharSelect;
	class TalentClient;
	class TradeClient;
	class PetInfo;
	class Discord;
	class GameTimeComponent;
	class ClientRuntime;
	class ClientUiRuntime;

	/// @brief Shared application context for client-owned runtime services.
	///
	/// The context acts as a composition root storage for long-lived systems used
	/// by the client bootstrap and shutdown flow.
	struct ClientContext
	{
		ClientContext() = default;
		/// @brief Releases owned client systems and runtime services.
		~ClientContext();

		ClientContext(const ClientContext&) = delete;
		ClientContext& operator=(const ClientContext&) = delete;

		/// @brief Aggregated network runtime (io service + connectors).
		std::unique_ptr<ClientRuntime> runtime;
		/// @brief Main-thread task service used for dispatching game-thread work.
		asio::io_service timerService;

		/// @brief Frame-ui runtime (localization, UI binding, frame factories).
		std::unique_ptr<ClientUiRuntime> uiRuntime;

		/// @brief File stream for `Logs/Client.log`.
		std::ofstream logFile;
		/// @brief Subscription for forwarding log entries to the log file.
		scoped_connection logConnection;
		/// @brief Subscription for idle-tick runtime processing.
		scoped_connection timerConnection;

		/// @brief Scripting entry point used by frame-ui and client scripts.
		std::unique_ptr<GameScript> gameScript;
		/// @brief Shared minimap subsystem used by world UI and script bindings.
		std::unique_ptr<Minimap> minimap;

		/// @brief Shared world map subsystem used by world UI and script bindings.
		std::unique_ptr<WorldMap> worldMap;

		/// @brief Timer queue tied to the client main loop.
		std::unique_ptr<TimerQueue> timerQueue;
		std::unique_ptr<IAudio> audio;
		/// @brief Sound cvar owner which applies volume/mute settings to the audio system.
		/// Must be destroyed before audio.
		std::unique_ptr<AudioSettings> audioSettings;
		std::unique_ptr<LootClient> lootClient;
		std::unique_ptr<VendorClient> vendorClient;
		std::unique_ptr<BankClient> bankClient;
		/// @brief Purchase of additional bag slots and realm bag slots.
		std::unique_ptr<BagSlotClient> bagSlotClient;
		std::unique_ptr<MailClient> mailClient;
		std::unique_ptr<TrainerClient> trainerClient;
		std::unique_ptr<InventoryClient> inventoryClient;
		std::unique_ptr<ClientCache> clientCache;
		std::unique_ptr<ActionBar> actionBar;
		std::unique_ptr<SpellCast> spellCast;
		std::unique_ptr<CooldownManager> cooldownManager;
		std::unique_ptr<QuestClient> questClient;
		std::unique_ptr<PartyInfo> partyInfo;
		std::unique_ptr<GuildClient> guildClient;
		std::unique_ptr<FriendClient> friendClient;
		std::unique_ptr<ChannelClient> channelClient;
		std::unique_ptr<CharCreateInfo> charCreateInfo;
		std::unique_ptr<CharSelect> charSelect;
		std::unique_ptr<TalentClient> talentClient;
		std::unique_ptr<TradeClient> tradeClient;
		/// @brief The active player's pets (pet bar, pet frame, "pet" unit token).
		std::unique_ptr<PetInfo> petInfo;
		/// @brief Availability of server subsystems announced by the realm.
		std::unique_ptr<SubsystemClient> subsystemClient;
		/// @brief The account's tutorial progress. Depends on questClient.
		std::unique_ptr<TutorialClient> tutorialClient;
		std::unique_ptr<WorldMergeClient> worldMergeClient;
		/// @brief Files in-game bug reports. Depends on subsystemClient.
		std::unique_ptr<BugReportClient> bugReportClient;
		std::unique_ptr<Discord> discord;
		/// @brief Loaded client project data (DB/content metadata).
		std::unique_ptr<proto_client::Project> project;
		/// @brief Plays SoundEntry data records by id. Created after the project data was loaded.
		std::unique_ptr<SoundEntryPlayer> soundEntryPlayer;
		/// @brief Shared game-time state for scripts and world systems.
		std::unique_ptr<GameTimeComponent> gameTime;
	};

	/// @brief Returns the singleton client context.
	/// @return Process-global client context instance.
	ClientContext& GetClientContext();
}
