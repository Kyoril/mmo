// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/macros.h"

#include "deps/lua/lua.hpp"

#include <memory>

#include "data/cache_provider.h"

#include "base/typedefs.h"
#include "game/attribute.h"

#include <array>


namespace mmo
{
	class GuildClient;
	class FriendClient;
	class ChannelClient;
	class CharSelect;
	class CharCreateInfo;
	class TalentClient;
	class TradeClient;
	class UnitHandle;
	class PartyInfo;
	class QuestClient;
	class TrainerClient;
	class SpellCast;
	class CooldownManager;
	class ActionBar;
	struct ItemInfo;
	class VendorClient;
	class LootClient;
	class IAudio;
	class GameTimeComponent;

	namespace proto_client
	{
		class SpellEntry;
		class Project;
	}

	class LoginState;

	/// Helper class for deleting a lua_State in a smart pointer.
	struct LuaStateDeleter final
	{
		void operator()(lua_State* state) const
		{
			// Call lua_close on the state to delete it
			lua_close(state);
		}
	};

	class LoginConnector;
	class RealmConnector;

	/// This class manages everything related to lua scripts for the game client.
	class GameScript final
		: public NonCopyable
	{
	public:
		GameScript(
			LoginConnector& loginConnector,
			RealmConnector& realmConnector,
			LootClient& lootClient,
			VendorClient& vendorClient,
			std::shared_ptr<LoginState> loginState,
			const proto_client::Project& project,
			ActionBar& actionBar,
			SpellCast& spellCast,
			CooldownManager& cooldownManager,
			TrainerClient& trainerClient,
			QuestClient& questClient,
			IAudio& audio,
			PartyInfo& partyInfo,
		CharCreateInfo& charCreateInfo,
		CharSelect& charSelect,
		GuildClient& guildClient,
		FriendClient& friendClient,
		GameTimeComponent& gameTime,
		TalentClient& talentClient,
		ICacheProvider& cacheProvider,
		TradeClient& tradeClient,
		ChannelClient& channelClient);	public:
		/// Gets the current lua state
		inline lua_State& GetLuaState() { ASSERT(m_luaState);  return *m_luaState; }

		void GetVendorItemInfo(int32 slot, const ItemInfo*& outItem, String& outIcon, int32& outPrice, int32& outQuantity, int32& outNumAvailable, bool& outUsable) const;

		/// Provides the lua ui with one entry of the vendor's buyback list.
		///	@param slot Zero based index into the buyback list.
		void GetVendorBuybackItemInfo(int32 slot, const ItemInfo*& outItem, String& outIcon, int32& outPrice, int32& outQuantity) const;

		void GetTrainerSpellInfo(int32 slot, int32& outSpellId, String& outName, String& outIcon, int32& outPrice, bool& outKnown) const;

		/// Checks a spell's weapon requirement against the active player's equipped weapons. A broken
		///	weapon counts as not equipped, like on the server (MeetsWeaponRequirement).
		/// @param spellId The spell to check.
		/// @param outTextKey Receives the localization key of the requirement line, or nullptr if the
		///	spell has no weapon requirement.
		/// @return True if the requirement is met (or there is none, or no active player).
		bool GetSpellWeaponRequirement(uint32 spellId, const char*& outTextKey) const;

		/// Remembers the attribute gains of the most recent level up for GetLevelUpAttributeGain().
		/// @param gains Gain per attribute id.
		static void SetLevelUpAttributeGains(const std::array<int32, MaxAttributes>& gains);

	private:
		/// Registers global functions to the internal lua state.
		void RegisterGlobalFunctions();

		void PickupContainerItem(::uint32 slot) const;

		/// Moves part of a stack into an empty slot. Requests that cannot work are dropped.
		void SplitContainerItem(::uint32 slot, ::uint32 count, ::uint32 destSlot) const;

		void UseContainerItem(::uint32 slot) const;

		void TargetUnit(const char* name) const;

		void LootSlot(int32 slot, bool force) const;

		int32 GetNumLootItems() const;

		// Helper function to map from UI slot (compact, 1-based) to server item slot (0-based with gaps)
		int32 MapUISlotToServerSlot(int32 uiSlot) const;

		bool LootSlotIsItem(uint32 slot) const;

		bool LootSlotIsCoin(uint32 slot) const;

		int32 GetLootSlotType(uint32 slot) const;

		void GetLootSlotInfo(uint32 slot, String& out_icon, String& out_text, int32& out_count) const;

		const ItemInfo* GetLootSlotItem(uint32 slot) const;

		void CloseLoot() const;

		int32 GetContainerNumSlots(int32 container) const;

		int32 GetBankBagNumSlots(int32 container) const;

		void BuyVendorItem(uint32 slot, uint8 count) const;

		void AddAttributePoint(uint32 attribute) const;


		const char* GetItemSpellTriggerType(const ItemInfo* item, int32 index);

		const proto_client::SpellEntry* GetItemSpell(const ItemInfo* item, int32 index);

		void PlaySound(const char* sound) const;

		void SendChatMessage(const char* message, const char* type, const char* target = nullptr) const;

		/// Performs an animated emote, using the current selection as emote target.
		void DoEmote(uint32 emoteId) const;

		/// Resolves a slash command (with or without leading '/') to an emote id via the emote
		/// catalog's alias lists. Returns 0 when no emote matches.
		uint32 GetEmoteFromCommand(const char* command) const;

		void TargetNearestEnemy();

		void OnLogout();

	private:
		typedef std::unique_ptr<lua_State, LuaStateDeleter> LuaStatePtr;

	private:
		LoginConnector& m_loginConnector;

		RealmConnector& m_realmConnector;

		LootClient& m_lootClient;

		VendorClient& m_vendorClient;

		/// The current lua state.
		LuaStatePtr m_luaState;

		/// Whether the global functions have been registered.
		bool m_globalFunctionsRegistered = false;

		std::shared_ptr<LoginState> m_loginState;

		const proto_client::Project& m_project;

		ActionBar& m_actionBar;

		SpellCast& m_spellCast;

		CooldownManager& m_cooldownManager;

		TrainerClient& m_trainerClient;

		QuestClient& m_questClient;

		IAudio& m_audio;

		PartyInfo& m_partyInfo;

		CharCreateInfo& m_charCreateInfo;

	CharSelect& m_charSelect;

	GuildClient& m_guildClient;

	FriendClient& m_friendClient;

	ChannelClient& m_channelClient;

	GameTimeComponent& m_gameTime;

	TalentClient& m_talentClient;

	ICacheProvider& m_cacheProvider;

	TradeClient& m_tradeClient;	private:
		void Script_ReviveMe() const;
	};

}
