// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "web_client.h"

#include "cluster_report.h"
#include "database.h"
#include "nodes/node_server.h"
#include "rest_forms.h"
#include "server_login.h"
#include "services/administration/administration_messages.h"
#include "services/directory/directory_messages.h"
#include "services/operations/operations_messages.h"
#include "services/placement/placement_messages.h"
#include "web_service.h"

#include "base/clock.h"
#include "base/localization.h"
#include "game/shard_list.h"
#include "game/shutdown_countdown.h"
#include "game/subsystem.h"
#include "game/time_of_day.h"
#include "log/default_log_levels.h"
#include "proto_data/project.h"

#include "services/gate/gate_messages.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <charconv>
#include <limits>

using json = nlohmann::json;

namespace mmo
{
	// These are no methods: the caller may have hung up, and its WebClient be gone, before a service answers.
	namespace
	{
		using Request = net::http::IncomingRequest;
		using Status = net::http::OutgoingAnswer;
		using Answer = std::shared_ptr<web::PendingAnswer>;

		constexpr Endpoint Operations = Endpoint::Service(ServiceId::Operations);
		constexpr Endpoint Administration = Endpoint::Service(ServiceId::Administration);
		constexpr Endpoint Placement = Endpoint::Service(ServiceId::Placement);

		void SendJsonResponse(web::WebResponse& response, const json& jsonObject)
		{
			const std::string jsonStr = jsonObject.dump();
			response.finishWithContent("application/json", jsonStr.data(), jsonStr.size());
		}

		void sendJson(const Answer& answer, const json& content, const Status::Status status = Status::OK)
		{
			// Names and texts come from players and the database. A broken one must not end the server.
			answer->Send(status, "application/json", content.dump(-1, ' ', false, json::error_handler_t::replace));
		}

		void sendRefusal(const Answer& answer, const Status::Status status, const char* const code, const String& message)
		{
			sendJson(answer, { { "status", code }, { "message", message } }, status);
		}

		void sendUnavailable(const Answer& answer)
		{
			sendRefusal(answer, Status::ServiceUnavailable, "UNAVAILABLE", "The realm did not answer in time");
		}

		/// Asks a service. The handler is only called if it answers.
		template<class T, class Handler>
		void ask(WebService& service, const Endpoint receiver, const T& request, const Answer& answer, Handler handler, const GameTime limit = DefaultRequestLimit)
		{
			service.GetMessageBus().Request(Endpoint::Rest(), receiver, request, [answer, handler = std::move(handler)](const std::optional<typename T::Answer>& result)
			{
				if (!result)
				{
					sendUnavailable(answer);
					return;
				}
				handler(*result);
			}, limit);
		}

		json toJson(const RealmStateKnown& state)
		{
			return {
				{ "time", FormatTimeOfDay(state.timeOfDay) },
				{ "timeOfDayMs", state.timeOfDay },
				{ "systemTime", FormatTimeOfDay(state.systemTimeOfDay) },
				{ "offsetMs", state.offset },
				{ "overridden", state.isTimeOverridden != 0 }
			};
		}

		/// Finds the world node with the given name ('name'), or returns 0.
		NodeId findNode(WebService& service, const Request& request)
		{
			const auto& arguments = request.getPostFormArguments();
			const auto name = arguments.find("name");
			return name != arguments.end() ? service.GetNodes().FindByName(name->second).value_or(0) : 0;
		}

		/// Reads the id of a shard as a text that no shard matches if there is none. An empty one would match any.
		String readShard(const Request& request)
		{
			return ReadShardId(request.getPostFormArguments()).value_or(InstanceId{}).to_string();
		}

		void sendBadCountdown(const Answer& answer)
		{
			sendRefusal(answer, Status::BadRequest, "INVALID_COUNTDOWN", "The countdown is a number of seconds");
		}

		void getMotd(WebService& service, const Request&, const Answer& answer)
		{
			ask(service, Operations, AskRealmState(), answer, [answer](const RealmStateKnown& state) { sendJson(answer, { { "message", state.motd } }); });
		}

