// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "operations_module.h"

#include "sessions/player_manager.h"
#include "services/operations/operations_messages.h"
#include "sessions/realm_state.h"
#include "sessions/world.h"

#include "base/clock.h"
#include "game/gm_level.h"
#include "game/shutdown_countdown.h"
#include "game/time_of_day.h"
#include "game_protocol/game_protocol.h"
#include "log/default_log_levels.h"

namespace mmo
{
	namespace
	{
		constexpr Endpoint Operations = Endpoint::Service(ServiceId::Operations);
	}

	OperationsModule::OperationsModule(MessageBus& bus, PlayerManager& playerManager, RealmState& state)
		: m_bus(bus)
		, m_playerManager(playerManager)
		, m_state(state)
	{
		bus.Subscribe<MotdChanged>(bus.GetWorker(), [this](const MotdChanged& event) { OnMotdChanged(event.text); });
		bus.Subscribe<TimeOfDayChanged>(bus.GetWorker(), [this](const TimeOfDayChanged& event) { m_state.SetTimeOfDay(event.timeOfDay); });
		bus.Subscribe<ShutdownAnnounced>(bus.GetWorker(), [this](const ShutdownAnnounced& event) { OnShutdownAnnounced(event.seconds); });
		bus.Subscribe<SubsystemSwitched>(bus.GetWorker(), [this](const SubsystemSwitched& event) { OnSubsystemSwitched(event.id, event.isEnabled != 0); });
		bus.Answer<StopSessions>(bus.GetWorker(), [this](Endpoint, const StopSessions&, const std::function<void(SessionsStopped)>& answer)
		{
			m_playerManager.DisconnectAll(auth::session_kick_reason::RealmShutdown);
			answer({});
		});

		// Events that overtake the answer are contained in it.
		bus.Request<AskRealmState>(bus.GetWorker(), Operations, {}, [this](const std::optional<RealmStateKnown>& state)
		{
			if (!state)
			{
				ELOG("The state of the realm is unknown, players see defaults until something changes");
				return;
			}
			m_state.Fill(*state);
		});
	}

	void OperationsModule::RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers)
	{
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::GmShutdown, [this, &player](game::IncomingPacket& packet) { return OnGmShutdown(player, packet); });
#if MMO_WITH_DEV_COMMANDS
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::CheatSetTimeOfDay, [this, &player](game::IncomingPacket& packet) { return OnCheatSetTimeOfDay(player, packet); });
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::CheatSetSubsystem, [this, &player](game::IncomingPacket& packet) { return OnCheatSetSubsystem(player, packet); });
#endif
	}

	void OperationsModule::OnMotdChanged(const String& text)
	{
		m_state.SetMotd(text);
		m_playerManager.ForEachPlayer([&text](Player& player)
		{
			if (player.HasCharacterGuid())
			{
				player.SendMessageOfTheDay(text);
			}
		});
	}

	void OperationsModule::OnShutdownAnnounced(const uint32 seconds)
	{
		m_state.SetShutdown(seconds);
		m_playerManager.ForEachPlayer([seconds](Player& player)
		{
			if (player.HasCharacterGuid())
			{
				player.SendShutdownCountdown(seconds);
			}
		});
	}

	void OperationsModule::OnSubsystemSwitched(const uint8 id, const bool isEnabled)
	{
		const auto subsystem = static_cast<game::Subsystem>(id);
		if (!m_state.SwitchSubsystem(subsystem, isEnabled))
		{
			return;
		}

		const SubsystemStatusList changed{ { subsystem, isEnabled ? game::subsystem_status::Available : game::subsystem_status::Unavailable } };
		m_playerManager.ForEachPlayer([&changed](Player& player)
		{
			if (player.GetWorld())
			{
				player.SendSubsystemStatus(changed);
			}
		});
	}

	PacketParseResult OperationsModule::OnGmShutdown(const Player& player, game::IncomingPacket& packet)
	{
		uint8 action = 0;
		uint32 delaySeconds = 0;
		if (!(packet >> io::read<uint8>(action) >> io::read<uint32>(delaySeconds)))
		{
			return PacketParseResult::Disconnect;
		}

		const String& account = player.GetAccountName();
		if (!player.HasGMLevel(gm_level::Operator))
		{
			WLOG("Account " << account << " attempted to schedule a realm shutdown without operator rights");
			return PacketParseResult::Pass;
		}

		if (action == game::gm_shutdown_action::Cancel)
		{
			m_bus.Request<CancelRealmShutdown>(m_bus.GetWorker(), Operations, {}, [account](const std::optional<ShutdownOrdered>& answer)
			{
				if (!answer)
				{
					ELOG("Account " << account << " tried to cancel the realm shutdown, but nobody answered");
				}
				else if (answer->isDone != 0)
				{
					ILOG("Account " << account << " cancelled the pending realm shutdown");
				}
				else if (answer->shutdown == ShutdownState::ShuttingDown)
				{
					WLOG("Account " << account << " tried to cancel the realm shutdown, but the realm is already shutting down");
				}
			});
			return PacketParseResult::Pass;
		}

		if (action != game::gm_shutdown_action::Start || delaySeconds > MaxShutdownDelaySeconds)
		{
			WLOG("Account " << account << " sent an invalid shutdown request (action " << static_cast<uint32>(action) << ", delay " << delaySeconds << ")");
			return PacketParseResult::Pass;
		}

		m_bus.Request<ScheduleShutdown>(m_bus.GetWorker(), Operations, { delaySeconds }, [account, delaySeconds](const std::optional<ShutdownOrdered>& answer)
		{
			if (!answer)
			{
				ELOG("Account " << account << " tried to schedule a realm shutdown, but nobody answered");
			}
			else if (answer->isDone == 0)
			{
				WLOG("Account " << account << " tried to schedule a realm shutdown, but the realm is already shutting down");
			}
			else
			{
				ILOG("Account " << account << " scheduled a realm shutdown in " << delaySeconds << " seconds");
			}
		});
		return PacketParseResult::Pass;
	}

