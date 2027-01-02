// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "scenario_engine.h"
#include "scenario_transcript.h"
#include "bot_core/io_poll.h"
#include "bot_core/secondary_login_session.h"

#include "base/clock.h"
#include "game/group.h"
#include "game/spell.h"
#include "game/spell_target_map.h"
#include "game/time_of_day.h"
#include "game/shutdown_countdown.h"
#include "game/bug_report_compression.h"
#include "game/pet_defines.h"
#include "log/default_log_levels.h"
#include "mmo_client/luabind_lambda.h"

#include "deps/lua/lua.hpp"
#include "luabind/luabind.hpp"

#include <chrono>
#include <cmath>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <algorithm>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>

namespace mmo
{
	namespace
	{
		/// Shared state of the currently running scenario. The engine is strictly
		/// single-threaded and runs one scenario per process, so a single global is fine.
		struct ScenarioRuntime final
		{
			BotSession* session { nullptr };
			ScenarioTranscript* transcript { nullptr };
			std::chrono::steady_clock::time_point deadline;
			bot_exit_code::Type abortCode { bot_exit_code::ScenarioFailed };
			bool aborted { false };
			uint64 selectedTarget { 0 };
			bool hasTradeInvite { false };
			bool isTrading { false };

			/// Resolved auto-attack swings by our character, keyed by victim guid. A swing counts
			/// whether or not it dealt damage: the server resolves a dodge or a miss into the same
			/// AttackerStateUpdate as a hit, and swing cadence is what scenarios need to measure.
			/// Health is not a substitute -- a creature can heal between swings.
			std::map<uint64, uint32> meleeSwings;

			/// The subset of meleeSwings that the off hand made (hit_info::LeftSwing), keyed by victim.
			std::map<uint64, uint32> offhandSwings;

			/// The last auto-attack swing error the server reported, and how many times it has
			/// told us swings started landing again. The server reports swing outcomes as
			/// transitions, so a scenario that provokes an error and then removes its cause reads
			/// the recovery count to tell "the error was cleared" from "the error is simply still
			/// being repeated by the client".
			AttackSwingEvent lastSwingError { attack_swing_event::Unknown };
			uint32 swingErrors { 0 };
			uint32 swingRecoveries { 0 };

			/// Channels the server announced (ChannelStart) per caster, and the casters whose last
			/// channel has not been ended by a ChannelUpdate(0) yet. Mirrors what the real client
			/// believes, which only ever learns that a channel is over from that packet.
			std::map<uint64, uint32> channelStarts;
			std::set<uint64> channeling;

			/// What to do when the character is between two shards, see OnNextSwitch.
			std::string nextSwitchAction;

			/// The answer to RequestMails.
			std::vector<MailInfo> mails;

			/// Whispers received, oldest first.
			std::vector<std::string> whispers;
			std::vector<std::string> systemMessages;
			std::vector<std::string> partyChats;

			/// See game::world_notice.
			std::vector<uint8> worldNotices;

			/// Guild chat lines received, oldest first.
			std::vector<std::string> guildChats;

			/// Lines creatures said (ChatType::UnitSay) per speaker, oldest first.
			std::map<uint64, std::vector<std::string>> unitSays;

			/// Casts that went off (SpellGo) per caster and spell.
			std::map<std::pair<uint64, uint32>, uint32> spellGos;

			/// Casts with a cast time other units started (SpellStart) per caster, and the cast time
			/// in milliseconds the server announced for the latest of them.
			std::map<uint64, uint32> castStarts;
			std::map<uint64, GameTime> lastCastTimes;

			/// Periodic aura ticks (PeriodicAuraLog) per victim and spell: how many arrived, and the
			/// amount the latest one dealt, healed or energized.
			std::map<std::pair<uint64, uint32>, std::pair<uint32, uint32>> periodicTicks;

			/// How many of those ticks were critical, per victim and spell.
			std::map<std::pair<uint64, uint32>, uint32> periodicCrits;

			/// A second session on the same account, created by LoginElsewhere. Kept alive until the
			/// scenario ends or the first session has logged in again (which displaces this one), so
			/// its connection is not torn down while the first session is still being observed.
			std::unique_ptr<SecondaryLoginSession> secondSession;
		};

		ScenarioRuntime* g_runtime = nullptr;

		/// Aborts the running scenario: records the exit code, then throws so luabind
		/// converts this into a Lua error that unwinds to the engine's pcall.
		[[noreturn]] void abortScenario(const bot_exit_code::Type code, const std::string& message)
		{
			g_runtime->abortCode = code;
			g_runtime->aborted = true;
			if (g_runtime->transcript)
			{
				g_runtime->transcript->AssertFailed(message);
			}
			throw std::runtime_error(message);
		}

		/// Ends the scenario if the connection is lost or its time is over.
		void checkSession()
		{
			if (g_runtime->session->IsStopRequested())
			{
				abortScenario(bot_exit_code::Disconnected, "connection to the server was lost");
			}
			if (std::chrono::steady_clock::now() >= g_runtime->deadline)
			{
				abortScenario(bot_exit_code::Timeout, "scenario watchdog timeout exceeded");
			}
		}

		/// One pump step that also enforces the global watchdog and connection health.
		void pumpChecked()
		{
			BotSession& session = *g_runtime->session;
			session.Pump();

			// Keep the second session's io service moving too, so its connection stays healthy for
			// as long as the scenario runs rather than going silent the moment it authenticated.
			if (g_runtime->secondSession)
			{
				g_runtime->secondSession->Pump();
			}

			checkSession();
		}

		std::string guidToString(const uint64 guid)
		{
			char buffer[24];
			std::snprintf(buffer, sizeof(buffer), "0x%" PRIx64, guid);
			return buffer;
		}

		uint64 guidFromString(const std::string& guid)
		{
			if (guid.empty())
			{
				return 0;
			}
			return std::strtoull(guid.c_str(), nullptr, 0);
		}

		/// Names an attack swing event for the transcript. The server volunteers the reason a
		/// swing did not connect, but a scenario only ever sees the consequence -- health that
		/// stops dropping -- so an unrecorded swing error reads as a broken swing timer.
		const char* attackSwingEventName(const AttackSwingEvent event)
		{
			switch (event)
			{
			case attack_swing_event::NotStanding: return "not_standing";
			case attack_swing_event::OutOfRange: return "out_of_range";
			case attack_swing_event::CantAttack: return "cant_attack";
			case attack_swing_event::WrongFacing: return "wrong_facing";
			case attack_swing_event::TargetDead: return "target_dead";
			case attack_swing_event::NotInLineOfSight: return "line_of_sight";
			case attack_swing_event::Success: return "success";
			default: return "unknown";
			}
		}

		const BotUnit* findUnit(const std::string& guidStr)
		{
			return g_runtime->session->GetContext().GetUnit(guidFromString(guidStr));
		}

		const BotUnit* self()
		{
			return g_runtime->session->GetContext().GetSelf();
		}

		bool isSelfGuid(const uint64 guid)
		{
			const BotUnit* selfUnit = self();
			return selfUnit && selfUnit->GetGuid() == guid;
		}

		/// Resolves a unit's position. The server never echoes our own movement back to
		/// us (the client is authoritative for its own position), so the self unit's
		/// object-manager position goes stale as soon as we move - use the context's
		/// simulated movement state for self instead.
		bool resolvePosition(const std::string& guidStr, Vector3& outPosition)
		{
			const uint64 guid = guidFromString(guidStr);
			if (isSelfGuid(guid))
			{
				outPosition = g_runtime->session->GetContext().GetPosition();
				return true;
			}

			const BotUnit* unit = g_runtime->session->GetContext().GetUnit(guid);
			if (!unit)
			{
				return false;
			}

			outPosition = unit->GetPosition();
			return true;
		}

		bool isObjectTruthy(const luabind::object& value)
		{
			const int type = luabind::type(value);
			if (type == LUA_TNIL || type == LUA_TNONE)
			{
				return false;
			}
			if (type == LUA_TBOOLEAN)
			{
				return luabind::object_cast<bool>(value);
			}
			return true;
		}

		// ============================================================
		// Lua API implementation
		// ============================================================

		void luaLog(const std::string& message)
		{
			ILOG("[Scenario] " << message);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Log(message);
			}
		}

		void luaSleep(const uint32 milliseconds)
		{
			const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
			while (std::chrono::steady_clock::now() < until)
			{
				pumpChecked();
			}
		}

		/// Milliseconds of real time. A double: Lua's numbers hold it exactly.
		double luaGetTimeMs()
		{
			return static_cast<double>(GetAsyncTimeMs());
		}

		bool luaIsDirect()
		{
			return g_runtime->session->GetRealm().IsDirect();
		}

		bool luaIsNodeConnected()
		{
			return g_runtime->session->GetRealm().IsNodeConnected();
		}

		int32 luaGetNodePort()
		{
			return g_runtime->session->GetRealm().GetNodePort();
		}

		int32 luaGetRealmPort()
		{
			return g_runtime->session->GetRealm().GetRealmPort();
		}

		void luaSetRealmPort(const uint32 port)
		{
			g_runtime->session->GetRealm().SetRealmPortOverride(static_cast<uint16>(port));
		}

		void luaSetMeasuring(const bool enabled)
		{
			g_runtime->session->GetRealm().SetMeasuring(enabled);
		}

		double luaGetRealmLatency()
		{
			return g_runtime->session->GetRealm().GetRealmLatency().value_or(-1.0f);
		}

		double luaGetNodeLatency()
		{
			return g_runtime->session->GetRealm().GetNodeLatency().value_or(-1.0f);
		}

		void luaCutNodeConnection()
		{
			g_runtime->session->GetRealm().CutNodeConnection();
		}

		bool luaIsWaitingNodeConnected()
		{
			return g_runtime->session->GetRealm().IsWaitingNodeConnected();
		}

		void luaCutWaitingNode()
		{
			g_runtime->session->GetRealm().CutWaitingNodeConnection();
		}

		void luaSetWaitingNodeUnreachable(const bool isUnreachable)
		{
			constexpr uint16 closedPort = 1;
			g_runtime->session->GetRealm().SetWaitingNodePortOverride(isUnreachable ? closedPort : 0);
		}

		void luaSetConnectionDelay(const uint32 realmMs, const uint32 nodeMs)
		{
			g_runtime->session->GetRealm().SetArtificialDelay(std::chrono::milliseconds(realmMs), std::chrono::milliseconds(nodeMs));
		}

		uint32 luaGetShardChanges()
		{
			return g_runtime->session->GetRealm().GetShardChangeCount();
		}

		uint32 luaGetLoadingScreens()
		{
			return g_runtime->session->GetRealm().GetLoadingScreenCount();
		}

		uint32 luaLastShardChangeMs()
		{
			return static_cast<uint32>(g_runtime->session->GetRealm().GetLastShardChangeMs());
		}

		float luaArrivalMaxVigor()
		{
			return g_runtime->session->GetRealm().GetArrivalMaxVigor();
		}

		uint32 luaArrivalHealth()
		{
			return g_runtime->session->GetRealm().GetArrivalHealth();
		}

		uint32 luaArrivalMaxHealth()
		{
			return g_runtime->session->GetRealm().GetArrivalMaxHealth();
		}

		/// Chooses what the character does the next time it is between two shards.
		void luaOnNextSwitch(const std::string& action)
		{
			if (action != "logout" && action != "disconnect" && action != "leave_group" && action != "fall")
			{
				abortScenario(bot_exit_code::ScenarioFailed, "OnNextSwitch: unknown action " + action);
			}
			g_runtime->nextSwitchAction = action;
		}

		void runSwitchAction(ScenarioRuntime& runtime)
		{
			const std::string action = std::exchange(runtime.nextSwitchAction, {});
			BotSession& session = *runtime.session;
			runtime.transcript->Event("node_switched", { { "action", action } });
			if (action == "logout")
			{
				session.GetRealm().Logout();
			}
			else if (action == "disconnect")
			{
				session.GetRealm().close();
			}
			else if (action == "leave_group")
			{
				session.GetRealm().LeaveParty();
			}
			else if (action == "fall")
			{
				const float height = session.GetContext().GetMovementInfo().position.y;
				session.GetContext().Jump(height - 1.0f);
			}
		}

		void luaSendMail(const std::string& recipient, const uint32 money)
		{
			g_runtime->session->GetRealm().SendMail(recipient, "Test", "", money);
		}

		void luaRequestMails()
		{
			g_runtime->mails.clear();
			g_runtime->session->GetRealm().RequestMailList();
		}

		uint32 luaGetMailCount()
		{
			return static_cast<uint32>(g_runtime->mails.size());
		}

		void luaTakeMailMoney(const uint32 index)
		{
			if (index >= g_runtime->mails.size())
			{
				abortScenario(bot_exit_code::ScenarioFailed, "TakeMailMoney: there is no such mail");
			}
			g_runtime->session->GetRealm().MailTakeMoney(g_runtime->mails[index].mailId);
		}

		void luaCutNodeOnTransfer()
		{
			g_runtime->session->GetRealm().CutNodeOnTransfer();
		}

		void luaAcceptPartyOnTransfer()
		{
			g_runtime->session->GetRealm().AcceptPartyOnTransfer();
		}

		void luaSetNodePort(const uint32 port)
		{
			g_runtime->session->GetRealm().SetNodePortOverride(static_cast<uint16>(port));
		}

		int32 luaLastEnterWorldFailure()
		{
			return g_runtime->session->GetEnterWorldFailure();
		}

		/// Logs in again and returns whether the character got into the world. A refusal does not end
		/// the scenario, and the session can reconnect afterwards.
		bool luaTryReconnect(const uint32 timeoutMs)
		{
			BotSession& session = *g_runtime->session;
			const bool isInWorld = session.Reconnect((timeoutMs + 999) / 1000) == bot_exit_code::Success;
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Event("reconnect", { { "result", isInWorld ? "in_world" : "refused" } });
			}