		void setMotd(WebService& service, const Request& request, const Answer& answer)
		{
			const auto& arguments = request.getPostFormArguments();
			const auto message = arguments.find("message");
			if (message == arguments.end())
			{
				sendRefusal(answer, Status::BadRequest, "MISSING_PARAMETER", "Missing parameter 'message'");
				return;
			}

			ask(service, Operations, SetMotd{ message->second }, answer, [answer](const MotdStored& result)
			{
				if (result.isStored == 0)
				{
					sendRefusal(answer, Status::InternalServerError, "INTERNAL_SERVER_ERROR", "Failed to update MOTD");
					return;
				}
				sendJson(answer, { { "status", "SUCCESS" }, { "message", "MOTD updated successfully" } });
			});
		}

		void getShutdown(WebService& service, const Request&, const Answer& answer)
		{
			ask(service, Operations, AskRealmState(), answer, [answer](const RealmStateKnown& state)
			{
				sendJson(answer, {
					{ "pending", state.shutdown == ShutdownState::Pending },
					{ "shuttingDown", state.shutdown == ShutdownState::ShuttingDown },
					{ "remaining", state.remainingSeconds }
				});
			});
		}

		void sendShuttingDown(const Answer& answer)
		{
			sendRefusal(answer, Status::Conflict, "SHUTTING_DOWN", "The realm is already shutting down");
		}

		void scheduleShutdown(WebService& service, const Request& request, const Answer& answer)
		{
			uint32 seconds = 0;
			const auto& arguments = request.getPostFormArguments();
			if (const auto it = arguments.find("delay"); it != arguments.end() && !it->second.empty())
			{
				const String& text = it->second;
				const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), seconds);
				if (error != std::errc() || end != text.data() + text.size() || seconds > MaxShutdownDelaySeconds)
				{
					sendRefusal(answer, Status::BadRequest, "INVALID_PARAMETER", "delay must be a whole number of seconds between 0 and " + std::to_string(MaxShutdownDelaySeconds));
					return;
				}
			}