#if MMO_WITH_DEV_COMMANDS
	PacketParseResult OperationsModule::OnCheatSetTimeOfDay(const Player& player, game::IncomingPacket& packet)
	{
		uint8 reset = 0;
		uint32 timeOfDay = 0;
		uint32 transitionMs = 0;
		if (!(packet >> io::read<uint8>(reset) >> io::read<uint32>(timeOfDay) >> io::read<uint32>(transitionMs)))
		{
			return PacketParseResult::Disconnect;
		}

		const String& name = player.GetCharacterName();
		if (!player.HasGMLevel(gm_level::Gm))
		{
			WLOG("Player " << name << " attempted to set the time of day without sufficient privileges");
			return PacketParseResult::Pass;
		}

		if (reset == 0 && timeOfDay >= constants::OneDay)
		{
			WLOG("Player " << name << " sent an invalid time of day " << timeOfDay);
			return PacketParseResult::Pass;
		}

		if (reset != 0)
		{
			ILOG("Player " << name << " reset the time of day to the system time");
		}
		else
		{
			ILOG("Player " << name << " set the time of day to " << FormatTimeOfDay(timeOfDay));
		}
		m_bus.Request<ChangeTimeOfDay>(m_bus.GetWorker(), Operations, { reset, timeOfDay, transitionMs }, [](const std::optional<RealmStateKnown>& answer)
		{
			if (!answer)
			{
				ELOG("The time of day was not changed, nobody answered");
			}
		});
		return PacketParseResult::Pass;
	}

	PacketParseResult OperationsModule::OnCheatSetSubsystem(const Player& player, game::IncomingPacket& packet)
	{
		uint8 subsystem = 0;
		uint8 enabled = 0;
		if (!(packet >> io::read<uint8>(subsystem) >> io::read<uint8>(enabled)))
		{
			return PacketParseResult::Disconnect;
		}

		const String& name = player.GetCharacterName();
		if (!player.HasGMLevel(gm_level::Gm))
		{
			WLOG("Player " << name << " attempted to toggle a subsystem without sufficient privileges");
			return PacketParseResult::Pass;
		}

		m_bus.Request<SwitchSubsystem>(m_bus.GetWorker(), Operations, { subsystem, enabled }, [name, subsystem](const std::optional<SubsystemSwitchedDone>& answer)
		{
			if (!answer)
			{
				ELOG("Subsystem " << static_cast<uint32>(subsystem) << " was not switched, nobody answered");
			}
			else if (answer->isKnown == 0)
			{
				WLOG("Player " << name << " tried to toggle unknown subsystem " << static_cast<uint32>(subsystem));
			}
		});
		return PacketParseResult::Pass;
	}
#endif
}