			if (!isInWorld)
			{
				session.ExpectDisconnect();
				session.GetRealm().close();
				const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
				while (!session.IsDisconnected() && std::chrono::steady_clock::now() < until)
				{
					session.Pump();
				}
			}
			return isInWorld;
		}

		/// Logs out to the character list, from where the session enters the world again by itself.
		/// @param whileEntering Logs out a second time while the character is on its way in.
		bool luaRelogin(const bool whileEntering, const uint32 timeoutMs)
		{
			BotSession& session = *g_runtime->session;
			uint32 entries = 0;
			const scoped_connection entered { session.GetRealm().VerifyNewWorld.connect([&entries](uint32, Vector3, float) { ++entries; }) };
			if (whileEntering)
			{
				session.GetRealm().LogoutWhileEntering();
			}
			session.BeginLogoutCycle();

			const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
			while (entries == 0 && std::chrono::steady_clock::now() < until)
			{
				pumpChecked();
			}
			return entries > 0;
		}

		/// Logs out and enters the world with another character of the account, which is created if it does not exist. Like a
		/// player it tries again while the realm answers that a character is still being saved.
		bool luaPlayCharacter(const std::string& name, const uint32 timeoutMs)
		{
			BotSession& session = *g_runtime->session;
			const auto start = std::chrono::steady_clock::now();
			const auto until = start + std::chrono::milliseconds(timeoutMs);
			bool isInWorld = false;
			uint32 refusals = 0;
			const scoped_connection entered { session.GetRealm().VerifyNewWorld.connect([&isInWorld](uint32, Vector3, float) { isInWorld = true; }) };

			session.SwitchCharacter(name);
			while (!isInWorld && std::chrono::steady_clock::now() < until)
			{
				// Without the sleep of a pump, so that the next character enters while the realm is busy with the last one.
				PollRestarting(session.GetIoService());
				session.Update();
				std::this_thread::yield();
				if (session.IsStopRequested() && session.GetFailureStage() == bot_failure_stage::EnterWorld &&
					session.GetEnterWorldFailure() != game::player_login_response::CharacterBeingSaved)
				{
					abortScenario(bot_exit_code::ScenarioFailed, "PlayCharacter: the realm does not let " + name +
						" into the world, player_login_response " + std::to_string(session.GetEnterWorldFailure()));
				}
				if (session.IsStopRequested() && session.GetFailureStage() == bot_failure_stage::EnterWorld)
				{
					++refusals;
					session.SwitchCharacter(name);
				}
				checkSession();
			}

			if (g_runtime->transcript)
			{
				const auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
				g_runtime->transcript->Event("play_character", { { "name", name }, { "result", isInWorld ? "in_world" : "timeout" },
					{ "refusals", refusals }, { "ms", duration.count() } });
			}
			return isInWorld;
		}

		void luaExpectDisconnect()
		{
			g_runtime->session->ExpectDisconnect();
		}

		bool luaIsDisconnected()
		{
			return g_runtime->session->IsDisconnected();
		}

		std::string luaLastKickReason()
		{
			const auto reason = g_runtime->session->GetKickReason();
			if (!reason)
			{
				return "none";
			}

			switch (*reason)
			{
			case auth::session_kick_reason::LoggedInElsewhere:
				return "logged_in_elsewhere";
			case auth::session_kick_reason::AccountBanned:
				return "banned";
			case auth::session_kick_reason::AccountDeleted:
				return "account_deleted";
			case auth::session_kick_reason::CharacterChanged:
				return "character_changed";
			default:
				break;
			}

			return "unknown";
		}

		/// A spell visual has no gameplay side effect, so scenarios assert on the packet: this
		/// returns the visualization id of the last PlaySpellVisual the server sent, or 0.
		uint32 luaLastSpellVisualId()
		{
			return g_runtime->session->GetLastSpellVisualId();
		}

		/// Guid the last observed spell visual played on, formatted like every other guid query.
		std::string luaLastSpellVisualTarget()
		{
			return guidToString(g_runtime->session->GetLastSpellVisualTarget());
		}

		/// Which visualization event the last observed spell visual fired (4 = IMPACT), or 255.
		uint32 luaLastSpellVisualEvent()
		{
			return g_runtime->session->GetLastSpellVisualEvent();
		}

		void luaClearLastSpellVisual()
		{
			g_runtime->session->ClearLastSpellVisual();
		}

		/// How the unit last appeared at this client: "spawned" (just added to the world, creation block
		/// flagged object_update_flags::Spawned), "came_into_sight" or "none".
		std::string luaSpawnReason(const std::string& guid)
		{
			switch (g_runtime->session->GetLastSpawnReason(guidFromString(guid)))
			{
			case game::spawn_reason::Spawned:
				return "spawned";
			case game::spawn_reason::CameIntoSight:
				return "came_into_sight";
			default:
				return "none";
			}
		}

		/// Why the server last removed the object from this client: "destroyed" (removed from the
		/// world, despawn_reason::Destroyed), "out_of_sight" (left our view) or "none".
		std::string luaDespawnReason(const std::string& guid)
		{
			switch (g_runtime->session->GetLastDespawnReason(guidFromString(guid)))
			{
			case game::despawn_reason::Destroyed:
				return "destroyed";
			case game::despawn_reason::OutOfSight:
				return "out_of_sight";
			default:
				return "none";
			}
		}

		/// A voice line has no gameplay side effect either: returns the guid of the unit a
		/// PlaySoundById came from since the last clear, "0x0" for a sound without a unit, or "" if the
		/// sound was not heard at all.
		std::string luaSoundSource(const uint32 soundId)
		{
			if (!g_runtime->session->HasHeardSound(soundId))
			{
				return "";
			}

			return guidToString(g_runtime->session->GetHeardSoundSource(soundId));
		}

		/// How many times a PlaySoundById for the sound arrived since the last clear, so a scenario
		/// can count repetitions such as the strikes of an hourly bell.
		uint32 luaSoundCount(const uint32 soundId)
		{
			return g_runtime->session->GetHeardSoundCount(soundId);
		}

		void luaClearHeardSounds()
		{
			g_runtime->session->ClearHeardSounds();
		}

		bool luaIsSubsystemAvailable(const std::string& name)
		{
			game::Subsystem subsystem;
			return game::FindSubsystemByName(name.c_str(), subsystem) && g_runtime->session->GetRealm().IsSubsystemAvailable(subsystem);
		}

		uint32 luaSubsystemStatusCount()
		{
			return g_runtime->session->GetRealm().GetSubsystemStatusPacketCount();
		}

		int32 luaLastFriendCommandResult()
		{
			return g_runtime->session->GetRealm().GetLastFriendCommandResult();
		}

		void luaClearLastFriendCommandResult()
		{
			g_runtime->session->GetRealm().ClearLastFriendCommandResult();
		}

		uint32 luaFriendListUpdateCount()
		{
			return g_runtime->session->GetRealm().GetFriendListUpdateCount();
		}

		uint32 luaTutorialStateCount()
		{
			return g_runtime->session->GetRealm().GetTutorialStateCount();
		}

		bool luaIsTutorialStateKnown()
		{
			return luaTutorialStateCount() > 0;
		}

		bool luaIsTutorialEnabled()
		{
			return luaIsTutorialStateKnown() && g_runtime->session->GetRealm().GetTutorialState().enabled;
		}

		bool luaIsTutorialIntroQuestRewarded()
		{
			return g_runtime->session->GetRealm().GetTutorialState().introQuestRewarded;
		}

		bool luaIsTutorialLessonDone(const uint32 lessonId)
		{
			const auto& lessons = g_runtime->session->GetRealm().GetTutorialState().completedLessons;
			return std::find(lessons.begin(), lessons.end(), lessonId) != lessons.end();
		}

		void luaCompleteTutorialLesson(const uint32 lessonId)
		{
			g_runtime->session->GetRealm().CompleteTutorialLesson(static_cast<uint16>(lessonId));
		}

		void luaSetTutorialEnabled(const bool enabled)
		{
			g_runtime->session->GetRealm().SetTutorialEnabled(enabled);
		}

		void luaResetTutorial()
		{
			g_runtime->session->GetRealm().ResetTutorial();
		}

		void luaFriendInvite(const std::string& name)
		{
			g_runtime->session->GetRealm().FriendInvite(name);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("FriendInvite", { { "name", name } });
			}
		}

		void luaRequestFriendList()
		{
			g_runtime->session->GetRealm().RequestFriendList();
		}

		int32 luaLastGuildCommandResult()
		{
			return g_runtime->session->GetRealm().GetLastGuildCommandResult();
		}

		void luaClearLastGuildCommandResult()
		{
			g_runtime->session->GetRealm().ClearLastGuildCommandResult();
		}

		void luaGuildLeave()
		{
			g_runtime->session->GetRealm().GuildLeave();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GuildLeave", {});
			}
		}

		bool luaHasGuildInvitation()
		{
			return g_runtime->session->GetRealm().HasGuildInvitation();
		}

		void luaGuildAccept()
		{
			g_runtime->session->GetRealm().GuildAccept();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GuildAccept", {});
			}
		}

		void luaGuildInvite(const std::string& name)
		{
			g_runtime->session->GetRealm().GuildInvite(name);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GuildInvite", { { "name", name } });
			}
		}

		std::string luaMyCharacterName()
		{
			return g_runtime->session->GetConfig().characterName;
		}

		void luaCheckCharacterName(const std::string& name)
		{
			g_runtime->session->GetRealm().CheckCharacterName(name);
		}

		std::string luaCheckedCharacterName()
		{
			return g_runtime->session->GetRealm().GetCheckedCharacterName();
		}

		int32 luaCharacterNameResult()
		{
			return g_runtime->session->GetRealm().GetCharacterNameResult();
		}

		std::string luaLastBugReportResult()
		{
			return g_runtime->session->GetRealm().GetLastBugReportResult();
		}

		void luaClearLastBugReportResult()
		{
			g_runtime->session->GetRealm().ClearLastBugReportResult();
		}

		/// Files a bug report. clientJson is sent as the client diagnostics (compressed like the
		/// real client does); subjectGuid is a decimal string because Lua numbers are doubles.
		void luaSubmitBugReport(const std::string& kind, const std::string& subjectType, const uint32 subjectId, const std::string& subjectGuid, const std::string& subjectName, const std::string& comment, const std::string& clientJson)
		{
			game::BugReportPayload payload;
			if (!game::ParseBugReportKind(kind, payload.kind))
			{
				// Sent as it is, so that a scenario can see the server refuse it.
				payload.kind = game::bug_report_kind::Count_;
			}
			payload.subjectType = game::bug_report_subject::Generic;
			for (uint8 i = 0; i < game::bug_report_subject::Count_; ++i)
			{
				if (subjectType == game::GetBugReportSubjectName(i))
				{
					payload.subjectType = i;
				}
			}
			payload.subjectId = subjectId;
			payload.subjectGuid = std::strtoull(subjectGuid.c_str(), nullptr, 10);
			payload.subjectName = subjectName;
			payload.comment = comment;
			payload.clientData = game::CompressBugReportData(clientJson);
			payload.uncompressedSize = static_cast<uint32>(clientJson.size());

			g_runtime->session->GetRealm().SubmitBugReport(payload);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("SubmitBugReport", { { "kind", kind }, { "subject_type", subjectType }, { "subject_id", subjectId } });
			}
		}

		/// Content of the newest file in the directory named by MMO_E2E_BUG_DIR (where the test
		/// world node writes uploaded bug reports), or an empty string if there is none.
		std::string luaNewestBugReportFile()
		{
			const char* directory = std::getenv("MMO_E2E_BUG_DIR");
			if (!directory || !std::filesystem::is_directory(directory))
			{
				return {};
			}

			std::filesystem::path newest;
			std::filesystem::file_time_type newestTime{};
			for (const auto& entry : std::filesystem::directory_iterator(directory))
			{
				if (entry.is_regular_file() && (newest.empty() || entry.last_write_time() > newestTime))
				{
					newest = entry.path();
					newestTime = entry.last_write_time();
				}
			}

			if (newest.empty())
			{
				return {};
			}

			FILE* file = std::fopen(newest.string().c_str(), "rb");
			if (!file)
			{
				return {};
			}

			std::string content;
			char buffer[4096];
			size_t read = 0;
			while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
			{
				content.append(buffer, read);
			}
			std::fclose(file);
			return content;
		}

		void luaGmCreateGuild(const std::string& name)
		{
			g_runtime->session->GetRealm().CheatCreateGuild(name);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.CreateGuild", { { "name", name } });
			}
		}

		void luaGmSetSubsystem(const std::string& name, const bool enabled)
		{
			game::Subsystem subsystem;
			if (!game::FindSubsystemByName(name.c_str(), subsystem))
			{
				abortScenario(bot_exit_code::ScenarioFailed, "GM.SetSubsystem: unknown subsystem '" + name + "'");
			}

			g_runtime->session->GetRealm().CheatSetSubsystem(subsystem, enabled);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.SetSubsystem", { { "name", name }, { "enabled", enabled } });
			}
		}

		/// Logs the session back in and returns to the world, over the same connector objects the
		/// previous session used. That reuse is the point: it is what the game client does, and it
		/// is where session state that was not cleared shows up.
		bool luaReconnect(const uint32 timeoutMs)
		{
			const uint32 timeoutSeconds = (timeoutMs + 999) / 1000;
			const bot_exit_code::Type result = g_runtime->session->Reconnect(timeoutSeconds);

			if (g_runtime->transcript)
			{
				g_runtime->transcript->Event("reconnect", { { "result",
					result == bot_exit_code::Success ? "in_world" : "failed" } });
			}

			// The account can only be signed in once, so this login ended the second session. Letting go
			// of it allows a scenario to relog more than once.
			if (result == bot_exit_code::Success)
			{
				g_runtime->secondSession.reset();
			}

			// Reconnecting resets the session's stop flag expectations but a genuine setup failure
			// still has to end the run rather than leave the scenario querying a dead session.
			if (g_runtime->session->IsStopRequested())
			{
				abortScenario(bot_exit_code::Disconnected, "connection was lost while reconnecting");
			}

			return result == bot_exit_code::Success;
		}

		/// Opens a second login-server session on the same account and waits for it to authenticate.
		/// That is the point at which the server displaces older sessions, so nothing further (realm
		/// selection, character entry) is needed to provoke the kick.
		bool luaLoginElsewhere(const uint32 timeoutMs)
		{
			if (g_runtime->secondSession)
			{
				abortScenario(bot_exit_code::ScenarioFailed, "LoginElsewhere: a second session is already open");
			}

			const BotConfig& config = g_runtime->session->GetConfig();
			g_runtime->secondSession = std::make_unique<SecondaryLoginSession>(
				config.loginHost, config.loginPort, config.username, config.password);
			g_runtime->secondSession->Start();

			const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
			while (std::chrono::steady_clock::now() < until)
			{
				if (g_runtime->secondSession->IsAuthenticated())
				{
					if (g_runtime->transcript)
					{
						g_runtime->transcript->Event("login_elsewhere", { { "result", "authenticated" } });
					}
					return true;
				}

				if (g_runtime->secondSession->HasFailed())
				{
					if (g_runtime->transcript)
					{
						g_runtime->transcript->Event("login_elsewhere", { { "result", "rejected" } });
					}
					return false;
				}

				pumpChecked();
			}

			if (g_runtime->transcript)
			{
				g_runtime->transcript->Event("login_elsewhere", { { "result", "timeout" } });
			}
			return false;
		}

		void luaAssert(const bool condition, const std::string& message)
		{
			if (!condition)
			{
				abortScenario(bot_exit_code::ScenarioFailed, "Assert failed: " + message);
			}

			if (g_runtime->transcript)
			{
				g_runtime->transcript->AssertPassed(message);
			}
		}

		void luaFail(const std::string& message)
		{
			abortScenario(bot_exit_code::ScenarioFailed, "Fail: " + message);
		}

		bool luaWaitUntil(luabind::object predicate, const uint32 timeoutMs, const std::string& description)
		{
			if (luabind::type(predicate) != LUA_TFUNCTION)
			{
				abortScenario(bot_exit_code::ScenarioFailed, "WaitUntil: first argument must be a function");
			}

			const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
			while (std::chrono::steady_clock::now() < until)
			{
				const luabind::object result = luabind::object(predicate());
				if (isObjectTruthy(result))
				{
					if (g_runtime->transcript)
					{
						g_runtime->transcript->Event("wait_until", { { "description", description }, { "result", "fulfilled" } });
					}
					return true;
				}

				pumpChecked();
			}

			if (g_runtime->transcript)
			{
				g_runtime->transcript->Event("wait_until", { { "description", description }, { "result", "timeout" } });
			}
			return false;
		}

		std::string luaMe()
		{
			const BotUnit* selfUnit = self();
			return selfUnit ? guidToString(selfUnit->GetGuid()) : std::string();
		}

		bool luaUnitExists(const std::string& guid)
		{
			return findUnit(guid) != nullptr;
		}

		int32 luaGetHealth(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? static_cast<int32>(unit->GetHealth()) : -1;
		}

		int32 luaGetMaxHealth(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? static_cast<int32>(unit->GetMaxHealth()) : -1;
		}

		int32 luaGetAttribute(const std::string& guid, const uint32 attributeId)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? unit->GetAttribute(attributeId) : -1;
		}

		float luaGetAttackPower(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? unit->GetAttackPower() : -1.0f;
		}

		int32 luaGetAvailableAttributePoints()
		{
			const BotUnit* selfUnit = self();
			return selfUnit ? static_cast<int32>(selfUnit->GetAvailableAttributePoints()) : -1;
		}

		int32 luaGetAssignedAttributePoints(const uint32 attributeId)
		{
			const BotUnit* selfUnit = self();
			return selfUnit ? static_cast<int32>(selfUnit->GetAssignedAttributePoints(attributeId)) : -1;
		}

		void luaAddAttributePoint(const uint32 attributeId)
		{
			g_runtime->session->GetRealm().AddAttributePoint(attributeId);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("AddAttributePoint", { { "attribute", attributeId } });
			}
		}

		int32 luaGetLevel(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? static_cast<int32>(unit->GetLevel()) : -1;
		}

		int32 luaGetPower(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? static_cast<int32>(unit->GetPower()) : -1;
		}

		int32 luaGetMaxPower(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? static_cast<int32>(unit->GetMaxPower()) : -1;
		}

		/// Run speed of a unit in yards per second, as the server last set it (creation or a forced
		/// speed change: Dash, slows, GM.SetSpeed). -1 for an unknown unit.
		float luaGetRunSpeed(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? unit->GetSpeed(movement_type::Run) : -1.0f;
		}

		/// Vigor of our own character as the server last replicated it. The server writes it only on
		/// transitions (an ability starting or ending, empty, full), never per tick.
		float luaGetVigor()
		{
			const BotUnit* selfUnit = self();
			return selfUnit ? selfUnit->GetVigor() : -1.0f;
		}

		/// Maximum Vigor of our own character (0 while it knows no traversal ability).
		float luaGetMaxVigor()
		{
			const BotUnit* selfUnit = self();
			return selfUnit ? selfUnit->GetMaxVigor() : -1.0f;
		}

		bool luaIsAlive(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit && !unit->IsDead();
		}

		/// Counts auto-attack swings our character has resolved against `guid`, damaging or not.
		/// Cadence is the only honest measure of the swing timer: health can be dodged away, and a
		/// creature that goes untouched for long enough resets its encounter and heals back up.
		int32 luaMeleeSwingCount(const std::string& guid)
		{
			const auto it = g_runtime->meleeSwings.find(guidFromString(guid));
			return it == g_runtime->meleeSwings.end() ? 0 : static_cast<int32>(it->second);
		}

		/// Number of lines the creature with this guid said within earshot since the connection.
		int32 luaGetSayCount(const std::string& guid)
		{
			const auto it = g_runtime->unitSays.find(guidFromString(guid));
			return it == g_runtime->unitSays.end() ? 0 : static_cast<int32>(it->second.size());
		}

		/// The last line the creature with this guid said, or an empty string.
		std::string luaGetLastSay(const std::string& guid)
		{
			const auto it = g_runtime->unitSays.find(guidFromString(guid));
			return (it == g_runtime->unitSays.end() || it->second.empty()) ? std::string() : it->second.back();
		}

		/// Counts the off-hand swings among MeleeSwingCount(guid): only a character that may dual wield
		/// and has a usable off-hand weapon swings it.
		int32 luaOffhandSwingCount(const std::string& guid)
		{
			const auto it = g_runtime->offhandSwings.find(guidFromString(guid));
			return it == g_runtime->offhandSwings.end() ? 0 : static_cast<int32>(it->second);
		}

		/// Whether the server has told us guid is channeling and not yet that the channel ended.
		bool luaIsChanneling(const std::string& guid)
		{
			return g_runtime->channeling.count(guidFromString(guid)) != 0;
		}

		/// Whether our own client shows a cooldown on the spell, as the server's SpellStart, SpellGo
		/// and SpellCooldown packets left it.
		bool luaIsSpellOnCooldown(const uint32 spellId)
		{
			return g_runtime->session->GetContext().IsSpellOnCooldown(spellId);
		}

		/// Milliseconds left on our own spell's cooldown, as the server's cooldown packets left it
		/// (0 when the spell is not on cooldown).
		int32 luaGetSpellCooldownRemaining(const uint32 spellId)
		{
			return static_cast<int32>(g_runtime->session->GetContext().GetSpellCooldownRemaining(spellId));
		}

		/// How many casts with a cast time another unit guid has started (SpellStart packets).
		int32 luaCastStartCount(const std::string& guid)
		{
			const auto it = g_runtime->castStarts.find(guidFromString(guid));
			return it == g_runtime->castStarts.end() ? 0 : static_cast<int32>(it->second);
		}

		/// Cast time in milliseconds of the latest cast another unit guid started, -1 if none.
		int32 luaLastCastTime(const std::string& guid)
		{
			const auto it = g_runtime->lastCastTimes.find(guidFromString(guid));
			return it == g_runtime->lastCastTimes.end() ? -1 : static_cast<int32>(it->second);
		}

		/// How many ticks of spellId's periodic aura on guid the server reported (PeriodicAuraLog).
		int32 luaPeriodicTickCount(const std::string& guid, const uint32 spellId)
		{
			const auto it = g_runtime->periodicTicks.find({ guidFromString(guid), spellId });
			return it == g_runtime->periodicTicks.end() ? 0 : static_cast<int32>(it->second.first);
		}

		/// Amount the latest tick of spellId's periodic aura on guid dealt or healed, -1 if none.
		int32 luaLastPeriodicAmount(const std::string& guid, const uint32 spellId)
		{
			const auto it = g_runtime->periodicTicks.find({ guidFromString(guid), spellId });
			return it == g_runtime->periodicTicks.end() ? -1 : static_cast<int32>(it->second.second);
		}

		/// How many ticks of spellId's periodic aura on guid the server reported as critical.
		int32 luaGetPeriodicCrits(const std::string& guid, const uint32 spellId)
		{
			const auto it = g_runtime->periodicCrits.find({ guidFromString(guid), spellId });
			return it == g_runtime->periodicCrits.end() ? 0 : static_cast<int32>(it->second);
		}

		/// How many channels the server has announced for guid (ChannelStart packets).
		int32 luaChannelStartCount(const std::string& guid)
		{
			const auto it = g_runtime->channelStarts.find(guidFromString(guid));
			return it == g_runtime->channelStarts.end() ? 0 : static_cast<int32>(it->second);
		}

		/// How many times guid's cast of spellId went off (SpellGo packets received).
		int32 luaSpellGoCount(const std::string& guid, const uint32 spellId)
		{
			const auto it = g_runtime->spellGos.find({ guidFromString(guid), spellId });
			return it == g_runtime->spellGos.end() ? 0 : static_cast<int32>(it->second);
		}

		/// Name of the last swing error the server reported ("out_of_range", ...), or "none".
		std::string luaLastSwingError()
		{
			return g_runtime->swingErrors == 0 ? std::string("none")
				: std::string(attackSwingEventName(g_runtime->lastSwingError));
		}

		int32 luaSwingErrorCount()
		{
			return static_cast<int32>(g_runtime->swingErrors);
		}

		int32 luaSwingRecoveryCount()
		{
			return static_cast<int32>(g_runtime->swingRecoveries);
		}

		/// Whether the server currently has us auto-attacking. This mirrors the real client: the
		/// state is driven purely by the broadcast AttackStart/AttackStop packets, never by the
		/// requests we send, so it answers "did the server acknowledge?" rather than "did we ask?".
		bool luaIsAutoAttacking()
		{
			return g_runtime->session->GetContext().IsAutoAttacking();
		}

		std::string luaGetName(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? unit->GetName() : std::string();
		}

		float luaGetPosX(const std::string& guid)
		{
			Vector3 position;
			return resolvePosition(guid, position) ? position.x : 0.0f;
		}

		float luaGetPosY(const std::string& guid)
		{
			Vector3 position;
			return resolvePosition(guid, position) ? position.y : 0.0f;
		}

		float luaGetPosZ(const std::string& guid)
		{
			Vector3 position;
			return resolvePosition(guid, position) ? position.z : 0.0f;
		}

		float luaGetDistance(const std::string& guidA, const std::string& guidB)
		{
			Vector3 positionA;
			Vector3 positionB;
			if (!resolvePosition(guidA, positionA) || !resolvePosition(guidB, positionB))
			{
				return -1.0f;
			}
			return (positionB - positionA).GetLength();
		}

		bool luaHasAura(const std::string& guid, const uint32 spellId)
		{
			const BotUnit* unit = findUnit(guid);
			if (!unit)
			{
				return false;
			}

			for (const auto& aura : unit->GetVisibleAuras())
			{
				if (aura.spellId == spellId)
				{
					return true;
				}
			}
			return false;
		}

		bool luaHasSpell(const uint32 spellId)
		{
			return g_runtime->session->GetContext().HasKnownSpell(spellId);
		}

		int32 luaGetTradeSkill(const uint32 skillId)
		{
			const BotUnit* selfUnit = self();
			const TradeSkillData* skill = selfUnit ? selfUnit->GetTradeSkill(skillId) : nullptr;
			return skill ? static_cast<int32>(skill->value) : -1;
		}

		int32 luaGetTradeSkillMax(const uint32 skillId)
		{
			const BotUnit* selfUnit = self();
			const TradeSkillData* skill = selfUnit ? selfUnit->GetTradeSkill(skillId) : nullptr;
			return skill ? static_cast<int32>(skill->max) : -1;
		}

		int32 luaGetItemCount(const uint32 itemId)
		{
			return static_cast<int32>(g_runtime->session->GetRealm().GetObjectManager().GetItemCountByEntry(itemId));
		}

		int32 luaGetMoney()
		{
			const BotUnit* selfUnit = self();
			return selfUnit ? static_cast<int32>(selfUnit->GetMoney()) : -1;
		}

		int32 luaGetBankBagSlotCount()
		{
			const BotUnit* selfUnit = self();
			return selfUnit ? static_cast<int32>(selfUnit->GetBankBagSlotCount()) : -1;
		}

		void luaBuyBankBagSlot(const std::string& banker)
		{
			g_runtime->session->GetRealm().BuyBankBagSlot(guidFromString(banker));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("BuyBankBagSlot", { { "banker", banker } });
			}
		}

		bag_slot_kind::Type bagSlotKind(const std::string& kind)
		{
			if (kind == "character")
			{
				return bag_slot_kind::Character;
			}
			if (kind == "realm")
			{
				return bag_slot_kind::Realm;
			}
			abortScenario(bot_exit_code::ScenarioFailed, "a kind of bag slots is \"character\" or \"realm\", not \"" + kind + "\"");
		}

		int32 luaGetBagSlotCount(const std::string& kind)
		{
			const bag_slot_kind::Type slotKind = bagSlotKind(kind);
			const BotUnit* selfUnit = self();
			return selfUnit ? static_cast<int32>(selfUnit->GetBagSlotCount(slotKind)) : -1;
		}

		void luaSetLootToRealmBags(const bool enabled)
		{
			g_runtime->session->GetRealm().SetLootToRealmBags(enabled);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("SetLootToRealmBags", { { "enabled", enabled } });
			}
		}

		bool luaIsLootToRealmBags()
		{
			const BotUnit* selfUnit = self();
			return selfUnit && selfUnit->IsLootToRealmBags();
		}

		void luaBuyBagSlot(const std::string& kind, const uint32 expectedCount)
		{
			g_runtime->session->GetRealm().BuyBagSlot(bagSlotKind(kind), static_cast<uint8>(expectedCount));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("BuyBagSlot", { { "kind", kind }, { "expected_count", expectedCount } });
			}
		}

		int32 luaLastBuyBagSlotResult()
		{
			return g_runtime->session->GetRealm().GetLastBuyBagSlotResult();
		}

		int32 luaGetXp()
		{
			const BotUnit* selfUnit = self();
			return selfUnit ? static_cast<int32>(selfUnit->GetXp()) : -1;
		}

		int32 luaGetNextLevelXp()
		{
			const BotUnit* selfUnit = self();
			return selfUnit ? static_cast<int32>(selfUnit->GetNextLevelXp()) : -1;
		}

		int32 luaGetStandState(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? static_cast<int32>(unit->GetStandState()) : -1;
		}

		int32 luaGetMoodEmote(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? static_cast<int32>(unit->GetMoodEmote()) : -1;
		}

		int32 luaGetIdlePoseEmote(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? static_cast<int32>(unit->GetIdlePoseEmote()) : -1;
		}

		int32 luaGetSitPoseEmote(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? static_cast<int32>(unit->GetSitPoseEmote()) : -1;
		}

		int32 luaGetSleepPoseEmote(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? static_cast<int32>(unit->GetSleepPoseEmote()) : -1;
		}

		void luaDoEmote(const uint32 emoteId)
		{
			g_runtime->session->GetRealm().SendEmote(emoteId, g_runtime->selectedTarget);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("DoEmote", { { "emote_id", emoteId } });
			}
		}

		void luaCyclePose()
		{
			g_runtime->session->GetRealm().SendCyclePose();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("CyclePose");
			}
		}

		void luaGmLearnEmote(const uint32 emoteId)
		{
			g_runtime->session->GetRealm().CheatLearnEmote(emoteId);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.LearnEmote", { { "emote_id", emoteId } });
			}
		}

		std::string luaLastCastResult()
		{
			const BotUnit::CastState state = g_runtime->session->GetContext().GetLastCastState();
			switch (state.status)
			{
			case BotUnit::CastState::Status::None:
				return "none";
			case BotUnit::CastState::Status::Pending:
				return "pending";
			case BotUnit::CastState::Status::Started:
				return "started";
			case BotUnit::CastState::Status::Succeeded:
				return "ok";
			case BotUnit::CastState::Status::Failed:
				return "failed:" + std::to_string(static_cast<int32>(state.failureReason));
			}
			return "unknown";
		}

		std::string luaFindUnitByEntry(const uint32 entry)
		{
			std::string result;
			g_runtime->session->GetContext().GetObjectManager().ForEachCreature([&result, entry](const BotUnit& unit)
				{
					if (result.empty() && unit.GetEntry() == entry)
					{
						result = guidToString(unit.GetGuid());
					}
				});
			return result;
		}

		/// The living creature of an entry closest to a position, for places with several of one
		/// entry (a field of strayed sows): FindUnitByEntry yields whichever the client met first,
		/// which may well stand out of reach. ignored is a table with the guids to look past as keys,
		/// for creatures that already come along and may stand closer than the one that is wanted.
		std::string luaFindNearestUnitByEntry(const uint32 entry, const float x, const float y, const float z, const luabind::object& ignored)
		{
			const Vector3 position(x, y, z);
			std::string result;
			float nearestSqr = std::numeric_limits<float>::max();
			g_runtime->session->GetContext().GetObjectManager().ForEachCreature([&](const BotUnit& unit)
				{
					if (unit.GetEntry() != entry || !unit.IsAlive())
					{
						return;
					}

					const float distSqr = (unit.GetPosition() - position).GetSquaredLength();
					if (distSqr < nearestSqr)
					{
						const std::string guid = guidToString(unit.GetGuid());
						if (isObjectTruthy(luabind::object(ignored[guid])))
						{
							return;
						}

						nearestSqr = distSqr;
						result = guid;
					}
				});
			return result;
		}

		/// Counts creatures of a given entry the client currently knows about.
		///
		/// FindUnitByEntry only ever yields one guid, which makes "how many of these are up?"
		/// unaskable from a scenario - and that is exactly the question an add cap needs answered.
		/// Only units the client has been told about are counted, so a scenario has to be standing
		/// somewhere they are visible from.
		uint32 luaCountUnitsByEntry(const uint32 entry, const bool aliveOnly)
		{
			uint32 count = 0;
			g_runtime->session->GetContext().GetObjectManager().ForEachCreature([&count, entry, aliveOnly](const BotUnit& unit)
				{
					if (unit.GetEntry() != entry)
					{
						return;
					}

					if (aliveOnly && !unit.IsAlive())
					{
						return;
					}

					++count;
				});
			return count;
		}

		/// Guid of a unit's owner (object_fields::Owner): "0x0" for a unit without one, "" for an
		/// unknown unit. A pet, summon or totem has its summoner as owner.
		std::string luaGetOwner(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? guidToString(unit->GetOwnerGuid()) : std::string();
		}

		/// Guid of the unit's current target (object_fields::TargetUnit): "0x0" for none, "" for an
		/// unknown unit. A creature targets what it attacks.
		std::string luaGetTarget(const std::string& guid)
		{
			const BotUnit* unit = findUnit(guid);
			return unit ? guidToString(unit->GetTargetGuid()) : std::string();
		}

		/// Calls fn for every living creature the client knows that is owned by ownerGuid and, unless
		/// entry is 0, has that entry.
		template <typename F>
		void forEachOwnedCreature(const std::string& ownerGuid, const uint32 entry, F&& fn)
		{
			const uint64 owner = guidFromString(ownerGuid);
			g_runtime->session->GetContext().GetObjectManager().ForEachCreature([owner, entry, &fn](const BotUnit& unit)
				{
					if (owner != 0 && unit.GetOwnerGuid() == owner && unit.IsAlive() && (entry == 0 || unit.GetEntry() == entry))
					{
						fn(unit);
					}
				});
		}

		/// Counts the living creatures the client knows that the unit owns (its pets and summons).
		uint32 luaCountUnitsOwnedBy(const std::string& ownerGuid, const uint32 entry)
		{
			uint32 count = 0;
			forEachOwnedCreature(ownerGuid, entry, [&count](const BotUnit&) { ++count; });
			return count;
		}

		/// The index-th (0-based) living creature owned by the unit, in the client's object order, or "".
		std::string luaGetOwnedUnit(const std::string& ownerGuid, const uint32 entry, const uint32 index)
		{
			std::string result;
			uint32 current = 0;
			forEachOwnedCreature(ownerGuid, entry, [&result, &current, index](const BotUnit& unit)
				{
					if (current++ == index)
					{
						result = guidToString(unit.GetGuid());
					}
				});
			return result;
		}

		/// Guid of the summoned persistent pet as the last PetSpells described it, or "" for none.
		std::string luaGetPet()
		{
			const uint64 petGuid = g_runtime->session->GetRealm().GetPetSpells().petGuid;
			return petGuid != 0 ? guidToString(petGuid) : std::string();
		}

		std::string luaGetPetName()
		{
			return g_runtime->session->GetRealm().GetPetSpells().name;
		}

		uint32 luaGetPetEntry()
		{
			return g_runtime->session->GetRealm().GetPetSpells().petEntry;
		}

		bool luaPetKnowsSpell(const uint32 spellId)
		{
			const auto& spells = g_runtime->session->GetRealm().GetPetSpells().spells;
			return std::find(spells.begin(), spells.end(), spellId) != spells.end();
		}

		uint32 luaPetSpellsCount()
		{
			return g_runtime->session->GetRealm().GetPetSpellsPacketCount();
		}

		int32 luaLastPetResult()
		{
			return g_runtime->session->GetRealm().GetLastPetResult();
		}

		void luaClearLastPetResult()
		{
			g_runtime->session->GetRealm().ClearLastPetResult();
		}

		void luaPetCommand(const uint32 command, const std::string& targetGuid, const uint32 param)
		{
			if (command > pet_command::Dismiss)
			{
				abortScenario(bot_exit_code::ScenarioFailed, "PetCommand: unknown command " + std::to_string(command));
			}

			g_runtime->session->GetRealm().PetCommand(static_cast<uint8>(command), guidFromString(targetGuid), param);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("PetCommand", { { "command", command }, { "target", targetGuid }, { "param", param } });
			}
		}

		void luaPetRename(const std::string& name)
		{
			g_runtime->session->GetRealm().PetRename(name);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("PetRename", { { "name", name } });
			}
		}

		std::string luaFindUnitByName(const std::string& name)
		{
			std::string result;
			std::vector<uint64> unnamedPlayers;
			auto& realm = g_runtime->session->GetRealm();
			g_runtime->session->GetContext().GetObjectManager().ForEachUnit([&](const BotUnit& unit)
				{
					// The name cache outlives the unit, which loses its name when it leaves our view
					const std::string* cachedName = unit.IsPlayer() ? realm.GetCachedName(unit.GetGuid()) : nullptr;
					if (result.empty() && (cachedName ? *cachedName : unit.GetName()) == name)
					{
						result = guidToString(unit.GetGuid());
					}

					if (unit.IsPlayer() && !cachedName)
					{
						unnamedPlayers.push_back(unit.GetGuid());
					}
				});

			// Player names are not part of the spawn packet: ask for them, so a later call finds the player
			for (const uint64 guid : unnamedPlayers)
			{
				realm.QueryName(guid);
			}
			return result;
		}

		/// The name the realm gave this client for a player, in view or not. Empty if it never did.
		std::string luaGetKnownName(const std::string& guid)
		{
			const std::string* const name = g_runtime->session->GetRealm().GetCachedName(guidFromString(guid));
			return name ? *name : std::string();
		}

		void luaTargetUnit(const std::string& guid)
		{
			const uint64 targetGuid = guidFromString(guid);
			g_runtime->selectedTarget = targetGuid;
			g_runtime->session->GetRealm().SetSelection(targetGuid);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("TargetUnit", { { "guid", guid } });
			}
		}

		void luaFaceUnit(const std::string& guid)
		{
			g_runtime->session->GetContext().FaceUnit(guidFromString(guid));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("FaceUnit", { { "guid", guid } });
			}
		}

		bool luaCastSpell(const uint32 spellId, const std::string& targetGuidStr)
		{
			uint64 targetGuid = guidFromString(targetGuidStr);
			if (targetGuid == 0)
			{
				targetGuid = g_runtime->selectedTarget;
			}

			SpellTargetMap targetMap{};
			const BotUnit* selfUnit = self();
			if (targetGuid != 0 && (!selfUnit || targetGuid != selfUnit->GetGuid()))
			{
				targetMap.SetTargetMap(spell_cast_target_flags::Unit);
				targetMap.SetUnitTarget(targetGuid);

				// Most damage spells require the caster to face the target.
				g_runtime->session->GetContext().FaceUnit(targetGuid);
			}

			const bool queued = g_runtime->session->GetContext().CastSpell(spellId, targetMap);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("CastSpell", {
					{ "spell_id", spellId },
					{ "target", guidToString(targetGuid) },
					{ "queued", queued } });
			}
			return queued;
		}

		void luaCancelCast()
		{
			g_runtime->session->GetRealm().sendSinglePacket([](game::OutgoingPacket& packet)
				{
					packet.Start(game::client_realm_packet::CancelCast);
					packet.Finish();
				});
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("CancelCast");
			}
		}

		void luaSendAreaTrigger(const uint32 areaTriggerId)
		{
			// The real client detects area-trigger overlap locally and notifies the server, which
			// validates the reported position before executing the linked trigger. The headless
			// e2e client has no overlap detection, so scenarios walk into the area and send the
			// notification explicitly — the server-side position validation still applies.
			g_runtime->session->GetRealm().sendSinglePacket([areaTriggerId](game::OutgoingPacket& packet)
				{
					packet.Start(game::client_realm_packet::AreaTriggerTriggered);
					packet << io::write<uint32>(areaTriggerId);
					packet.Finish();
				});
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("SendAreaTrigger", { { "area_trigger_id", areaTriggerId } });
			}
		}

		void luaSendAreaTriggerLeft(const uint32 areaTriggerId)
		{
			// The server fires an area trigger once per visit, so entering it again only counts after this.
			g_runtime->session->GetRealm().sendSinglePacket([areaTriggerId](game::OutgoingPacket& packet)
				{
					packet.Start(game::client_realm_packet::AreaTriggerLeft);
					packet << io::write<uint32>(areaTriggerId);
					packet.Finish();
				});
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("SendAreaTriggerLeft", { { "area_trigger_id", areaTriggerId } });
			}
		}

		void luaStartAttack(const std::string& guid)
		{
			g_runtime->session->GetContext().StartAutoAttack(guidFromString(guid));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("StartAttack", { { "guid", guid } });
			}
		}

		void luaStopAttack()
		{
			g_runtime->session->GetContext().StopAutoAttack();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("StopAttack");
			}
		}

		bool luaMoveTo(const float x, const float y, const float z, const uint32 timeoutMs)
		{
			BotSession& session = *g_runtime->session;
			BotMovementController& controller = session.GetMovementController();
			BotContext& context = session.GetContext();

			const Vector3 target(x, y, z);
			if (!controller.MoveTo(context, target))
			{
				if (g_runtime->transcript)
				{
					g_runtime->transcript->Action("MoveTo", { { "x", x }, { "y", y }, { "z", z }, { "result", "no_path" } });
				}
				return false;
			}

			const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
			while (controller.IsActive())
			{
				if (std::chrono::steady_clock::now() >= until)
				{
					controller.Stop(context, "scenario MoveTo timeout");
					if (g_runtime->transcript)
					{
						g_runtime->transcript->Action("MoveTo", { { "x", x }, { "y", y }, { "z", z }, { "result", "timeout" } });
					}
					return false;
				}

				// Path following is advanced by BotSession::Update, which pumpChecked drives via
				// Pump. Doing it here as well would step the controller twice per frame.
				pumpChecked();
			}

			const bool reached = controller.GetStatus() == BotMovementStatus::Reached;
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("MoveTo", { { "x", x }, { "y", y }, { "z", z },
					{ "result", reached ? "reached" : controller.GetLastReason() } });
			}
			return reached;
		}

		// ============================================================
		// Air movement (jump, fall, glide)
		// ============================================================

		/// Height the next Jump lands at; NaN means "where the jump starts".
		float g_landingHeight = std::numeric_limits<float>::quiet_NaN();

		void luaSetLandingHeight(const float height)
		{
			g_landingHeight = height;
		}

		bool luaJump()
		{
			BotContext& context = g_runtime->session->GetContext();
			const float start = context.GetMovementInfo().position.y;
			const float landing = std::isnan(g_landingHeight) ? start : g_landingHeight;
			g_landingHeight = std::numeric_limits<float>::quiet_NaN();

			const bool jumped = context.Jump(landing);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("Jump", { { "from", start }, { "landing", landing }, { "result", jumped } });
			}
			return jumped;
		}

		bool luaOpenGlider()
		{
			const bool opened = g_runtime->session->GetContext().OpenGlider();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("OpenGlider", { { "result", opened } });
			}
			return opened;
		}

		bool luaCloseGlider()
		{
			const bool closed = g_runtime->session->GetContext().CloseGlider();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("CloseGlider", { { "result", closed } });
			}
			return closed;
		}

		void luaSetGlideDirection(const float x, const float z)
		{
			g_runtime->session->GetContext().SetGlideDirection(Vector3(x, 0.0f, z));
		}

		bool luaIsGliding()
		{
			return g_runtime->session->GetContext().IsGliding();
		}

		bool luaIsFalling()
		{
			return g_runtime->session->GetContext().IsAirborne();
		}

		/// Blocks until the bot landed after a jump, or the timeout passed.
		bool luaWaitUntilLanded(const float timeoutSeconds)
		{
			BotContext& context = g_runtime->session->GetContext();
			const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int64>(timeoutSeconds * 1000.0f));
			while (context.IsAirborne())
			{
				if (std::chrono::steady_clock::now() >= until)
				{
					break;
				}

				// The air movement is advanced by BotSession::Update, which pumpChecked drives.
				pumpChecked();
			}

			const bool landed = !context.IsAirborne();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("WaitUntilLanded", { { "y", context.GetMovementInfo().position.y }, { "result", landed } });
			}
			return landed;
		}

		void luaSendChat(const std::string& message, const std::string& channel, const std::string& target)
		{
			ChatType type = ChatType::Say;
			if (channel == "whisper")
			{
				if (target.empty())
				{
					abortScenario(bot_exit_code::ScenarioFailed, "SendChat: a whisper needs a target name");
				}

				g_runtime->session->GetContext().SendChatMessage(message, ChatType::Whisper, target);
				if (g_runtime->transcript)
				{
					g_runtime->transcript->Action("SendChat", { { "message", message }, { "channel", channel }, { "target", target } });
				}
				return;
			}

			if (channel == "general")
			{
				const uint32 channelId = g_runtime->session->GetRealm().FindChatChannelId("General");
				if (channelId == 0)
				{
					abortScenario(bot_exit_code::ScenarioFailed, "SendChat: not a member of the General channel");
				}

				g_runtime->session->GetContext().SendChatMessage(message, ChatType::Channel, std::to_string(channelId));
				if (g_runtime->transcript)
				{
					g_runtime->transcript->Action("SendChat", { { "message", message }, { "channel", channel } });
				}
				return;
			}

			if (channel == "party")
			{
				type = ChatType::Group;
			}
			else if (channel == "yell")
			{
				type = ChatType::Yell;
			}
			else if (channel == "emote")
			{
				type = ChatType::Emote;
			}
			else if (channel == "guild")
			{
				type = ChatType::Guild;
			}
			else if (channel != "say")
			{
				abortScenario(bot_exit_code::ScenarioFailed, "SendChat: unknown channel '" + channel + "' (expected say, party, yell, emote, guild, general or whisper)");
			}

			g_runtime->session->GetContext().SendChatMessage(message, type);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("SendChat", { { "message", message }, { "channel", channel } });
			}
		}

		// ============================================================
		// Party
		// ============================================================

		void luaInviteToParty(const std::string& playerName)
		{
			g_runtime->session->GetContext().InviteToParty(playerName);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("InviteToParty", { { "name", playerName } });
			}
		}

		void luaAcceptPartyInvitation()
		{
			g_runtime->session->GetContext().AcceptPartyInvitation();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("AcceptPartyInvitation");
			}
		}

		void luaLeaveParty()
		{
			g_runtime->session->GetContext().LeaveParty();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("LeaveParty");
			}
		}

		/// Asks the server to equip every item in the backpack. Empty slots and items that
		/// cannot be worn are rejected server-side, which is harmless.
		void luaEquipFromBackpack()
		{
			BotRealmConnector& realm = g_runtime->session->GetRealm();
			for (uint8 slot = player_inventory_pack_slots::Start; slot < player_inventory_pack_slots::End; ++slot)
			{
				realm.AutoEquipItem(player_inventory_slots::Bag_0, slot);
			}

			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("EquipFromBackpack");
			}
		}

		/// Turns a 0-based backpack index into the slot number of the inventory packets.
		uint8 backpackSlot(const uint32 packIndex, const char* function)
		{
			if (packIndex >= player_inventory_pack_slots::End - player_inventory_pack_slots::Start)
			{
				abortScenario(bot_exit_code::ScenarioFailed, std::string(function) + ": slot out of range");
			}

			return static_cast<uint8>(player_inventory_pack_slots::Start + packIndex);
		}

		const BotItemState* backpackItem(const uint32 packIndex, const char* function)
		{
			const BotObjectManager& objects = g_runtime->session->GetRealm().GetObjectManager();
			return objects.GetItem(objects.GetSelfInventorySlot(backpackSlot(packIndex, function)));
		}

		/// The item id in a backpack slot (0-based), 0 if it is empty.
		int32 luaGetBackpackItem(const uint32 packIndex)
		{
			const BotItemState* item = backpackItem(packIndex, "GetBackpackItem");
			return item ? static_cast<int32>(item->entry) : 0;
		}

		/// The stack count in a backpack slot (0-based), 0 if it is empty.
		int32 luaGetBackpackItemCount(const uint32 packIndex)
		{
			const BotItemState* item = backpackItem(packIndex, "GetBackpackItemCount");
			return item ? static_cast<int32>(std::max(item->stackCount, 1u)) : 0;
		}

		/// The item id in a slot, 0 if it is empty, -1 if the server has named an item there but not described it yet.
		int32 luaGetItemAt(const uint32 bag, const uint32 slot)
		{
			const BotObjectManager& objects = g_runtime->session->GetRealm().GetObjectManager();
			uint64 guid = 0;
			if (bag == player_inventory_slots::Bag_0)
			{
				guid = objects.GetSelfInventorySlot(static_cast<uint8>(slot));
			}
			else if (const uint64 bagGuid = objects.GetSelfInventorySlot(static_cast<uint8>(bag)); bagGuid != 0)
			{
				const BotItemState* container = objects.GetItem(bagGuid);
				if (!container)
				{
					return -1;
				}
				guid = slot < container->slots.size() ? container->slots[slot] : 0;
			}

			if (guid == 0)
			{
				return 0;
			}
			const BotItemState* item = objects.GetItem(guid);
			return item ? static_cast<int32>(item->entry) : -1;
		}

		/// Moves an item between any two slots. Sent unchecked, so a scenario can also test what the server refuses.
		void luaMoveItem(const uint32 srcBag, const uint32 srcSlot, const uint32 dstBag, const uint32 dstSlot)
		{
			g_runtime->session->GetRealm().SwapItem(static_cast<uint8>(srcBag), static_cast<uint8>(srcSlot),
				static_cast<uint8>(dstBag), static_cast<uint8>(dstSlot));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("MoveItem",
					{ { "src_bag", srcBag }, { "src_slot", srcSlot }, { "dst_bag", dstBag }, { "dst_slot", dstSlot } });
			}
		}

		/// Splits count items off a backpack stack into another backpack slot (both 0-based). Sent
		/// unchecked, so a scenario can also test what the server refuses.
		void luaSplitBackpackItem(const uint32 packIndex, const uint32 destPackIndex, const uint32 count)
		{
			const uint8 source = backpackSlot(packIndex, "SplitBackpackItem");
			const uint8 destination = backpackSlot(destPackIndex, "SplitBackpackItem");
			g_runtime->session->GetRealm().SplitItem(player_inventory_slots::Bag_0, source,
				player_inventory_slots::Bag_0, destination, static_cast<uint8>(count));

			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("SplitBackpackItem",
					{ { "pack_index", packIndex }, { "dest_pack_index", destPackIndex }, { "count", count } });
			}
		}

		void luaSortInventory()
		{
			g_runtime->session->GetRealm().SortInventory();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("SortInventory");
			}
		}

		/// Moves the item in backpack slot packIndex (0-based) into equipment slot equipSlot, swapping
		/// whatever was equipped there into the backpack. Unlike EquipFromBackpack this can target the
		/// off hand (16), which auto-equip never picks for a one-handed weapon.
		void luaEquipBackpackItemTo(const uint32 packIndex, const uint32 equipSlot)
		{
			if (packIndex >= player_inventory_pack_slots::End - player_inventory_pack_slots::Start ||
				(equipSlot >= player_equipment_slots::End && equipSlot != player_glider_slots::Slot))
			{
				abortScenario(bot_exit_code::ScenarioFailed, "EquipBackpackItemTo: slot out of range");
			}

			g_runtime->session->GetRealm().SwapInventoryItems(
				static_cast<uint8>(player_inventory_pack_slots::Start + packIndex), static_cast<uint8>(equipSlot));

			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("EquipBackpackItemTo",
					{ { "pack_index", packIndex }, { "equip_slot", equipSlot } });
			}
		}

		bool luaHasPendingPartyInvitation()
		{
			return g_runtime->session->GetRealm().HasPendingPartyInvitation();
		}

		bool luaIsInParty()
		{
			return g_runtime->session->GetContext().IsInParty();
		}

		/// Whether the group list shows that other member as online. False if there is no such member.
		bool luaIsPartyMemberOnline(const std::string& name)
		{
			const BotRealmConnector& realm = g_runtime->session->GetRealm();
			for (uint32 i = 0; i < realm.GetPartyMemberCount(); ++i)
			{
				const BotPartyMember* const member = realm.GetPartyMember(i);
				if (member && member->name == name)
				{
					return (member->status & group_member_status::Online) != 0;
				}
			}
			return false;
		}

		uint32 luaGetPartyMemberCount()
		{
			return g_runtime->session->GetContext().GetPartyMemberCount();
		}

		// ============================================================
		// GM commands
		// ============================================================

		void luaGmAddItem(const uint32 itemId, const uint32 count)
		{
			g_runtime->session->GetRealm().CheatAddItem(itemId, static_cast<uint8>(count));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.AddItem", { { "item_id", itemId }, { "count", count } });
			}
		}

		void luaGmLearnSpell(const uint32 spellId)
		{
			g_runtime->session->GetRealm().CheatLearnSpell(spellId);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.LearnSpell", { { "spell_id", spellId } });
			}
		}

		void luaGmPetAdd(const uint32 petEntry)
		{
			g_runtime->session->GetRealm().CheatPetAdd(petEntry);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.PetAdd", { { "pet_entry", petEntry } });
			}
		}

		void luaGmPetRemove(const uint32 petEntry)
		{
			g_runtime->session->GetRealm().CheatPetRemove(petEntry);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.PetRemove", { { "pet_entry", petEntry } });
			}
		}

		void luaGmPetTame()
		{
			g_runtime->session->GetRealm().CheatPetTame();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.PetTame", {});
			}
		}

		/// Leaves cutscenes the server starts to the scenario (false) or lets the client skip them
		/// right away as a bot does (true, the default).
		void luaSetCutsceneAutoSkip(const bool autoSkip)
		{
			g_runtime->session->GetRealm().SetCutsceneAutoSkip(autoSkip);
		}

		uint32 luaCutsceneStartCount()
		{
			return g_runtime->session->GetRealm().GetCutsceneStartCount();
		}

		uint32 luaCutsceneEndCount()
		{
			return g_runtime->session->GetRealm().GetCutsceneEndCount();
		}

		uint32 luaLastCutsceneId()
		{
			return g_runtime->session->GetRealm().GetLastCutsceneId();
		}

		int32 luaLastCutsceneEndReason()
		{
			return g_runtime->session->GetRealm().GetLastCutsceneEndReason();
		}

		void luaCutsceneBegin(const uint32 cutsceneId)
		{
			g_runtime->session->GetRealm().CutsceneBegin(cutsceneId);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("CutsceneBegin", {});
			}
		}

		void luaCutsceneEnd(const uint32 cutsceneId, const bool skipped)
		{
			g_runtime->session->GetRealm().CutsceneEnd(cutsceneId, skipped);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("CutsceneEnd", {});
			}
		}

		void luaGmPlayCutscene(const uint32 cutsceneId)
		{
			g_runtime->session->GetRealm().CheatPlayCutscene(cutsceneId);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.PlayCutscene", {});
			}
		}

		void luaGmPetMake()
		{
			g_runtime->session->GetRealm().CheatPetMake();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.PetMake", {});
			}
		}

		void luaGmLevelUp(const uint32 levels)
		{
			g_runtime->session->GetRealm().CheatLevelUp(static_cast<uint8>(levels));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.LevelUp", { { "levels", levels } });
			}
		}

		void luaGmClassLevelUp(const uint32 levels)
		{
			g_runtime->session->GetRealm().CheatClassLevelUp(static_cast<uint8>(levels));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.ClassLevelUp", { { "levels", levels } });
			}
		}

		void luaGmGiveMoney(const uint32 amount)
		{
			g_runtime->session->GetRealm().CheatGiveMoney(amount);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.GiveMoney", { { "amount", amount } });
			}
		}

		std::string luaGmCreateMonster(const uint32 entry)
		{
			BotObjectManager& objects = g_runtime->session->GetRealm().GetObjectManager();

			// Snapshot known creature guids so the newly spawned one can be identified.
			std::set<uint64> knownGuids;
			objects.ForEachCreature([&knownGuids](const BotUnit& unit)
				{
					knownGuids.insert(unit.GetGuid());
				});

			// The server spawns the monster on the player's position. A world-spawned creature of the
			// same entry can come into view at the same moment; taking it for the new one leaves the real
			// spawn alive on the shared map, fighting every later scenario's character. A creature walking
			// into view appears at the edge of the visibility range, so a new one near the player is taken
			// at once. The client's own position may lag the server's by a few units (right after a
			// MoveTo, say), hence the generous radius; a farther one is only the fallback at the deadline.
			// The client's movement state, not the self unit: the server never echoes our own
			// movement, so the unit still stands wherever the character last spawned.
			const Vector3 spawnPosition = g_runtime->session->GetContext().GetPosition();
			constexpr float nearSpawnDistanceSq = 10.0f * 10.0f;

			g_runtime->session->GetRealm().CheatCreateMonster(entry);

			uint64 nearestGuid = 0;
			const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(15);
			while (true)
			{
				nearestGuid = 0;
				float nearestDistanceSq = std::numeric_limits<float>::max();
				objects.ForEachCreature([&](const BotUnit& unit)
					{
						if (unit.GetEntry() != entry || knownGuids.find(unit.GetGuid()) != knownGuids.end())
						{
							return;
						}

						const float distanceSq = unit.GetDistanceToSquared(spawnPosition);
						if (distanceSq < nearestDistanceSq)
						{
							nearestDistanceSq = distanceSq;
							nearestGuid = unit.GetGuid();
						}
					});

				const bool expired = std::chrono::steady_clock::now() >= until;
				if (nearestGuid != 0 && (nearestDistanceSq <= nearSpawnDistanceSq || expired))
				{
					const std::string guidStr = guidToString(nearestGuid);
					if (g_runtime->transcript)
					{
						g_runtime->transcript->Action("GM.CreateMonster", { { "entry", entry }, { "guid", guidStr } });
					}
					return guidStr;
				}

				if (expired)
				{
					break;
				}

				pumpChecked();
			}

			abortScenario(bot_exit_code::ScenarioFailed,
				"GM.CreateMonster: monster with entry " + std::to_string(entry) + " did not spawn within 15s");
		}

		void luaGmDestroyMonster(const std::string& guid)
		{
			g_runtime->session->GetRealm().CheatDestroyMonster(guidFromString(guid));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.DestroyMonster", { { "guid", guid } });
			}
		}

		std::string luaGmCreateObject(const uint32 entry, const uint32 state)
		{
			BotObjectManager& objects = g_runtime->session->GetRealm().GetObjectManager();

			// Remember the previously known first match (if any) so the newly spawned object can
			// be told apart. Scenarios are expected to spawn at most one object per entry.
			const BotWorldObjectState* existing = objects.FindWorldObjectByEntry(entry);
			const uint64 existingGuid = existing ? existing->guid : 0;

			g_runtime->session->GetRealm().CheatCreateObject(entry, state);

			const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(15);
			while (std::chrono::steady_clock::now() < until)
			{
				const BotWorldObjectState* spawned = objects.FindWorldObjectByEntry(entry);
				if (spawned && spawned->guid != existingGuid)
				{
					const std::string guidStr = guidToString(spawned->guid);
					if (g_runtime->transcript)
					{
						g_runtime->transcript->Action("GM.CreateObject", { { "entry", entry }, { "state", state }, { "guid", guidStr } });
					}
					return guidStr;
				}

				pumpChecked();
			}

			abortScenario(bot_exit_code::ScenarioFailed,
				"GM.CreateObject: object with entry " + std::to_string(entry) + " did not spawn within 15s");
		}

		std::string luaFindObjectByEntry(const uint32 entry)
		{
			const BotWorldObjectState* object = g_runtime->session->GetRealm().GetObjectManager().FindWorldObjectByEntry(entry);
			if (!object)
			{
				return "";
			}

			return guidToString(object->guid);
		}

		std::string luaFindNearestObjectByEntry(const uint32 entry, const float x, const float y, const float z)
		{
			const BotWorldObjectState* object = g_runtime->session->GetRealm().GetObjectManager().FindNearestWorldObjectByEntry(entry, Vector3(x, y, z));
			if (!object)
			{
				return "";
			}

			return guidToString(object->guid);
		}

		uint32 luaGetObjectDynamicFlags(const std::string& guidStr)
		{
			const BotWorldObjectState* object = g_runtime->session->GetRealm().GetObjectManager().GetWorldObject(guidFromString(guidStr));
			if (!object)
			{
				abortScenario(bot_exit_code::ScenarioFailed, "GetObjectDynamicFlags: unknown object guid " + guidStr);
			}

			return object->dynamicFlags;
		}

		uint32 luaGetObjectState(const std::string& guidStr)
		{
			const BotWorldObjectState* object = g_runtime->session->GetRealm().GetObjectManager().GetWorldObject(guidFromString(guidStr));
			if (!object)
			{
				abortScenario(bot_exit_code::ScenarioFailed, "GetObjectState: unknown object guid " + guidStr);
			}

			return object->state;
		}

		int64 luaGetUnitFlags(const std::string& guidStr)
		{
			const BotUnit* unit = findUnit(guidStr);
			return unit ? static_cast<int64>(unit->GetUnitFlags()) : -1;
		}

		void luaLootUnit(const std::string& guidStr)
		{
			g_runtime->session->GetRealm().Loot(guidFromString(guidStr));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("LootUnit", { { "guid", guidStr } });
			}
		}

		/// Takes the item in one slot of the open loot window into the backpack.
		void luaTakeLootItem(const uint32 lootSlot)
		{
			g_runtime->session->GetRealm().AutoStoreLootItem(static_cast<uint8>(lootSlot));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("TakeLootItem", { { "slot", lootSlot } });
			}
		}

		/// Picks an option of an npc's gossip menu. The server accepts it only if the npc offers the
		/// character that menu page and the option's condition is met.
		void luaSelectGossipOption(const std::string& npc, const uint32 menuId, const uint32 optionId)
		{
			g_runtime->session->GetRealm().ExecuteGossipAction(guidFromString(npc), menuId, optionId);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("SelectGossipOption", { { "npc", npc }, { "menu_id", menuId }, { "option_id", optionId } });
			}
		}

		/// Uses an item from the backpack, optionally on a unit, the way a click on the item does.
		/// @returns false if the character carries no such item in its backpack.
		bool luaUseItem(const uint32 itemId, const std::string& targetStr)
		{
			BotRealmConnector& realm = g_runtime->session->GetRealm();
			const BotObjectManager& objects = realm.GetObjectManager();

			// The server wants the slot the item is in, so find the backpack slot holding it.
			const BotItemState* item = nullptr;
			uint8 itemSlot = 0;
			for (uint8 slot = player_inventory_pack_slots::Start; slot < player_inventory_pack_slots::End && item == nullptr; ++slot)
			{
				const BotItemState* candidate = objects.GetItem(objects.GetSelfInventorySlot(slot));
				if (candidate != nullptr && candidate->entry == itemId)
				{
					item = candidate;
					itemSlot = slot;
				}
			}

			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("UseItem", { { "item_id", itemId }, { "target", targetStr }, { "found", item != nullptr } });
			}

			if (item == nullptr)
			{
				return false;
			}

			SpellTargetMap targetMap{};
			if (!targetStr.empty())
			{
				targetMap.SetTargetMap(spell_cast_target_flags::Unit);
				targetMap.SetUnitTarget(guidFromString(targetStr));
			}
			else
			{
				targetMap.SetTargetMap(spell_cast_target_flags::Self);
			}

			realm.UseItem(player_inventory_slots::Bag_0, itemSlot, item->guid, targetMap);
			return true;
		}

		void luaReleaseLoot(const std::string& guidStr)
		{
			g_runtime->session->GetRealm().LootRelease(guidFromString(guidStr));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("ReleaseLoot", { { "guid", guidStr } });
			}
		}

		bool luaGmCheckLoS(const std::string& guidStr)
		{
			BotRealmConnector& realm = g_runtime->session->GetRealm();

			const uint32 previousCounter = realm.GetLosResultCounter();
			realm.CheatCheckLineOfSight(guidFromString(guidStr));

			const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
			while (std::chrono::steady_clock::now() < until)
			{
				if (realm.GetLosResultCounter() != previousCounter)
				{
					const bool result = realm.GetLastLosResult();
					if (g_runtime->transcript)
					{
						g_runtime->transcript->Action("GM.CheckLoS", { { "guid", guidStr }, { "clear", result } });
					}
					return result;
				}

				pumpChecked();
			}

			abortScenario(bot_exit_code::ScenarioFailed, "GM.CheckLoS: no line of sight result received within 10s");
		}

		bool luaCastSpellOnObject(const uint32 spellId, const std::string& targetGuidStr)
		{
			const uint64 targetGuid = guidFromString(targetGuidStr);

			SpellTargetMap targetMap{};
			targetMap.SetTargetMap(spell_cast_target_flags::Object);
			targetMap.SetObjectTarget(targetGuid);

			const bool queued = g_runtime->session->GetContext().CastSpell(spellId, targetMap);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("CastSpellOnObject", {
					{ "spell_id", spellId },
					{ "target", targetGuidStr },
					{ "queued", queued } });
			}
			return queued;
		}

		void luaUseObject(const std::string& targetGuidStr)
		{
			g_runtime->session->GetRealm().UseObject(guidFromString(targetGuidStr));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("UseObject", { { "target", targetGuidStr } });
			}
		}

		void luaGmKillTarget()
		{
			g_runtime->session->GetRealm().CheatKill();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.KillTarget");
			}
		}

		void luaGmSetInstanceVariable(const uint32 key, const int64 value)
		{
			g_runtime->session->GetRealm().CheatSetInstanceVariable(key, value);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.SetInstanceVariable(" + std::to_string(key) + ", " + std::to_string(value) + ")");
			}
		}

		void luaGmDamageTarget(const uint32 amount)
		{
			g_runtime->session->GetRealm().CheatDamage(amount);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.DamageTarget(" + std::to_string(amount) + ")");
			}
		}

		/// The realm hands GM flags to the world node. On a direct connection nothing keeps the packets that go to the
		/// node afterwards from overtaking them.
		void waitForGmFlags()
		{
			if (g_runtime->session->GetRealm().IsDirect())
			{
				luaSleep(250);
			}
		}

		void luaGmInvisible(const bool enable)
		{
			g_runtime->session->GetRealm().CheatInvisible(enable);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action(enable ? "GM.Invisible(true)" : "GM.Invisible(false)");
			}
			waitForGmFlags();
		}

		void luaGmGodmode(const bool enable)
		{
			g_runtime->session->GetRealm().CheatGodmode(enable);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action(enable ? "GM.Godmode(true)" : "GM.Godmode(false)");
			}
			waitForGmFlags();
		}

		void luaGmResetCooldowns()
		{
			g_runtime->session->GetRealm().CheatResetCooldowns();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.ResetCooldowns");
			}
		}

		void luaGmRevive()
		{
			g_runtime->session->GetRealm().CheatRevive();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.Revive");
			}
		}

		void luaGmHeal()
		{
			g_runtime->session->GetRealm().CheatHeal();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.Heal");
			}
		}

		void luaGmRestorePower()
		{
			g_runtime->session->GetRealm().CheatRestorePower();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.RestorePower");
			}
		}

		void luaGmSummon(const std::string& playerName)
		{
			g_runtime->session->GetRealm().CheatSummon(playerName);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.Summon", { { "name", playerName } });
			}
		}

		void luaGmGotoPlayer(const std::string& playerName)
		{
			g_runtime->session->GetRealm().CheatTeleportToPlayer(playerName);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.GotoPlayer", { { "name", playerName } });
			}
		}

		void luaGmFollow(const std::string& playerName)
		{
			g_runtime->session->GetRealm().CheatGhost(playerName);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.Follow", { { "name", playerName } });
			}
		}

		void luaGmWorldPort(const uint32 mapId, const float x, const float y, const float z, const float facing)
		{
			BotSession& session = *g_runtime->session;
			const size_t notices = g_runtime->worldNotices.size();
			session.GetRealm().CheatWorldPort(mapId, Vector3(x, y, z), facing);

			// The session takes the new position and lands once the teleport is acked, or - across
			// maps - once the new world node has spawned the character. Wait for that rather than
			// for the packet: walking off before the landing has every movement packet refused.
			const Vector3 target(x, y, z);
			const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(15);
			while (std::chrono::steady_clock::now() < until)
			{
				const BotContext& context = session.GetContext();
				if (context.IsWorldReady() && context.GetCurrentMapId() == mapId
					&& (context.GetPosition() - target).GetSquaredLength() < 1.0f)
				{
					break;
				}
				if (g_runtime->worldNotices.size() > notices && g_runtime->worldNotices.back() >= game::world_notice::ServicesUnavailable)
				{
					// The realm refused it.
					break;
				}
				pumpChecked();
			}

			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.Worldport", { { "map", mapId }, { "x", x }, { "y", y }, { "z", z } });
			}
		}

		/// Waits for the GameTimeInfo a time of day change produces: the first one after
		/// previousCounter that carries the requested transition. Periodic clock syncs, which carry
		/// no transition, are skipped — so a scenario must not request a transition of 0, which a
		/// periodic sync could satisfy.
		std::string waitForTimeOfDayChange(const char* action, const uint32 previousCounter, const uint32 transitionMs)
		{
			BotRealmConnector& realm = g_runtime->session->GetRealm();

			uint32 seenCounter = previousCounter;
			const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
			while (std::chrono::steady_clock::now() < until)
			{
				if (realm.GetGameTimeInfoCounter() != seenCounter)
				{
					seenCounter = realm.GetGameTimeInfoCounter();
					if (realm.GetLastGameTimeTransitionMs() == transitionMs)
					{
						const std::string received = FormatTimeOfDay(realm.GetLastGameTime());
						if (g_runtime->transcript)
						{
							g_runtime->transcript->Action(action, { { "time", received }, { "transition_ms", transitionMs } });
						}
						return received;
					}
				}

				pumpChecked();
			}

			abortScenario(bot_exit_code::ScenarioFailed, std::string(action) + ": no game time update received within 10s");
		}

		std::string luaGmSetTimeOfDay(const std::string& timeText, const uint32 transitionSeconds)
		{
			GameTime timeOfDay = 0;
			if (!ParseTimeOfDay(timeText, timeOfDay))
			{
				abortScenario(bot_exit_code::ScenarioFailed, "GM.SetTimeOfDay: invalid time of day '" + timeText + "'");
			}

			// The realm caps the transition, and the change is recognized by the capped value
			const uint32 transitionMs = std::min(transitionSeconds, MaxTimeOfDayTransitionMs / 1000) * 1000;

			BotRealmConnector& realm = g_runtime->session->GetRealm();
			const uint32 previousCounter = realm.GetGameTimeInfoCounter();
			realm.CheatSetTimeOfDay(timeOfDay, transitionMs);
			return waitForTimeOfDayChange("GM.SetTimeOfDay", previousCounter, transitionMs);
		}

		std::string luaGmResetTimeOfDay(const uint32 transitionSeconds)
		{
			const uint32 transitionMs = std::min(transitionSeconds, MaxTimeOfDayTransitionMs / 1000) * 1000;

			BotRealmConnector& realm = g_runtime->session->GetRealm();
			const uint32 previousCounter = realm.GetGameTimeInfoCounter();
			realm.CheatResetTimeOfDay(transitionMs);
			return waitForTimeOfDayChange("GM.ResetTimeOfDay", previousCounter, transitionMs);
		}

		/// Waits for the first ShutdownCountdown after previousCounter and returns its seconds.
		uint32 waitForShutdownCountdown(const char* action, const uint32 previousCounter)
		{
			BotRealmConnector& realm = g_runtime->session->GetRealm();

			const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
			while (std::chrono::steady_clock::now() < until)
			{
				if (realm.GetShutdownCountdownCounter() != previousCounter)
				{
					const uint32 seconds = realm.GetLastShutdownCountdown();
					if (g_runtime->transcript)
					{
						g_runtime->transcript->Action(action, { { "seconds", seconds } });
					}
					return seconds;
				}

				pumpChecked();
			}

			abortScenario(bot_exit_code::ScenarioFailed, std::string(action) + ": no shutdown countdown received within 10s");
		}

		uint32 luaGmScheduleShutdown(const uint32 delaySeconds)
		{
			BotRealmConnector& realm = g_runtime->session->GetRealm();
			const uint32 previousCounter = realm.GetShutdownCountdownCounter();
			realm.GmShutdown(game::gm_shutdown_action::Start, delaySeconds);
			return waitForShutdownCountdown("GM.ScheduleShutdown", previousCounter);
		}

		bool luaGmCancelShutdown()
		{
			BotRealmConnector& realm = g_runtime->session->GetRealm();
			const uint32 previousCounter = realm.GetShutdownCountdownCounter();
			realm.GmShutdown(game::gm_shutdown_action::Cancel, 0);
			return waitForShutdownCountdown("GM.CancelShutdown", previousCounter) == ShutdownCountdownCancelled;
		}

		/// Requests the shard list and returns { own = id, shards = { { id, map, node, state, players } },
		/// queues = { [map] = length } }.
		luabind::object luaGmGetShards(lua_State* state)
		{
			BotRealmConnector& realm = g_runtime->session->GetRealm();
			const uint32 previousCounter = realm.GetShardListCounter();
			realm.GmShardList();

			const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
			while (realm.GetShardListCounter() == previousCounter)
			{
				if (std::chrono::steady_clock::now() >= until)
				{
					abortScenario(bot_exit_code::ScenarioFailed, "GM.GetShards: no shard list received within 10s");
				}
				pumpChecked();
			}

			const game::ShardListData& list = realm.GetLastShardList();
			luabind::object shards = luabind::newtable(state);
			int index = 0;
			for (const game::ShardListData::Shard& shard : list.shards)
			{
				luabind::object entry = luabind::newtable(state);
				entry["id"] = shard.id.to_string();
				entry["map"] = shard.mapId;
				entry["node"] = shard.node;
				entry["state"] = std::string(GetShardStateName(shard.state));
				entry["players"] = shard.players;
				entry["direct"] = shard.isDirect;
				shards[++index] = entry;
			}

			luabind::object queues = luabind::newtable(state);
			for (const game::ShardListData::Queue& queue : list.queues)
			{
				queues[queue.mapId] = queue.length;
			}

			luabind::object result = luabind::newtable(state);
			result["own"] = list.own.to_string();
			result["shards"] = shards;
			result["queues"] = queues;
			return result;
		}

		/// Requests the node list and returns { { name, retiring, players, capacity, shards,
		/// dungeons = { { id, map, players } } } }.
		luabind::object luaGmGetNodes(lua_State* state)
		{
			BotRealmConnector& realm = g_runtime->session->GetRealm();
			const uint32 previousCounter = realm.GetNodeListCounter();
			realm.GmNodeList();

			const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
			while (realm.GetNodeListCounter() == previousCounter)
			{
				if (std::chrono::steady_clock::now() >= until)
				{
					abortScenario(bot_exit_code::ScenarioFailed, "GM.GetNodes: no node list received within 10s");
				}
				pumpChecked();
			}

			luabind::object nodes = luabind::newtable(state);
			int index = 0;
			for (const game::NodeListData::Node& node : realm.GetLastNodeList().nodes)
			{
				luabind::object dungeons = luabind::newtable(state);
				int dungeonIndex = 0;
				for (const game::NodeListData::Dungeon& dungeon : node.dungeons)
				{
					luabind::object entry = luabind::newtable(state);
					entry["id"] = dungeon.id.to_string();
					entry["map"] = dungeon.mapId;
					entry["players"] = dungeon.players;
					dungeons[++dungeonIndex] = entry;
				}

				luabind::object entry = luabind::newtable(state);
				entry["name"] = node.name;
				entry["retiring"] = node.isRetiring;
				entry["players"] = node.players;
				entry["capacity"] = node.capacity;
				entry["shards"] = node.shards;
				entry["dungeons"] = dungeons;
				nodes[++index] = entry;
			}
			return nodes;
		}

		void luaGmDrainShard(const std::string& shard)
		{
			g_runtime->session->GetRealm().GmShardDrain(shard);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.DrainShard", { { "shard", shard } });
			}
		}

		void luaGmRetireNode(const std::string& name, const uint32 seconds)
		{
			g_runtime->session->GetRealm().GmNodeRetire(name, seconds);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.RetireNode", { { "name", name }, { "seconds", seconds } });
			}
		}

		void luaGmKeepNode(const std::string& name)
		{
			g_runtime->session->GetRealm().GmNodeRetireCancel(name);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.KeepNode", { { "name", name } });
			}
		}

		void luaGmGotoShard(const std::string& shard)
		{
			g_runtime->session->GetRealm().GmShardGoto(shard);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.GotoShard", { { "shard", shard } });
			}
		}

		void luaGmCloseShard(const std::string& shard, const uint32 seconds)
		{
			g_runtime->session->GetRealm().GmShardClose(shard, seconds);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.CloseShard", { { "shard", shard }, { "seconds", seconds } });
			}
		}

		void luaSwitchWorldNow()
		{
			g_runtime->session->GetRealm().SwitchWorldNow();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("Player.SwitchWorldNow", {});
			}
		}

		void luaTradeWith(const std::string& guid)
		{
			g_runtime->session->GetRealm().InitiateTrade(guidFromString(guid));
		}

		void luaAcceptTradeInvite()
		{
			g_runtime->session->GetRealm().AcceptTradeInvite();
		}

		void luaOfferMoney(const uint32 money)
		{
			g_runtime->session->GetRealm().TradeSetMoney(money);
		}

		bool luaHasTradeInvite()
		{
			return g_runtime->hasTradeInvite;
		}

		bool luaIsTrading()
		{
			return g_runtime->isTrading;
		}

		/// Returns the last notice about the closing of the shard: { type, seconds, name, counter }.
		luabind::object luaGetWorldClosing(lua_State* state)
		{
			static constexpr const char* names[] = { "countdown", "failed", "open", "group", "ended" };
			static_assert(std::size(names) == game::world_closing_notice::Count_);

			const WorldClosingNotice& notice = g_runtime->session->GetRealm().GetWorldClosing();
			luabind::object result = luabind::newtable(state);
			result["type"] = std::string(names[std::min<size_t>(notice.type, std::size(names) - 1)]);
			result["seconds"] = notice.seconds;
			result["name"] = notice.name;
			result["counter"] = notice.counter;
			return result;
		}

		void luaGmSetSpeed(const float speed)
		{
			g_runtime->session->GetRealm().CheatSpeed(speed);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.SetSpeed", { { "speed", speed } });
			}
		}

		void luaGmAcceptQuest(const uint32 questId)
		{
			g_runtime->session->GetRealm().CheatAcceptQuest(questId);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.AcceptQuest", { { "quest_id", questId } });
			}
		}

		void luaGmTurnInQuest(const uint32 questId, const uint32 rewardChoice)
		{
			g_runtime->session->GetRealm().CheatTurnInQuest(questId, static_cast<uint8>(rewardChoice));
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.TurnInQuest", { { "quest_id", questId }, { "reward_choice", rewardChoice } });
			}
		}

		/// Accepts a quest at the quest giver, the way a player does: the server checks that the giver
		/// offers it and that the character stands next to it, and raises the giver's OnQuestAccept.
		void luaAcceptQuestFrom(const std::string& questGiver, const uint32 questId)
		{
			g_runtime->session->GetRealm().AcceptQuest(guidFromString(questGiver), questId);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("AcceptQuestFrom", { { "quest_giver", questGiver }, { "quest_id", questId } });
			}
		}

		/// Turns a completed quest in at its quest ender, the way a player does, so the ender's
		/// OnQuestReward triggers run (GM.TurnInQuest skips the quest ender).
		void luaTurnInQuestAt(const std::string& questGiver, const uint32 questId, const uint32 rewardChoice)
		{
			const uint64 guid = guidFromString(questGiver);
			g_runtime->session->GetRealm().QuestGiverCompleteQuest(guid, questId);
			g_runtime->session->GetRealm().QuestGiverChooseQuestReward(guid, questId, rewardChoice);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("TurnInQuestAt", { { "quest_giver", questGiver }, { "quest_id", questId }, { "reward_choice", rewardChoice } });
			}
		}

		/// Abandons a quest from the quest log, the way a player does.
		void luaAbandonQuest(const uint32 questId)
		{
			g_runtime->session->GetRealm().AbandonQuest(questId);
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("AbandonQuest", { { "quest_id", questId } });
			}
		}

		void luaGmClearInventory()
		{
			g_runtime->session->GetRealm().CheatClearInventory();
			if (g_runtime->transcript)
			{
				g_runtime->transcript->Action("GM.ClearInventory", {});
			}
		}

		void registerScenarioApi(lua_State* state)
		{
			luabind::scope apiScope = (
				// Control
				luabind::def_lambda("Log", &luaLog),
				luabind::def_lambda("SleepImpl", &luaSleep),
				luabind::def_lambda("GetTimeMs", &luaGetTimeMs),
				luabind::def_lambda("AssertImpl", &luaAssert),
				luabind::def_lambda("Fail", &luaFail),
				luabind::def_lambda("WaitUntilImpl", &luaWaitUntil),
				luabind::def_lambda("IsDirect", &luaIsDirect),
				luabind::def_lambda("IsNodeConnected", &luaIsNodeConnected),
				luabind::def_lambda("GetNodePort", &luaGetNodePort),
				luabind::def_lambda("SetMeasuring", &luaSetMeasuring),
				luabind::def_lambda("GetRealmLatency", &luaGetRealmLatency),
				luabind::def_lambda("GetNodeLatency", &luaGetNodeLatency),
				luabind::def_lambda("GetRealmPort", &luaGetRealmPort),
				luabind::def_lambda("SetRealmPort", &luaSetRealmPort),
				luabind::def_lambda("CutNodeConnection", &luaCutNodeConnection),
				luabind::def_lambda("CutNodeOnTransfer", &luaCutNodeOnTransfer),
				luabind::def_lambda("IsWaitingNodeConnected", &luaIsWaitingNodeConnected),
				luabind::def_lambda("CutWaitingNode", &luaCutWaitingNode),
				luabind::def_lambda("SetWaitingNodeUnreachable", &luaSetWaitingNodeUnreachable),
				luabind::def_lambda("SetConnectionDelay", &luaSetConnectionDelay),
				luabind::def_lambda("GetShardChanges", &luaGetShardChanges),
				luabind::def_lambda("GetWorldClosing", &luaGetWorldClosing),
				luabind::def_lambda("SwitchWorldNow", &luaSwitchWorldNow),
				luabind::def_lambda("TradeWith", &luaTradeWith),
				luabind::def_lambda("HasTradeInvite", &luaHasTradeInvite),
				luabind::def_lambda("AcceptTradeInvite", &luaAcceptTradeInvite),
				luabind::def_lambda("OfferMoney", &luaOfferMoney),
				luabind::def_lambda("IsTrading", &luaIsTrading),
				luabind::def_lambda("GetLoadingScreens", &luaGetLoadingScreens),
				luabind::def_lambda("LastShardChangeMs", &luaLastShardChangeMs),
				luabind::def_lambda("ArrivalMaxVigor", &luaArrivalMaxVigor),
				luabind::def_lambda("ArrivalHealth", &luaArrivalHealth),
				luabind::def_lambda("ArrivalMaxHealth", &luaArrivalMaxHealth),
				luabind::def_lambda("OnNextSwitch", &luaOnNextSwitch),
				luabind::def_lambda("SendMail", &luaSendMail),
				luabind::def_lambda("ReleaseSpirit", []() { g_runtime->session->GetRealm().SendReviveRequest(); }),
				luabind::def_lambda("RequestMails", &luaRequestMails),
				luabind::def_lambda("GetMailCount", &luaGetMailCount),
				luabind::def_lambda("TakeMailMoney", &luaTakeMailMoney),
				luabind::def_lambda("AcceptPartyOnTransfer", &luaAcceptPartyOnTransfer),
				luabind::def_lambda("SetNodePort", &luaSetNodePort),
				luabind::def_lambda("LastEnterWorldFailure", &luaLastEnterWorldFailure),
				luabind::def_lambda("TryReconnectImpl", &luaTryReconnect),
				luabind::def_lambda("ReloginImpl", &luaRelogin),
				luabind::def_lambda("PlayCharacterImpl", &luaPlayCharacter),
				luabind::def_lambda("ExpectDisconnect", &luaExpectDisconnect),
				luabind::def_lambda("IsDisconnected", &luaIsDisconnected),
				luabind::def_lambda("LastKickReason", &luaLastKickReason),
				luabind::def_lambda("LastSpellVisualId", &luaLastSpellVisualId),
				luabind::def_lambda("LastSpellVisualTarget", &luaLastSpellVisualTarget),
				luabind::def_lambda("LastSpellVisualEvent", &luaLastSpellVisualEvent),
				luabind::def_lambda("ClearLastSpellVisual", &luaClearLastSpellVisual),
				luabind::def_lambda("SoundSource", &luaSoundSource),
				luabind::def_lambda("DespawnReason", &luaDespawnReason),
				luabind::def_lambda("SpawnReason", &luaSpawnReason),
				luabind::def_lambda("SoundCount", &luaSoundCount),
				luabind::def_lambda("SetCutsceneAutoSkip", &luaSetCutsceneAutoSkip),
				luabind::def_lambda("CutsceneStartCount", &luaCutsceneStartCount),
				luabind::def_lambda("CutsceneEndCount", &luaCutsceneEndCount),
				luabind::def_lambda("LastCutsceneId", &luaLastCutsceneId),
				luabind::def_lambda("LastCutsceneEndReason", &luaLastCutsceneEndReason),
				luabind::def_lambda("CutsceneBegin", &luaCutsceneBegin),
				luabind::def_lambda("CutsceneEnd", &luaCutsceneEnd),
				luabind::def_lambda("ClearHeardSounds", &luaClearHeardSounds),
				luabind::def_lambda("IsSubsystemAvailable", &luaIsSubsystemAvailable),
				luabind::def_lambda("SubsystemStatusCount", &luaSubsystemStatusCount),
				luabind::def_lambda("MyCharacterName", &luaMyCharacterName),
				luabind::def_lambda("CheckCharacterName", &luaCheckCharacterName),
				luabind::def_lambda("CheckedCharacterName", &luaCheckedCharacterName),
				luabind::def_lambda("CharacterNameResult", &luaCharacterNameResult),
				luabind::def_lambda("LastBugReportResult", &luaLastBugReportResult),
				luabind::def_lambda("ClearLastBugReportResult", &luaClearLastBugReportResult),
				luabind::def_lambda("SubmitBugReport", &luaSubmitBugReport),
				luabind::def_lambda("NewestBugReportFile", &luaNewestBugReportFile),
				luabind::def_lambda("LastFriendCommandResult", &luaLastFriendCommandResult),
				luabind::def_lambda("ClearLastFriendCommandResult", &luaClearLastFriendCommandResult),
				luabind::def_lambda("FriendListUpdateCount", &luaFriendListUpdateCount),
				luabind::def_lambda("FriendInvite", &luaFriendInvite),
				luabind::def_lambda("TutorialStateCount", &luaTutorialStateCount),
				luabind::def_lambda("IsTutorialStateKnown", &luaIsTutorialStateKnown),
				luabind::def_lambda("IsTutorialEnabled", &luaIsTutorialEnabled),
				luabind::def_lambda("IsTutorialIntroQuestRewarded", &luaIsTutorialIntroQuestRewarded),
				luabind::def_lambda("IsTutorialLessonDone", &luaIsTutorialLessonDone),
				luabind::def_lambda("CompleteTutorialLesson", &luaCompleteTutorialLesson),
				luabind::def_lambda("SetTutorialEnabled", &luaSetTutorialEnabled),
				luabind::def_lambda("ResetTutorial", &luaResetTutorial),
				luabind::def_lambda("RequestFriendList", &luaRequestFriendList),
				luabind::def_lambda("LastGuildCommandResult", &luaLastGuildCommandResult),
				luabind::def_lambda("ClearLastGuildCommandResult", &luaClearLastGuildCommandResult),
				luabind::def_lambda("GuildInvite", &luaGuildInvite),
				luabind::def_lambda("HasGuildInvitation", &luaHasGuildInvitation),
				luabind::def_lambda("GuildAccept", &luaGuildAccept),
				luabind::def_lambda("GuildLeave", &luaGuildLeave),
				luabind::def_lambda("LoginElsewhereImpl", &luaLoginElsewhere),
				luabind::def_lambda("ReconnectImpl", &luaReconnect),

				// Queries
				luabind::def_lambda("Me", &luaMe),
				luabind::def_lambda("UnitExists", &luaUnitExists),
				luabind::def_lambda("GetHealth", &luaGetHealth),
				luabind::def_lambda("GetMaxHealth", &luaGetMaxHealth),
				luabind::def_lambda("GetAttribute", &luaGetAttribute),
				luabind::def_lambda("GetAttackPower", &luaGetAttackPower),
				luabind::def_lambda("GetAvailableAttributePoints", &luaGetAvailableAttributePoints),
				luabind::def_lambda("GetAssignedAttributePoints", &luaGetAssignedAttributePoints),
				luabind::def_lambda("AddAttributePoint", &luaAddAttributePoint),
				luabind::def_lambda("GetLevel", &luaGetLevel),
				luabind::def_lambda("GetPower", &luaGetPower),
				luabind::def_lambda("GetMaxPower", &luaGetMaxPower),
				luabind::def_lambda("IsAlive", &luaIsAlive),
				luabind::def_lambda("GetRunSpeed", &luaGetRunSpeed),
				luabind::def_lambda("GetVigor", &luaGetVigor),
				luabind::def_lambda("GetMaxVigor", &luaGetMaxVigor),
				luabind::def_lambda("MeleeSwingCount", &luaMeleeSwingCount),
				luabind::def_lambda("OffhandSwingCount", &luaOffhandSwingCount),
				luabind::def_lambda("IsAutoAttacking", &luaIsAutoAttacking),
				luabind::def_lambda("IsChanneling", &luaIsChanneling),
				luabind::def_lambda("ChannelStartCount", &luaChannelStartCount),
				luabind::def_lambda("SpellGoCount", &luaSpellGoCount),
				luabind::def_lambda("IsSpellOnCooldown", &luaIsSpellOnCooldown),
				luabind::def_lambda("GetSpellCooldownRemaining", &luaGetSpellCooldownRemaining),
				luabind::def_lambda("CastStartCount", &luaCastStartCount),
				luabind::def_lambda("LastCastTime", &luaLastCastTime),
				luabind::def_lambda("PeriodicTickCount", &luaPeriodicTickCount),
				luabind::def_lambda("LastPeriodicAmount", &luaLastPeriodicAmount),
				luabind::def_lambda("GetPeriodicCrits", &luaGetPeriodicCrits),
				luabind::def_lambda("GetName", &luaGetName),
				luabind::def_lambda("GetPosX", &luaGetPosX),
				luabind::def_lambda("GetPosY", &luaGetPosY),
				luabind::def_lambda("GetPosZ", &luaGetPosZ),
				luabind::def_lambda("GetDistance", &luaGetDistance),
				luabind::def_lambda("HasAura", &luaHasAura),
				luabind::def_lambda("HasSpell", &luaHasSpell),
				luabind::def_lambda("GetTradeSkill", &luaGetTradeSkill),
				luabind::def_lambda("GetTradeSkillMax", &luaGetTradeSkillMax),
				luabind::def_lambda("GetItemCount", &luaGetItemCount),
				luabind::def_lambda("GetMoney", &luaGetMoney),
				luabind::def_lambda("GetBankBagSlotCount", &luaGetBankBagSlotCount),
				luabind::def_lambda("BuyBankBagSlot", &luaBuyBankBagSlot),
				luabind::def_lambda("GetBagSlotCount", &luaGetBagSlotCount),
				luabind::def_lambda("BuyBagSlot", &luaBuyBagSlot),
				luabind::def_lambda("SetLootToRealmBags", &luaSetLootToRealmBags),
				luabind::def_lambda("IsLootToRealmBags", &luaIsLootToRealmBags),
				luabind::def_lambda("LastBuyBagSlotResult", &luaLastBuyBagSlotResult),
				luabind::def_lambda("GetItemAt", &luaGetItemAt),
				luabind::def_lambda("MoveItem", &luaMoveItem),
				luabind::def_lambda("GetXp", &luaGetXp),
				luabind::def_lambda("GetNextLevelXp", &luaGetNextLevelXp),
				luabind::def_lambda("GetStandState", &luaGetStandState),
				luabind::def_lambda("GetMoodEmote", &luaGetMoodEmote),
				luabind::def_lambda("GetIdlePoseEmote", &luaGetIdlePoseEmote),
				luabind::def_lambda("GetSitPoseEmote", &luaGetSitPoseEmote),
				luabind::def_lambda("GetSleepPoseEmote", &luaGetSleepPoseEmote),
				luabind::def_lambda("LastCastResult", &luaLastCastResult),
				luabind::def_lambda("LastSwingError", &luaLastSwingError),
				luabind::def_lambda("SwingErrorCount", &luaSwingErrorCount),
				luabind::def_lambda("SwingRecoveryCount", &luaSwingRecoveryCount),
				luabind::def_lambda("FindUnitByEntryImpl", &luaFindUnitByEntry),
				luabind::def_lambda("FindUnitByNameImpl", &luaFindUnitByName),
				luabind::def_lambda("GetKnownName", &luaGetKnownName),
				luabind::def_lambda("FindNearestUnitByEntryImpl", &luaFindNearestUnitByEntry),
				luabind::def_lambda("CountUnitsByEntryImpl", &luaCountUnitsByEntry),
				luabind::def_lambda("FindObjectByEntryImpl", &luaFindObjectByEntry),
				luabind::def_lambda("FindNearestObjectByEntryImpl", &luaFindNearestObjectByEntry),
				luabind::def_lambda("GetObjectState", &luaGetObjectState),
				luabind::def_lambda("GetObjectDynamicFlags", &luaGetObjectDynamicFlags),
				luabind::def_lambda("GetUnitFlags", &luaGetUnitFlags),
				luabind::def_lambda("GetOwner", &luaGetOwner),
				luabind::def_lambda("GetTarget", &luaGetTarget),
				luabind::def_lambda("CountUnitsOwnedByImpl", &luaCountUnitsOwnedBy),
				luabind::def_lambda("GetOwnedUnitImpl", &luaGetOwnedUnit),
				luabind::def_lambda("GetPetImpl", &luaGetPet),
				luabind::def_lambda("GetPetName", &luaGetPetName),
				luabind::def_lambda("GetPetEntry", &luaGetPetEntry),
				luabind::def_lambda("PetKnowsSpell", &luaPetKnowsSpell),
				luabind::def_lambda("PetSpellsCount", &luaPetSpellsCount),
				luabind::def_lambda("LastPetResult", &luaLastPetResult),
				luabind::def_lambda("ClearLastPetResult", &luaClearLastPetResult),
				luabind::def_lambda("PetCommandImpl", &luaPetCommand),
				luabind::def_lambda("PetRename", &luaPetRename),
				luabind::def_lambda("LootUnit", &luaLootUnit),
				luabind::def_lambda("TakeLootItem", &luaTakeLootItem),
				luabind::def_lambda("SelectGossipOption", &luaSelectGossipOption),
				luabind::def_lambda("UseItemImpl", &luaUseItem),
				luabind::def_lambda("ReleaseLoot", &luaReleaseLoot),

				// Actions
				luabind::def_lambda("TargetUnit", &luaTargetUnit),
				luabind::def_lambda("AcceptQuestFrom", &luaAcceptQuestFrom),
				luabind::def_lambda("AbandonQuest", &luaAbandonQuest),
				luabind::def_lambda("TurnInQuestAtImpl", &luaTurnInQuestAt),
				luabind::def_lambda("FaceUnit", &luaFaceUnit),
				luabind::def_lambda("CastSpellImpl", &luaCastSpell),
				luabind::def_lambda("CastSpellOnObject", &luaCastSpellOnObject),
				luabind::def_lambda("UseObject", &luaUseObject),
				luabind::def_lambda("CancelCast", &luaCancelCast),
				luabind::def_lambda("StartAttack", &luaStartAttack),
				luabind::def_lambda("StopAttack", &luaStopAttack),
				luabind::def_lambda("MoveToImpl", &luaMoveTo),
				luabind::def_lambda("SetLandingHeight", &luaSetLandingHeight),
				luabind::def_lambda("Jump", &luaJump),
				luabind::def_lambda("OpenGlider", &luaOpenGlider),
				luabind::def_lambda("CloseGlider", &luaCloseGlider),
				luabind::def_lambda("SetGlideDirection", &luaSetGlideDirection),
				luabind::def_lambda("IsGliding", &luaIsGliding),
				luabind::def_lambda("IsFalling", &luaIsFalling),
				luabind::def_lambda("WaitUntilLanded", &luaWaitUntilLanded),
				luabind::def_lambda("SendAreaTrigger", &luaSendAreaTrigger),
				luabind::def_lambda("SendAreaTriggerLeft", &luaSendAreaTriggerLeft),
				luabind::def_lambda("SendChatImpl", &luaSendChat),
				luabind::def_lambda("GetPartyChatCount", []() { return static_cast<uint32>(g_runtime->partyChats.size()); }),
				luabind::def_lambda("GetLastPartyChat", []() { return g_runtime->partyChats.empty() ? std::string() : g_runtime->partyChats.back(); }),
				luabind::def_lambda("GetLastSystemMessage", []() { return g_runtime->systemMessages.empty() ? std::string() : g_runtime->systemMessages.back(); }),
				luabind::def_lambda("GetWhisperCount", []() { return static_cast<uint32>(g_runtime->whispers.size()); }),
				luabind::def_lambda("GetLastWhisper", []() { return g_runtime->whispers.empty() ? std::string() : g_runtime->whispers.back(); }),
				luabind::def_lambda("GetWorldNoticeCount", []() { return static_cast<uint32>(g_runtime->worldNotices.size()); }),
				luabind::def_lambda("GetLastWorldNotice", []() { return g_runtime->worldNotices.empty() ? -1 : static_cast<int32>(g_runtime->worldNotices.back()); }),
				luabind::def_lambda("GetGuildChatCount", []() { return static_cast<uint32>(g_runtime->guildChats.size()); }),
				luabind::def_lambda("GetLastGuildChat", []() { return g_runtime->guildChats.empty() ? std::string() : g_runtime->guildChats.back(); }),
				luabind::def_lambda("GetSayCount", &luaGetSayCount),
				luabind::def_lambda("GetLastSay", &luaGetLastSay),
				luabind::def_lambda("InviteToParty", &luaInviteToParty),
				luabind::def_lambda("AcceptPartyInvitation", &luaAcceptPartyInvitation),
				luabind::def_lambda("LeaveParty", &luaLeaveParty),
				luabind::def_lambda("EquipFromBackpack", &luaEquipFromBackpack),
				luabind::def_lambda("EquipBackpackItemTo", &luaEquipBackpackItemTo),
				luabind::def_lambda("GetBackpackItem", &luaGetBackpackItem),
				luabind::def_lambda("GetBackpackItemCount", &luaGetBackpackItemCount),
				luabind::def_lambda("SplitBackpackItem", &luaSplitBackpackItem),
				luabind::def_lambda("SortInventory", &luaSortInventory),
				luabind::def_lambda("IsInParty", &luaIsInParty),
				luabind::def_lambda("HasPendingPartyInvitation", &luaHasPendingPartyInvitation),
				luabind::def_lambda("GetPartyMemberCount", &luaGetPartyMemberCount),
				luabind::def_lambda("IsPartyMemberOnline", &luaIsPartyMemberOnline),
				luabind::def_lambda("DoEmote", &luaDoEmote),
				luabind::def_lambda("CyclePose", &luaCyclePose),

				// GM commands (grouped into the GM table by the prelude)
				luabind::def_lambda("GM_AddItem", &luaGmAddItem),
				luabind::def_lambda("GM_LearnSpell", &luaGmLearnSpell),
				luabind::def_lambda("GM_LearnEmote", &luaGmLearnEmote),
				luabind::def_lambda("GM_PetAdd", &luaGmPetAdd),
				luabind::def_lambda("GM_PetRemove", &luaGmPetRemove),
				luabind::def_lambda("GM_PetTame", &luaGmPetTame),
				luabind::def_lambda("GM_PetMake", &luaGmPetMake),
				luabind::def_lambda("GM_PlayCutscene", &luaGmPlayCutscene),
				luabind::def_lambda("GM_LevelUp", &luaGmLevelUp),
				luabind::def_lambda("GM_ClassLevelUp", &luaGmClassLevelUp),
				luabind::def_lambda("GM_GiveMoney", &luaGmGiveMoney),
				luabind::def_lambda("GM_CreateMonster", &luaGmCreateMonster),
				luabind::def_lambda("GM_DestroyMonster", &luaGmDestroyMonster),
				luabind::def_lambda("GM_CreateObject", &luaGmCreateObject),
				luabind::def_lambda("GM_CheckLoS", &luaGmCheckLoS),
				luabind::def_lambda("GM_KillTarget", &luaGmKillTarget),
				luabind::def_lambda("GM_Godmode", &luaGmGodmode),
				luabind::def_lambda("GM_Invisible", &luaGmInvisible),
				luabind::def_lambda("GM_SetInstanceVariable", &luaGmSetInstanceVariable),
				luabind::def_lambda("GM_DamageTarget", &luaGmDamageTarget),
				luabind::def_lambda("GM_ResetCooldowns", &luaGmResetCooldowns),
				luabind::def_lambda("GM_Heal", &luaGmHeal),
				luabind::def_lambda("GM_RestorePower", &luaGmRestorePower),
				luabind::def_lambda("GM_WorldPort", &luaGmWorldPort),
				luabind::def_lambda("GM_Summon", &luaGmSummon),
				luabind::def_lambda("GM_GotoPlayer", &luaGmGotoPlayer),
				luabind::def_lambda("GM_Follow", &luaGmFollow),
				luabind::def_lambda("GM_Revive", &luaGmRevive),
				luabind::def_lambda("GM_SetSpeed", &luaGmSetSpeed),
				luabind::def_lambda("GM_SetTimeOfDay", &luaGmSetTimeOfDay),
				luabind::def_lambda("GM_ResetTimeOfDay", &luaGmResetTimeOfDay),
				luabind::def_lambda("GM_ScheduleShutdown", &luaGmScheduleShutdown),
				luabind::def_lambda("GM_CancelShutdown", &luaGmCancelShutdown),
				luabind::def("GM_GetShards", &luaGmGetShards),
				luabind::def_lambda("GM_GotoShard", &luaGmGotoShard),
				luabind::def_lambda("GM_CloseShard", &luaGmCloseShard),
				luabind::def_lambda("GM_DrainShard", &luaGmDrainShard),
				luabind::def("GM_GetNodes", &luaGmGetNodes),
				luabind::def_lambda("GM_RetireNode", &luaGmRetireNode),
				luabind::def_lambda("GM_KeepNode", &luaGmKeepNode),
				luabind::def_lambda("GM_AcceptQuest", &luaGmAcceptQuest),
				luabind::def_lambda("GM_TurnInQuest", &luaGmTurnInQuest),
				luabind::def_lambda("GM_ClearInventory", &luaGmClearInventory),
				luabind::def_lambda("GM_SetSubsystem", &luaGmSetSubsystem),
				luabind::def_lambda("GM_CreateGuild", &luaGmCreateGuild)
			);

			luabind::module(state)[std::move(apiScope)];
		}

		/// Lua-side sugar: optional arguments, the GM table, and nil instead of "" for
		/// find functions. Runs before the scenario script.
		const char* const s_scenarioPrelude = R"LUA(
			-- On Linux os.clock counts the time on the CPU, which hardly passes while a scenario waits.
			function os.clock() error("os.clock is no wall clock on Linux, use GetTimeMs()", 2) end
			function Sleep(ms) SleepImpl(ms or 0) end
			function Assert(cond, msg) AssertImpl(not not cond, msg or "assertion failed") end
			function WaitUntil(fn, timeoutMs, desc) return WaitUntilImpl(fn, timeoutMs or 10000, desc or "condition") end
			function CastSpell(spellId, target) return CastSpellImpl(spellId, target or "") end
			function SendChat(message, channel, target) SendChatImpl(message, channel or "say", target or "") end
			function MoveTo(x, y, z, timeoutMs) return MoveToImpl(x, y, z, timeoutMs or 30000) end
			function LoginElsewhere(timeoutMs) return LoginElsewhereImpl(timeoutMs or 15000) end
			function TryReconnect(timeoutMs) return TryReconnectImpl(timeoutMs or 30000) end
			function Relogin(whileEntering, timeoutMs) return ReloginImpl(whileEntering or false, timeoutMs or 30000) end
			function PlayCharacter(name, timeoutMs) return PlayCharacterImpl(name, timeoutMs or 60000) end
			function Reconnect(timeoutMs) return ReconnectImpl(timeoutMs or 30000) end

			function FindUnitByEntry(entry)
				local guid = FindUnitByEntryImpl(entry)
				if guid == "" then return nil end
				return guid
			end

			function FindNearestUnitByEntry(entry, x, y, z, ignored)
				local guid = FindNearestUnitByEntryImpl(entry, x, y, z, ignored or {})
				if guid == "" then return nil end
				return guid
			end

			function UseItem(itemId, target)
				return UseItemImpl(itemId, target or "")
			end

			function TurnInQuestAt(questGiver, questId, rewardChoice)
				TurnInQuestAtImpl(questGiver, questId, rewardChoice or 0)
			end

			function CountUnitsByEntry(entry, includeDead)
				return CountUnitsByEntryImpl(entry, not includeDead)
			end

			function CountUnitsOwnedBy(owner, entry)
				return CountUnitsOwnedByImpl(owner, entry or 0)
			end

			function GetOwnedUnits(owner, entry)
				local units = {}
				local count = CountUnitsOwnedByImpl(owner, entry or 0)
				for i = 0, count - 1 do
					local guid = GetOwnedUnitImpl(owner, entry or 0, i)
					if guid ~= "" then units[#units + 1] = guid end
				end
				return units
			end

			function GetPet()
				local guid = GetPetImpl()
				if guid == "" then return nil end
				return guid
			end

			-- pet_command: 0 Attack, 1 Follow, 2 Stay, 3 SetStrategy, 4 Dismiss
			function PetAttack(target) PetCommandImpl(0, target, 0) end
			function PetFollow() PetCommandImpl(1, "", 0) end
			function PetStay() PetCommandImpl(2, "", 0) end
			function PetSetStrategy(strategy) PetCommandImpl(3, "", strategy) end
			function PetDismiss() PetCommandImpl(4, "", 0) end

			function FindUnitByName(name)
				local guid = FindUnitByNameImpl(name)
				if guid == "" then return nil end
				return guid
			end

			function FindObjectByEntry(entry)
				local guid = FindObjectByEntryImpl(entry)
				if guid == "" then return nil end
				return guid
			end

			function FindNearestObjectByEntry(entry, x, y, z)
				local guid = FindNearestObjectByEntryImpl(entry, x, y, z)
				if guid == "" then return nil end
				return guid
			end

			GM = {
				AddItem = GM_AddItem,
				LearnSpell = GM_LearnSpell,
				LearnEmote = GM_LearnEmote,
				PetAdd = GM_PetAdd,
				PetRemove = GM_PetRemove,
				PetTame = GM_PetTame,
				PetMake = GM_PetMake,
				PlayCutscene = GM_PlayCutscene,
				LevelUp = GM_LevelUp,
				ClassLevelUp = GM_ClassLevelUp,
				GiveMoney = GM_GiveMoney,
				CreateMonster = GM_CreateMonster,
				DestroyMonster = GM_DestroyMonster,
				CreateObject = function(entry, state) return GM_CreateObject(entry, state or 0) end,
				DestroyObject = GM_DestroyMonster,
				CheckLoS = GM_CheckLoS,
				KillTarget = GM_KillTarget,
				Godmode = GM_Godmode,
				Invisible = GM_Invisible,
				SetInstanceVariable = GM_SetInstanceVariable,
				DamageTarget = GM_DamageTarget,
				ResetCooldowns = GM_ResetCooldowns,
				Heal = GM_Heal,
				RestorePower = GM_RestorePower,
				Worldport = GM_WorldPort,
				Summon = GM_Summon,
				GotoPlayer = GM_GotoPlayer,
				Follow = GM_Follow,
				Revive = GM_Revive,
				SetSpeed = GM_SetSpeed,
				SetTimeOfDay = function(timeText, transitionSeconds) return GM_SetTimeOfDay(timeText, transitionSeconds or 8) end,
				ResetTimeOfDay = function(transitionSeconds) return GM_ResetTimeOfDay(transitionSeconds or 8) end,
				ScheduleShutdown = function(seconds) return GM_ScheduleShutdown(seconds) end,
				CancelShutdown = function() return GM_CancelShutdown() end,
				GetShards = function() return GM_GetShards() end,
				GotoShard = function(id) GM_GotoShard(id) end,
				CloseShard = function(id, seconds) GM_CloseShard(id, seconds) end,
				DrainShard = function(id) GM_DrainShard(id) end,
				GetNodes = function() return GM_GetNodes() end,
				RetireNode = function(name, seconds) GM_RetireNode(name, seconds or 0) end,
				KeepNode = function(name) GM_KeepNode(name) end,
				AcceptQuest = GM_AcceptQuest,
				TurnInQuest = function(questId, rewardChoice) GM_TurnInQuest(questId, rewardChoice or 0) end,
				ClearInventory = GM_ClearInventory,
				SetSubsystem = GM_SetSubsystem,
				CreateGuild = GM_CreateGuild,
			}
		)LUA";

		int luaTraceback(lua_State* state)
		{
			const char* message = lua_tostring(state, 1);
			luaL_traceback(state, state, message, 1);
			return 1;
		}
	}

	bot_exit_code::Type ScenarioEngine::Run(
		BotSession& session,
		const std::string& scriptPath,
		const uint32 timeoutSeconds,
		const std::string& transcriptPath,
		std::vector<std::string> earlyWhispers)
	{
		const std::string scenarioName = std::filesystem::path(scriptPath).stem().string();
		ScenarioTranscript transcript(transcriptPath, scenarioName);

		ScenarioRuntime runtime;
		runtime.session = &session;
		runtime.transcript = &transcript;
		runtime.whispers = std::move(earlyWhispers);
		runtime.deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSeconds);
		g_runtime = &runtime;

		// Combat feedback the server sends unprompted. Without this the only trace a failing swing
		// leaves in a transcript is health that stops dropping, which is indistinguishable from a
		// swing timer that never re-arms -- the two have very different causes.
		BotRealmConnector& realm = session.GetRealm();
		const scoped_connection swingErrorRecorder { realm.AttackSwingError.connect(
			[&transcript, &runtime](const AttackSwingEvent event)
			{
				runtime.lastSwingError = event;
				++runtime.swingErrors;
				transcript.Event("attack_swing_error", { { "reason", attackSwingEventName(event) } });
			}) };
		const scoped_connection swingRecoveredRecorder { realm.AttackSwingRecovered.connect(
			[&transcript, &runtime]()
			{
				++runtime.swingRecoveries;
				// The counterpart of the above: swings are landing again. A scenario that walks
				// out of range and back needs this to tell "the error stopped" from "the error was
				// never cleared and is simply still being repeated".
				transcript.Event("attack_swing_recovered", {});
			}) };
		const scoped_connection nodeSwitchRecorder { realm.NodeSwitched.connect([&runtime]() { runSwitchAction(runtime); }) };
		const scoped_connection mailListRecorder { realm.MailListReceived.connect(
			[&runtime](const std::vector<MailInfo>& mails) { runtime.mails = mails; }) };
		const scoped_connection tradeInviteRecorder { realm.TradeInviteReceived.connect(
			[&runtime](const std::string&, uint64) { runtime.hasTradeInvite = true; }) };
		const scoped_connection tradeOpenedRecorder { realm.TradeOpened.connect(
			[&runtime](const std::string&, uint64) { runtime.hasTradeInvite = false; runtime.isTrading = true; }) };
		const scoped_connection tradeClosedRecorder { realm.TradeClosed.connect(
			[&runtime](uint8) { runtime.isTrading = false; }) };
		const scoped_connection worldNoticeRecorder { realm.WorldNotice.connect(
			[&transcript, &runtime](const uint8 notice)
			{
				runtime.worldNotices.push_back(notice);
				transcript.Event("world_notice", { { "notice", static_cast<uint32>(notice) } });
			}) };
		const scoped_connection attackStartedRecorder { realm.AttackStarted.connect(
			[&transcript](const uint64 attacker, const uint64 victim)
			{
				transcript.Event("attack_started",
					{ { "attacker", guidToString(attacker) }, { "victim", guidToString(victim) } });
			}) };
		const scoped_connection attackStoppedRecorder { realm.AttackStopped.connect(
			[&transcript](const uint64 attacker)
			{
				transcript.Event("attack_stopped", { { "attacker", guidToString(attacker) } });
			}) };
		const scoped_connection attackHitRecorder { realm.AttackHit.connect(
			[&transcript, &runtime, &realm](const uint64 attacker, const uint64 victim,
				const uint32 damage, const uint32 hitInfo, const uint32 victimState)
			{
				// Read live rather than captured: Reconnect() re-selects the character mid-scenario.
				if (attacker == realm.GetSelectedGuid())
				{
					++runtime.meleeSwings[victim];
					if ((hitInfo & hit_info::LeftSwing) != 0)
					{
						++runtime.offhandSwings[victim];
					}
				}

				transcript.Event("attack_hit",
					{ { "attacker", guidToString(attacker) }, { "victim", guidToString(victim) },
					  { "damage", damage }, { "hit_info", hitInfo }, { "victim_state", victimState } });
			}) };

		const scoped_connection spellWentOffRecorder { realm.SpellWentOff.connect(
			[&transcript, &runtime](const uint64 caster, const uint32 spellId)
			{
				++runtime.spellGos[{ caster, spellId }];
				transcript.Event("spell_go", { { "caster", guidToString(caster) }, { "spell_id", spellId } });
			}) };
		const scoped_connection periodicTickRecorder { realm.PeriodicAuraTicked.connect(
			[&transcript, &runtime](const uint64 victim, const uint64 caster, const uint32 spellId, const uint32 auraType, const uint32 amount, const bool crit)
			{
				auto& ticks = runtime.periodicTicks[{ victim, spellId }];
				++ticks.first;
				ticks.second = amount;
				if (crit)
				{
					++runtime.periodicCrits[{ victim, spellId }];
				}
				transcript.Event("periodic_tick",
					{ { "victim", guidToString(victim) }, { "caster", guidToString(caster) }, { "spell_id", spellId },
					  { "aura_type", auraType }, { "amount", amount }, { "crit", crit } });
			}) };
		const scoped_connection unitCastStartedRecorder { realm.UnitCastStarted.connect(
			[&transcript, &runtime](const uint64 caster, const uint32 spellId, const GameTime castTime)
			{
				++runtime.castStarts[caster];
				runtime.lastCastTimes[caster] = castTime;
				transcript.Event("cast_start",
					{ { "caster", guidToString(caster) }, { "spell_id", spellId }, { "cast_time_ms", static_cast<uint32>(castTime) } });
			}) };
		const scoped_connection chatRecorder { realm.ChatMessageReceived.connect(
			[&transcript, &runtime](const BotChatMessage& message)
			{
				if (message.type == ChatType::Whisper)
				{
					runtime.whispers.push_back(message.message);
				}
				else if (message.type == ChatType::Group)
				{
					runtime.partyChats.push_back(message.message);
				}
				else if (message.type == ChatType::Guild)
				{
					runtime.guildChats.push_back(message.message);
				}
				else if (message.type == ChatType::System)
				{
					runtime.systemMessages.push_back(message.message);
				}

				transcript.Event("chat_received",
					{ { "sender", guidToString(message.senderGuid) }, { "chat_type", static_cast<uint32>(message.type) },
					  { "message", message.message } });
			}) };
		const scoped_connection unitChatRecorder { realm.UnitChatReceived.connect(
			[&transcript, &runtime](const BotChatMessage& message)
			{
				if (message.type == ChatType::UnitSay)
				{
					runtime.unitSays[message.senderGuid].push_back(message.message);
				}

				transcript.Event("unit_chat_received",
					{ { "sender", guidToString(message.senderGuid) }, { "chat_type", static_cast<uint32>(message.type) },
					  { "message", message.message } });
			}) };
		const scoped_connection channelStartedRecorder { realm.ChannelStarted.connect(
			[&transcript, &runtime](const uint64 caster, const uint32 spellId, const int32 durationMs)
			{
				++runtime.channelStarts[caster];
				runtime.channeling.insert(caster);
				transcript.Event("channel_start",
					{ { "caster", guidToString(caster) }, { "spell_id", spellId }, { "duration_ms", durationMs } });
			}) };
		const scoped_connection channelUpdatedRecorder { realm.ChannelUpdated.connect(
			[&transcript, &runtime](const uint64 caster, const GameTime remainingMs)
			{
				if (remainingMs == 0)
				{
					runtime.channeling.erase(caster);
				}
				transcript.Event("channel_update",
					{ { "caster", guidToString(caster) }, { "remaining_ms", remainingMs } });
			}) };

		lua_State* state = luaL_newstate();
		luaL_openlibs(state);
		luabind::open(state);
		registerScenarioApi(state);

		bot_exit_code::Type result = bot_exit_code::Success;

		if (luaL_dostring(state, s_scenarioPrelude) != LUA_OK)
		{
			ELOG("Scenario prelude failed: " << lua_tostring(state, -1));
			lua_close(state);
			g_runtime = nullptr;
			return bot_exit_code::SetupFailed;
		}

		ILOG("Running scenario " << scenarioName << " (" << scriptPath << ")");

		lua_pushcfunction(state, luaTraceback);
		const int tracebackIndex = lua_gettop(state);

		if (luaL_loadfile(state, scriptPath.c_str()) != LUA_OK)
		{
			ELOG("Failed to load scenario script: " << lua_tostring(state, -1));
			transcript.ScenarioEnd(bot_exit_code::SetupFailed, "load_failed");
			lua_close(state);
			g_runtime = nullptr;
			return bot_exit_code::SetupFailed;
		}

		if (lua_pcall(state, 0, 0, tracebackIndex) != LUA_OK)
		{
			const char* errorMessage = lua_tostring(state, -1);
			result = runtime.aborted ? runtime.abortCode : bot_exit_code::ScenarioFailed;
			ELOG("Scenario " << scenarioName << " FAILED (exit " << static_cast<int>(result) << "): "
				<< (errorMessage ? errorMessage : "unknown error"));
			transcript.Event("error", { { "message", errorMessage ? errorMessage : "unknown error" } });
		}
		else
		{
			ILOG("Scenario " << scenarioName << " PASSED");
		}

		const char* outcome = (result == bot_exit_code::Success) ? "passed"
			: (result == bot_exit_code::Timeout) ? "timeout"
			: (result == bot_exit_code::Disconnected) ? "disconnected"
			: "failed";
		transcript.ScenarioEnd(result, outcome);

		lua_close(state);
		g_runtime = nullptr;
		return result;
	}
}