			ask(service, Operations, ScheduleShutdown{ seconds }, answer, [answer, seconds](const ShutdownOrdered& result)
			{
				if (result.isDone == 0)
				{
					sendShuttingDown(answer);
					return;
				}
				ILOG("Realm shutdown scheduled via web API in " << seconds << " seconds");
				sendJson(answer, { { "status", "SUCCESS" }, { "delay", seconds } });
			});
		}

		void cancelShutdown(WebService& service, const Request&, const Answer& answer)
		{
			ask(service, Operations, CancelRealmShutdown(), answer, [answer](const ShutdownOrdered& result)
			{
				if (result.isDone != 0)
				{
					ILOG("Realm shutdown cancelled via web API");
					sendJson(answer, { { "status", "SUCCESS" } });
				}
				else if (result.shutdown == ShutdownState::ShuttingDown)
				{
					sendShuttingDown(answer);
				}
				else
				{
					sendRefusal(answer, Status::Conflict, "NOT_PENDING", "No shutdown is pending");
				}
			});
		}

		void getTimeOfDay(WebService& service, const Request&, const Answer& answer)
		{
			ask(service, Operations, AskRealmState(), answer, [answer](const RealmStateKnown& state) { sendJson(answer, toJson(state)); });
		}

		void setTimeOfDay(WebService& service, const Request& request, const Answer& answer)
		{
			const auto& arguments = request.getPostFormArguments();
			const auto timeIt = arguments.find("time");
			const auto resetIt = arguments.find("reset");
			const auto transitionIt = arguments.find("transition");

			ChangeTimeOfDay change;
			change.isReset = resetIt != arguments.end() && (resetIt->second == "1" || resetIt->second == "true");
			if (change.isReset == 0)
			{
				if (timeIt == arguments.end() || timeIt->second.empty())
				{
					sendRefusal(answer, Status::BadRequest, "MISSING_PARAMETER", "Missing parameter 'time' (HH:MM[:SS]) or 'reset=1'");
					return;
				}
				if (!ParseTimeOfDay(timeIt->second, change.timeOfDay))
				{
					sendRefusal(answer, Status::BadRequest, "INVALID_PARAMETER", "Parameter 'time' must be a 24 hour time of day formatted as HH:MM[:SS]");
					return;
				}
			}

			// Transition length in seconds, optional
			change.transitionMs = DefaultTimeOfDayTransitionMs;
			if (transitionIt != arguments.end() && !transitionIt->second.empty())
			{
				const String& text = transitionIt->second;
				if (text.size() > 2 || !std::all_of(text.begin(), text.end(), [](const char c) { return c >= '0' && c <= '9'; })
					|| std::stoul(text) * 1000 > MaxTimeOfDayTransitionMs)
				{
					sendRefusal(answer, Status::BadRequest, "INVALID_PARAMETER", "Parameter 'transition' must be a whole number of seconds (0-60)");
					return;
				}
				change.transitionMs = static_cast<uint32>(std::stoul(text)) * 1000;
			}

			ask(service, Operations, change, answer, [answer](const RealmStateKnown& state)
			{
				json content = toJson(state);
				content["status"] = "SUCCESS";
				sendJson(answer, content);
			});
		}

		void setSubsystem(WebService& service, const Request& request, const Answer& answer)
		{
			const auto& arguments = request.getPostFormArguments();
			const auto nameIt = arguments.find("name");
			const auto enabledIt = arguments.find("enabled");
			if (nameIt == arguments.end() || enabledIt == arguments.end())
			{
				sendRefusal(answer, Status::BadRequest, "MISSING_PARAMETER", "Expected parameters 'name' and 'enabled'");
				return;
			}

			const String name = nameIt->second;
			const auto sendUnknown = [answer, name]() { sendRefusal(answer, Status::BadRequest, "UNKNOWN_SUBSYSTEM", "Unknown subsystem '" + name + "'"); };
			game::Subsystem subsystem;
			if (!game::FindSubsystemByName(name.c_str(), subsystem))
			{
				sendUnknown();
				return;
			}

			const bool isEnabled = enabledIt->second == "1" || enabledIt->second == "true";
			ask(service, Operations, SwitchSubsystem{ static_cast<uint8>(subsystem), isEnabled }, answer, [answer, name, isEnabled, sendUnknown](const SubsystemSwitchedDone& result)
			{
				if (result.isKnown == 0)
				{
					sendUnknown();
					return;
				}
				sendJson(answer, { { "status", "SUCCESS" }, { "subsystem", name }, { "enabled", isEnabled } });
			});
		}

		void getCluster(WebService& service, const Request&, const Answer& answer)
		{
			service.GetClusterReport().Get([answer](const String* const report)
			{
				if (!report)
				{
					sendUnavailable(answer);
					return;
				}
				answer->Send(Status::OK, "application/json", *report);
			});
		}

		void getShards(WebService& service, const Request&, const Answer& answer)
		{
			ask(service, Placement, DescribeCluster(), answer, [&service, answer](const ClusterDescription& cluster)
			{
				json content = { { "shards", json::array() }, { "queues", json::array() } };
				for (const DescribedShard& shard : cluster.shards)
				{
					const std::optional<NodeServer::Description> node = service.GetNodes().Find(shard.node);
					json entry = {
						{ "id", shard.id.to_string() },
						{ "map", shard.map },
						{ "node", shard.node },
						{ "state", GetShardStateName(static_cast<ShardState>(shard.state)) },
						{ "players", shard.players },
						{ "direct", node && node->isDirect },
						{ "languages", json::object() }
					};
					if (shard.isClosing != 0)
					{
						entry["closesIn"] = shard.closesIn;
					}
					for (const auto& [locale, players] : shard.languages)
					{
						entry["languages"][LocaleCode(static_cast<LocaleIndex>(locale))] = players;
					}
					content["shards"].push_back(std::move(entry));
				}
				for (const auto& [map, length] : cluster.queues)
				{
					content["queues"].push_back({ { "map", map }, { "length", length } });
				}
				sendJson(answer, content);
			});
		}

		void drainShard(WebService& service, const Request& request, const Answer& answer)
		{
			ask(service, Placement, DrainShard{ readShard(request) }, answer, [&service, answer](const OrderResult& result)
			{
				if (result.isDone == 0)
				{
					sendRefusal(answer, Status::NotFound, "UNKNOWN_SHARD", "There is no such shard");
					return;
				}
				service.GetClusterReport().Invalidate();
				sendJson(answer, { { "status", "SUCCESS" } });
			});
		}

		void closeShard(WebService& service, const Request& request, const Answer& answer)
		{
			const std::optional<uint32> countdown = ReadCountdown(request.getPostFormArguments());
			if (!countdown)
			{
				sendBadCountdown(answer);
				return;
			}

			ask(service, Placement, CloseShard{ readShard(request), *countdown }, answer, [&service, answer](const OrderResult& result)
			{
				if (result.isDone == 0)
				{
					sendRefusal(answer, result.isUnknown != 0 ? Status::NotFound : Status::Conflict, result.isUnknown != 0 ? "UNKNOWN_SHARD" : "NOT_POSSIBLE", result.refusal);
					return;
				}
				service.GetClusterReport().Invalidate();
				sendJson(answer, { { "status", "SUCCESS" }, { "closesIn", result.seconds } });
			});
		}

		void sendNodes(WebService& service, const ClusterDescription& cluster, const std::vector<String>& names, const Answer& answer)
		{
			json content = { { "nodes", json::array() } };
			auto name = names.begin();
			for (const DescribedNode& node : cluster.nodes)
			{
				const std::optional<NodeServer::Description> description = service.GetNodes().Find(node.id);
				json players = json::array();
				for (size_t i = 0; i < node.dungeonPlayers.size() && name != names.end(); ++i, ++name)
				{
					if (!name->empty())
					{
						players.push_back(*name);
					}
				}
				content["nodes"].push_back({
					{ "id", node.id },
					{ "name", description ? description->name : String() },
					{ "state", node.isRetiring != 0 ? "retiring" : "active" },
					{ "players", node.players },
					{ "capacity", node.capacity },
					{ "shards", node.shards },
					{ "dungeons", node.instances > node.shards ? node.instances - node.shards : 0 },
					{ "dungeonPlayers", std::move(players) }
				});
			}
			sendJson(answer, content);
		}

		void getNodes(WebService& service, const Request&, const Answer& answer)
		{
			ask(service, Placement, DescribeCluster(), answer, [&service, answer](const ClusterDescription& cluster)
			{
				NameCharacters inDungeons;
				for (const DescribedNode& node : cluster.nodes)
				{
					inDungeons.characters.insert(inDungeons.characters.end(), node.dungeonPlayers.begin(), node.dungeonPlayers.end());
				}
				if (inDungeons.characters.empty())
				{
					sendNodes(service, cluster, {}, answer);
					return;
				}
				ask(service, Endpoint::Service(ServiceId::Directory), inDungeons, answer, [&service, answer, cluster](const CharactersNamed& result)
				{
					sendNodes(service, cluster, result.names, answer);
				});
			});
		}

		void getWorkers(WebService& service, const Request&, const Answer& answer)
		{
			ask(service, Endpoint::Service(ServiceId::Gate), ListWorkers(), answer, [answer](const WorkerList& list) { sendJson(answer, DescribeWorkers(list)); });
		}

		/// Drains the worker with the number in 'worker', or has it take players again.
		template <class Order>
		void orderWorker(WebService& service, const Request& request, const Answer& answer)
		{
			const uint64 number = ReadId(request.getPostFormArguments(), "worker").value_or(0);
			const auto worker = static_cast<WorkerId>(number <= std::numeric_limits<WorkerId>::max() ? number : 0);
			ask(service, Endpoint::Service(ServiceId::Gate), Order{ worker }, answer, [answer](const WorkerOrderResult& result)
			{
				switch (result.result)
				{
				case WorkerOrderResult::Done:
					sendJson(answer, { { "status", "SUCCESS" } });
					break;
				case WorkerOrderResult::OwnProcess:
					sendRefusal(answer, Status::Conflict, "NOT_POSSIBLE", "The realm is one process, there is no other worker for its players");
					break;
				default:
					sendRefusal(answer, Status::NotFound, "UNKNOWN_WORKER", "There is no such worker");
					break;
				}
			});
		}

		void retireNode(WebService& service, const Request& request, const Answer& answer)
		{
			const std::optional<uint32> countdown = ReadCountdown(request.getPostFormArguments());
			if (!countdown)
			{
				sendBadCountdown(answer);
				return;
			}

			ask(service, Placement, RetireNode{ findNode(service, request), *countdown }, answer, [&service, answer](const OrderResult& result)
			{
				if (result.isDone == 0)
				{
					sendRefusal(answer, result.isUnknown != 0 ? Status::NotFound : Status::Conflict, result.isUnknown != 0 ? "UNKNOWN_NODE" : "NOT_POSSIBLE", result.refusal);
					return;
				}
				service.GetClusterReport().Invalidate();
				sendJson(answer, { { "status", "SUCCESS" }, { "players", result.players }, { "newShards", result.newShards }, { "countdown", result.seconds } });
			});
		}

		void cancelRetiring(WebService& service, const Request& request, const Answer& answer)
		{
			ask(service, Placement, KeepNode{ findNode(service, request) }, answer, [&service, answer](const OrderResult& result)
			{
				if (result.isDone == 0)
				{
					sendRefusal(answer, Status::NotFound, "NOT_RETIRING", "No such node is retiring, or it is shutting down already");
					return;
				}
				service.GetClusterReport().Invalidate();
				sendJson(answer, { { "status", "SUCCESS" } });
			});
		}

		/// Creates the login of another server from the name ('id') and the password in the request.
		/// @param nameInUse,message The answer if there is one with this name.
		/// @param create Stores it. Returns whether it is new, or nothing if that failed.
		void createLogin(const net::http::IncomingRequest& request, web::WebResponse& response, const char* const nameInUse, const char* const message,
			const std::function<std::optional<bool>(const String& name, const String& s, const String& v)>& create)
		{
			const auto& arguments = request.getPostFormArguments();
			const auto accountIdIt = arguments.find("id");
			const auto accountPassIt = arguments.find("password");

			json jsonResponse;

			if (accountIdIt == arguments.end() || accountIdIt->second.empty())
			{
				response.setStatus(net::http::OutgoingAnswer::BadRequest);
				jsonResponse["status"] = "MISSING_PARAMETER";
				jsonResponse["message"] = "Missing parameter 'id'";
				SendJsonResponse(response, jsonResponse);
				return;
			}

			if (accountPassIt == arguments.end() || accountPassIt->second.empty())
			{
				response.setStatus(net::http::OutgoingAnswer::BadRequest);
				jsonResponse["status"] = "MISSING_PARAMETER";
				jsonResponse["message"] = "Missing parameter 'password'";
				SendJsonResponse(response, jsonResponse);
				return;
			}

			// Generate salt and verifier data
			const auto [name, s, v] = MakeServerLogin(accountIdIt->second, accountPassIt->second);

			// Execute
			if (const std::optional<bool> isNew = create(name, s, v))
			{
				if (!*isNew)
				{
					response.setStatus(net::http::OutgoingAnswer::Conflict);
					jsonResponse["status"] = nameInUse;
					jsonResponse["message"] = message;
				}
				SendJsonResponse(response, jsonResponse);
				return;
			}

			response.setStatus(net::http::OutgoingAnswer::InternalServerError);
			jsonResponse["status"] = "INTERNAL_SERVER_ERROR";
			SendJsonResponse(response, jsonResponse);
		}

		void createWorld(WebService& service, const net::http::IncomingRequest& request, web::WebResponse& response)
		{
			createLogin(request, response, "WORLD_NAME_ALREADY_IN_USE", "World name already in use",
				[&service](const String& name, const String& s, const String& v) -> std::optional<bool>
				{
					const std::optional<WorldCreationResult> result = service.GetDatabase().CreateWorld(name, s, v);
					if (result == WorldCreationResult::Success)
					{
						service.GetClusterReport().AddRegisteredNode(name);
					}
					return result ? std::optional(*result == WorldCreationResult::Success) : std::nullopt;
				});
		}

		void createWorker(WebService& service, const net::http::IncomingRequest& request, web::WebResponse& response)
		{
			createLogin(request, response, "WORKER_NAME_ALREADY_IN_USE", "Worker name already in use",
				[&service](const String& name, const String& s, const String& v) -> std::optional<bool>
				{
					const std::optional<WorkerCreationResult> result = service.GetDatabase().CreateWorker(name, s, v);
					return result ? std::optional(*result == WorkerCreationResult::Success) : std::nullopt;
				});
		}

		/// Runs what needs the database. If that fails, the answer is an internal error.
		/// @returns false if it failed.
		bool useDatabase(const Answer& answer, const std::function<void()>& use)
		{
			try
			{
				use();
				return true;
			}
			catch (const std::exception& error)
			{
				ELOG("A request to the REST API failed: " << error.what());
				sendRefusal(answer, Status::InternalServerError, "INTERNAL_SERVER_ERROR", "The database did not do it");
				return false;
			}
		}

		void sendUnknownWorld(const Answer& answer)
		{
			sendRefusal(answer, Status::NotFound, "WORLD_NOT_FOUND", "There is no world node with this id");
		}

		/// Reads the id of a registered world node or a character ('id'). Without one, the request is refused.
		std::optional<uint64> requireId(const Request& request, const Answer& answer)
		{
			const std::optional<uint64> id = ReadId(request.getPostFormArguments(), "id");
			if (!id)
			{
				sendRefusal(answer, Status::BadRequest, "MISSING_PARAMETER", "Missing or invalid parameter 'id'");
			}
			return id;
		}

		uint32 getPlayers(const NodeList& nodes, const std::optional<NodeId> node)
		{
			const auto listed = std::ranges::find_if(nodes.nodes, [node](const ListedNode& entry) { return entry.id == node; });
			return listed != nodes.nodes.end() ? listed->players : 0;
		}

		void getWorlds(WebService& service, const Request&, const Answer& answer)
		{
			ask(service, Placement, ListNodes(), answer, [&service, answer](const NodeList& nodes)
			{
				const auto worlds = service.GetDatabase().ListWorlds();
				if (!worlds)
				{
					sendRefusal(answer, Status::InternalServerError, "INTERNAL_SERVER_ERROR", "The world nodes could not be read");
					return;
				}

				json list = json::array();
				for (const WorldListEntry& entry : *worlds)
				{
					const std::optional<NodeId> node = service.GetNodes().FindRegistered(entry.id);
					list.push_back({
						{ "id", entry.id },
						{ "name", entry.name },
						{ "lastLogin", entry.lastLogin },
						{ "lastIp", entry.lastIp },
						{ "lastBuild", entry.lastBuild },
						{ "connected", node.has_value() },
						{ "players", getPlayers(nodes, node) }
					});
				}
				sendJson(answer, { { "worlds", list } });
			});
		}

		void deleteWorld(WebService& service, const Request& request, const Answer& answer)
		{
			const std::optional<uint64> id = requireId(request, answer);
			if (!id)
			{
				return;
			}

			const auto& arguments = request.getPostFormArguments();
			const auto force = arguments.find("force");
			ask(service, Placement, ListNodes(), answer, [&service, answer, id = *id, isForced = force != arguments.end() && force->second == "1"](const NodeList& nodes)
			{
				const std::optional<NodeId> node = service.GetNodes().FindRegistered(id);
				if (const uint32 players = getPlayers(nodes, node); players > 0 && !isForced)
				{
					sendJson(answer, { { "status", "NODE_HAS_PLAYERS" }, { "message", "Players are on this world node" }, { "players", players } }, Status::Conflict);
					return;
				}

				useDatabase(answer, [&]()
				{
					const std::vector<WorldListEntry> before = service.GetDatabase().ListWorlds().value_or(std::vector<WorldListEntry>());
					if (!service.GetDatabase().DeleteWorld(id))
					{
						sendUnknownWorld(answer);
						return;
					}

					// Old rows can share a name.
					const auto deleted = std::ranges::find(before, id, &WorldListEntry::id);
					if (deleted != before.end() && std::ranges::count(before, deleted->name, &WorldListEntry::name) == 1)
					{
						service.GetClusterReport().RemoveRegisteredNode(deleted->name);
					}
					if (node)
					{
						service.GetNodes().Remove(*node);
					}
					sendJson(answer, { { "status", "SUCCESS" } });
				});
			});
		}

		void setWorldPassword(WebService& service, const Request& request, const Answer& answer)
		{
			const std::optional<uint64> id = requireId(request, answer);
			if (!id)
			{
				return;
			}

			const auto& arguments = request.getPostFormArguments();
			const auto password = arguments.find("password");
			if (password == arguments.end() || password->second.empty())
			{
				sendRefusal(answer, Status::BadRequest, "MISSING_PARAMETER", "Missing parameter 'password'");
				return;
			}

			useDatabase(answer, [&]()
			{
				const auto worlds = service.GetDatabase().ListWorlds();
				if (!worlds)
				{
					sendRefusal(answer, Status::InternalServerError, "INTERNAL_SERVER_ERROR", "The world nodes could not be read");
					return;
				}

				// The name is part of what the verifier is made of.
				const auto world = std::ranges::find(*worlds, *id, &WorldListEntry::id);
				if (world == worlds->end())
				{
					sendUnknownWorld(answer);
					return;
				}

				const ServerLogin login = MakeServerLogin(world->name, password->second);
				if (!service.GetDatabase().SetWorldPassword(*id, login.s, login.v))
				{
					sendUnknownWorld(answer);
					return;
				}
				sendJson(answer, { { "status", "SUCCESS" } });
			});
		}

		/// Reads which characters are wanted from the query of the request.
		/// @returns nothing if there is something wrong with it.
		std::optional<CharacterQuery> readCharacterQuery(const Request& request)
		{
			const auto& arguments = request.getPathArguments();
			const auto get = [&arguments](const char* const name)
			{
				const auto it = arguments.find(name);
				return it != arguments.end() ? it->second : String();
			};

			CharacterQuery query;
			const String state = get("state");
			if (!state.empty() && state != "active" && state != "deleted")
			{
				return std::nullopt;
			}
			query.isDeleted = state == "deleted";
			query.namePrefix = get("name");

			if (!get("account").empty())
			{
				const std::optional<uint64> account = ReadId(arguments, "account");
				if (!account)
				{
					return std::nullopt;
				}
				query.account = *account;
			}

			// The first page has the number 1.
			if (!get("page").empty())
			{
				const std::optional<uint64> page = ReadId(arguments, "page");
				if (!page || *page > std::numeric_limits<uint32>::max())
				{
					return std::nullopt;
				}
				query.page = static_cast<uint32>(*page - 1);
			}
			return query;
		}

		template<class Manager>
		String getEntryName(const Manager& manager, const uint32 id)
		{
			const auto* const entry = manager.getById(id);
			return entry ? entry->name() : String();
		}

		void getCharacters(WebService& service, const Request& request, const Answer& answer)
		{
			const std::optional<CharacterQuery> query = readCharacterQuery(request);
			if (!query)
			{
				sendRefusal(answer, Status::BadRequest, "INVALID_PARAMETER", "Invalid parameter 'state', 'account' or 'page'");
				return;
			}

			CharacterPage page;
			if (!useDatabase(answer, [&]() { page = service.GetDatabase().ListCharacters(*query); }))
			{
				return;
			}

			NameCharacters online;
			for (const ListedCharacter& character : page.characters)
			{
				online.characters.push_back(character.id);
			}
			ask(service, Endpoint::Service(ServiceId::Directory), online, answer, [&service, answer, page](const CharactersNamed& named)
			{
				const proto::Project& project = service.GetProject();
				json list = json::array();
				for (size_t i = 0; i < page.characters.size(); ++i)
				{
					const ListedCharacter& character = page.characters[i];
					list.push_back({
						{ "id", character.id },
						{ "name", character.name },
						{ "account", character.account },
						{ "level", character.level },
						{ "race", getEntryName(project.races, character.raceId) },
						{ "class", getEntryName(project.classes, character.classId) },
						{ "map", getEntryName(project.maps, character.mapId) },
						{ "online", i < named.names.size() && !named.names[i].empty() },
						{ "deletedAt", character.deletedAt.empty() ? json(nullptr) : json(character.deletedAt) },
						{ "leadsGuild", character.leadsGuild }
					});
				}
				sendJson(answer, { { "characters", list }, { "total", page.total }, { "pageSize", CharacterPage::Size } });
			});
		}

		/// Asks how far the realm is with removing deleted accounts, or orders to start again.
		template<class T>
		void handleAccountDeletions(WebService& service, const Request&, const Answer& answer)
		{
			ask(service, Administration, T(), answer, [answer](const AccountDeletionsKnown& known)
			{
				const char* const states[] = { "ok", "working", "blocked" };
				sendJson(answer, { { "state", states[static_cast<uint8>(known.state)] } });
			});
		}

		void sendChangeResult(const Answer& answer, const CharacterChangeResult result)
		{
			switch (result)
			{
			case CharacterChangeResult::Done:
				sendJson(answer, { { "status", "SUCCESS" } });
				return;
			case CharacterChangeResult::NotFound:
				sendRefusal(answer, Status::NotFound, "CHARACTER_NOT_FOUND", "There is no character with this id");
				return;
			case CharacterChangeResult::InvalidName:
				sendRefusal(answer, Status::BadRequest, "INVALID_NAME", "A name has 3 to 12 letters");
				return;
			case CharacterChangeResult::NameInUse:
				sendRefusal(answer, Status::Conflict, "NAME_IN_USE", "Another character has this name");
				return;
			case CharacterChangeResult::Busy:
				sendRefusal(answer, Status::Conflict, "CHARACTER_BUSY", "The character did not become free in time. Nothing was changed");
				return;
			case CharacterChangeResult::NotDeleted:
				sendRefusal(answer, Status::Conflict, "NOT_DELETED", "The character is not deleted");
				return;
			case CharacterChangeResult::AlreadyDeleted:
				sendRefusal(answer, Status::Conflict, "ALREADY_DELETED", "The character is deleted");
				return;
			default:
				sendRefusal(answer, Status::InternalServerError, "INTERNAL_SERVER_ERROR", "The character could not be changed");
				return;
			}
		}

		template<CharacterAction Action>
		void changeCharacter(WebService& service, const Request& request, const Answer& answer)
		{
			const std::optional<uint64> id = requireId(request, answer);
			if (!id)
			{
				return;
			}

			// The bus writes the length of a name in one byte.
			const auto& arguments = request.getPostFormArguments();
			const auto name = arguments.find("name");
			if (name != arguments.end() && name->second.size() > std::numeric_limits<uint8>::max())
			{
				sendChangeResult(answer, CharacterChangeResult::InvalidName);
				return;
			}

			const std::vector<WorkerId> workers = service.GetMessageBus().GetWorkers();
			if (workers.empty())
			{
				sendUnavailable(answer);
				return;
			}
			ask(service, Endpoint::Worker(workers.front()), ChangeCharacter{ Action, *id, name != arguments.end() ? name->second : String() }, answer,
				[answer](const CharacterChanged& changed) { sendChangeResult(answer, changed.result); }, CharacterChangeLimit);
		}
	}

	WebClient::WebClient(WebService& webService, std::shared_ptr<Client> connection)
		: web::WebClient(webService, std::move(connection))
		, m_service(webService)
	{
		using Type = Request::Type;

		RegisterRoute(Type::Get, "/uptime", [this](const Request&, web::WebResponse& response)
		{
			SendJsonResponse(response, { { "uptime", gameTimeToSeconds<unsigned>(GetAsyncTimeMs() - m_service.GetStartTime()) } });
		});
		RegisterRoute(Type::Post, "/create-world", [this](const Request& request, web::WebResponse& response) { createWorld(m_service, request, response); });
		RegisterRoute(Type::Post, "/create-worker", [this](const Request& request, web::WebResponse& response) { createWorker(m_service, request, response); });

		using Handler = void (*)(WebService&, const Request&, const Answer&);
		const auto route = [this](const Type type, const char* const path, const Handler handler)
		{
			RegisterDeferredRoute(type, path, [&service = m_service, handler](const Request& request, const Answer& answer) { handler(service, request, answer); });
		};
		route(Type::Get, "/motd", getMotd);
		route(Type::Post, "/motd", setMotd);
		route(Type::Get, "/shutdown", getShutdown);
		route(Type::Post, "/shutdown", scheduleShutdown);
		route(Type::Post, "/shutdown/cancel", cancelShutdown);
		route(Type::Post, "/subsystem", setSubsystem);
		route(Type::Get, "/time-of-day", getTimeOfDay);
		route(Type::Post, "/time-of-day", setTimeOfDay);
		route(Type::Get, "/cluster", getCluster);
		route(Type::Get, "/shards", getShards);
		route(Type::Post, "/shards/drain", drainShard);
		route(Type::Post, "/shards/close", closeShard);
		route(Type::Get, "/workers", getWorkers);
		route(Type::Post, "/worker/drain", orderWorker<DrainWorker>);
		route(Type::Post, "/worker/keep", orderWorker<KeepWorker>);
		route(Type::Get, "/nodes", getNodes);
		route(Type::Post, "/nodes/retire", retireNode);
		route(Type::Post, "/nodes/retire/cancel", cancelRetiring);
		route(Type::Get, "/worlds", getWorlds);
		route(Type::Post, "/delete-world", deleteWorld);
		route(Type::Post, "/world-password", setWorldPassword);
		route(Type::Get, "/account-deletions", handleAccountDeletions<AskAccountDeletions>);
		route(Type::Post, "/account-deletions/restart", handleAccountDeletions<RestartAccountDeletions>);
		route(Type::Get, "/characters", getCharacters);
		route(Type::Post, "/delete-character", changeCharacter<CharacterAction::Delete>);
		route(Type::Post, "/restore-character", changeCharacter<CharacterAction::Restore>);
		route(Type::Post, "/rename-character", changeCharacter<CharacterAction::Rename>);
		route(Type::Post, "/purge-character", changeCharacter<CharacterAction::Purge>);
	}

	void WebClient::handleRequest(const net::http::IncomingRequest& request, web::WebResponse& response)
	{
		if (!net::http::authorize(request, [this](const std::string&, const std::string& password) { return password == m_service.GetPassword(); }))
		{
			respondUnauthorized(response, "MMO Realm");
			return;
		}

		DispatchRoute(request, response);
	}
}
