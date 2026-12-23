// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "web_client.h"

#include "cluster_report.h"
#include "database.h"
#include "motd_manager.h"
#include "shard_service.h"
#include "shutdown_manager.h"
#include "time_of_day_manager.h"
#include "web_service.h"
#include "world.h"
#include "world_manager.h"
#include "player.h"
#include "player_manager.h"
#include "game/subsystem.h"
#include "game/shutdown_countdown.h"
#include "base/clock.h"
#include "log/default_log_levels.h"
#include "game/time_of_day.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <charconv>

using json = nlohmann::json;

namespace mmo
{
	namespace
	{
		void SendJsonResponse(web::WebResponse& response, const json& jsonObject)
		{
			const std::string jsonStr = jsonObject.dump();
			response.finishWithContent("application/json", jsonStr.data(), jsonStr.size());
		}

		json TimeOfDayToJson(const TimeOfDayManager& manager)
		{
			const GameTime timeOfDay = manager.GetTimeOfDay();

			json jsonResponse;
			jsonResponse["time"] = FormatTimeOfDay(timeOfDay);
			jsonResponse["timeOfDayMs"] = timeOfDay;
			jsonResponse["systemTime"] = FormatTimeOfDay(manager.GetSystemTimeOfDay());
			jsonResponse["offsetMs"] = manager.GetOffset();
			jsonResponse["overridden"] = manager.IsOverridden();
			return jsonResponse;
		}
	}

	WebClient::WebClient(WebService &webService, std::shared_ptr<Client> connection)
		: web::WebClient(webService, connection)
		, m_service(webService)
	{
		using Type = net::http::IncomingRequest::Type;

		RegisterRoute(Type::Get, "/uptime", [this](const net::http::IncomingRequest&, web::WebResponse& response)
		{
			const GameTime startTime = static_cast<WebService &>(getService()).GetStartTime();
			json jsonResponse;
			jsonResponse["uptime"] = gameTimeToSeconds<unsigned>(GetAsyncTimeMs() - startTime);
			SendJsonResponse(response, jsonResponse);
		});

		RegisterRoute(Type::Get, "/motd", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleGetMotd(req, response);
		});

		RegisterRoute(Type::Get, "/shutdown", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleGetShutdown(req, response);
		});

		RegisterRoute(Type::Post, "/shutdown/cancel", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleCancelShutdown(req, response);
		});

		RegisterRoute(Type::Post, "/shutdown", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleShutdown(req, response);
		});

		RegisterRoute(Type::Post, "/create-world", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleCreateWorld(req, response);
		});

		RegisterRoute(Type::Post, "/motd", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleSetMotd(req, response);
		});

		RegisterRoute(Type::Post, "/subsystem", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleSetSubsystem(req, response);
		});

		RegisterRoute(Type::Get, "/time-of-day", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleGetTimeOfDay(req, response);
		});

		RegisterRoute(Type::Post, "/time-of-day", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleSetTimeOfDay(req, response);
		});

		RegisterRoute(Type::Get, "/cluster", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleGetCluster(req, response);
		});

		RegisterRoute(Type::Get, "/shards", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleGetShards(req, response);
		});

		RegisterRoute(Type::Post, "/shards/drain", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleDrainShard(req, response);
		});

		RegisterRoute(Type::Get, "/nodes", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleGetNodes(req, response);
		});

		RegisterRoute(Type::Post, "/nodes/retire/cancel", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleCancelRetiring(req, response);
		});

		RegisterRoute(Type::Post, "/nodes/retire", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleRetireNode(req, response);
		});

		RegisterRoute(Type::Post, "/shards/close", [this](const net::http::IncomingRequest& req, web::WebResponse& response)
		{
			handleCloseShard(req, response);
		});
	}

	void WebClient::handleRequest(const net::http::IncomingRequest &request,
	                              web::WebResponse &response)
	{
		if (!net::http::authorize(request,
		                          [this](const std::string &name, const std::string &password) -> bool
			{
				(void)name;
				const auto &expectedPassword = static_cast<WebService &>(this->getService()).GetPassword();
				return (expectedPassword == password);
			}))
		{
			respondUnauthorized(response, "MMO Realm");
			return;
		}

		DispatchRoute(request, response);
	}

	void WebClient::handleGetShutdown(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		const ShutdownManager* shutdown = m_service.GetShutdownManager();

		json jsonResponse;
		jsonResponse["pending"] = shutdown && shutdown->IsPending();
		jsonResponse["shuttingDown"] = shutdown && shutdown->IsShuttingDown();
		jsonResponse["remaining"] = shutdown ? shutdown->GetRemainingSeconds() : 0;
		SendJsonResponse(response, jsonResponse);
	}

	void WebClient::handleShutdown(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		ShutdownManager* shutdown = m_service.GetShutdownManager();
		if (!shutdown)
		{
			response.setStatus(net::http::OutgoingAnswer::ServiceUnavailable);

			json jsonResponse;
			jsonResponse["status"] = "UNAVAILABLE";
			jsonResponse["message"] = "Shutdown is not available";
			SendJsonResponse(response, jsonResponse);
			return;
		}

		if (shutdown->IsShuttingDown())
		{
			response.setStatus(net::http::OutgoingAnswer::Conflict);

			json jsonResponse;
			jsonResponse["status"] = "SHUTTING_DOWN";
			jsonResponse["message"] = "The realm is already shutting down";
			SendJsonResponse(response, jsonResponse);
			return;
		}

		uint32 delaySeconds = 0;
		const auto& arguments = request.getPostFormArguments();
		if (const auto it = arguments.find("delay"); it != arguments.end() && !it->second.empty())
		{
			const String& text = it->second;
			const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), delaySeconds);
			if (ec != std::errc() || ptr != text.data() + text.size() || delaySeconds > MaxShutdownDelaySeconds)
			{
				response.setStatus(net::http::OutgoingAnswer::BadRequest);

				json jsonResponse;
				jsonResponse["status"] = "INVALID_PARAMETER";
				jsonResponse["message"] = "delay must be a whole number of seconds between 0 and " + std::to_string(MaxShutdownDelaySeconds);
				SendJsonResponse(response, jsonResponse);
				return;
			}
		}

		ILOG("Realm shutdown scheduled via web API in " << delaySeconds << " seconds");
		shutdown->Schedule(delaySeconds);

		json jsonResponse;
		jsonResponse["status"] = "SUCCESS";
		jsonResponse["delay"] = delaySeconds;
		SendJsonResponse(response, jsonResponse);
	}

	void WebClient::handleCancelShutdown(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		ShutdownManager* shutdown = m_service.GetShutdownManager();
		if (shutdown && shutdown->IsShuttingDown())
		{
			response.setStatus(net::http::OutgoingAnswer::Conflict);

			json jsonResponse;
			jsonResponse["status"] = "SHUTTING_DOWN";
			jsonResponse["message"] = "The realm is already shutting down";
			SendJsonResponse(response, jsonResponse);
			return;
		}

		if (!shutdown || !shutdown->Cancel())
		{
			response.setStatus(net::http::OutgoingAnswer::Conflict);

			json jsonResponse;
			jsonResponse["status"] = "NOT_PENDING";
			jsonResponse["message"] = "No shutdown is pending";
			SendJsonResponse(response, jsonResponse);
			return;
		}

		ILOG("Realm shutdown cancelled via web API");

		json jsonResponse;
		jsonResponse["status"] = "SUCCESS";
		SendJsonResponse(response, jsonResponse);
	}

	std::pair<BigNumber, BigNumber> calculateSV(String& id, String& password)
	{
		std::transform(id.begin(), id.end(), id.begin(), ::toupper);
		std::transform(password.begin(), password.end(), password.begin(), ::toupper);

		// Calculate auth hash
		const std::string authString = id + ":" + password;
		const SHA1Hash authHash = sha1(authString.c_str(), authString.size());

		BigNumber s;
		s.setRand(32 * 8);

		HashGeneratorSha1 gen;

		// Calculate x
		BigNumber x;
		gen.update((const char*)s.asByteArray().data(), s.getNumBytes());
		gen.update((const char*)authHash.data(), authHash.size());
		const SHA1Hash x_hash = gen.finalize();
		x.setBinary(x_hash.data(), x_hash.size());

		// Calculate v
		BigNumber v = constants::srp::g.modExp(x, constants::srp::N);
		return std::make_pair(s, v);
	}
	
	void WebClient::handleCreateWorld(const net::http::IncomingRequest& request, web::WebResponse& response) const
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
		String id = accountIdIt->second;
		String password = accountPassIt->second;
		const auto [s, v] = calculateSV(id, password);

		// Execute
		if (const auto result = m_service.GetDatabase().CreateWorld(id, s.asHexStr(), v.asHexStr()))
		{
			if (*result == WorldCreationResult::WorldNameAlreadyInUse)
			{
				response.setStatus(net::http::OutgoingAnswer::Conflict);
				jsonResponse["status"] = "WORLD_NAME_ALREADY_IN_USE";
				jsonResponse["message"] = "World name already in use";
				SendJsonResponse(response, jsonResponse);
				return;
			}

			if (*result == WorldCreationResult::Success)
			{
				if (ClusterReport* report = m_service.GetClusterReport())
				{
					report->AddRegisteredNode(id);
				}
				SendJsonResponse(response, jsonResponse);
				return;
			}
		}

		response.setStatus(net::http::OutgoingAnswer::InternalServerError);
		jsonResponse["status"] = "INTERNAL_SERVER_ERROR";
		SendJsonResponse(response, jsonResponse);
	}
	
	void WebClient::handleGetMotd(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		const String& motd = m_service.GetMOTDManager().GetMessageOfTheDay();

		json jsonResponse;
		jsonResponse["message"] = motd;
		SendJsonResponse(response, jsonResponse);
	}
	
	void WebClient::handleSetMotd(const net::http::IncomingRequest& request, web::WebResponse& response) const 
	{
		const auto& arguments = request.getPostFormArguments();
		const auto messageIt = arguments.find("message");

		json jsonResponse;

		if (messageIt == arguments.end())
		{
			response.setStatus(net::http::OutgoingAnswer::BadRequest);
			jsonResponse["status"] = "MISSING_PARAMETER";
			jsonResponse["message"] = "Missing parameter 'message'";
			SendJsonResponse(response, jsonResponse);
			return;
		}
		
		try
		{
			// Update the MOTD through the manager
			// Player notifications are now handled via signal/slot
			if (m_service.GetMOTDManager().SetMessageOfTheDay(messageIt->second))
			{
				jsonResponse["status"] = "SUCCESS";
				jsonResponse["message"] = "MOTD updated successfully";
				SendJsonResponse(response, jsonResponse);
			}
			else
			{
				response.setStatus(net::http::OutgoingAnswer::InternalServerError);
				jsonResponse["status"] = "INTERNAL_SERVER_ERROR";
				jsonResponse["message"] = "Failed to update MOTD";
				SendJsonResponse(response, jsonResponse);
			}
		}
		catch (const std::exception& ex)
		{
			ELOG("Failed to update MOTD: " << ex.what());
			response.setStatus(net::http::OutgoingAnswer::InternalServerError);
			jsonResponse["status"] = "INTERNAL_SERVER_ERROR";
			jsonResponse["message"] = "Failed to update MOTD due to an exception";
			SendJsonResponse(response, jsonResponse);
		}
	}

	void WebClient::handleGetTimeOfDay(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		SendJsonResponse(response, TimeOfDayToJson(m_service.GetTimeOfDayManager()));
	}

	void WebClient::handleSetTimeOfDay(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		const auto& arguments = request.getPostFormArguments();
		const auto timeIt = arguments.find("time");
		const auto resetIt = arguments.find("reset");
		const auto transitionIt = arguments.find("transition");

		json jsonResponse;

		const bool reset = resetIt != arguments.end() && (resetIt->second == "1" || resetIt->second == "true");

		GameTime timeOfDay = 0;
		if (!reset)
		{
			if (timeIt == arguments.end() || timeIt->second.empty())
			{
				response.setStatus(net::http::OutgoingAnswer::BadRequest);
				jsonResponse["status"] = "MISSING_PARAMETER";
				jsonResponse["message"] = "Missing parameter 'time' (HH:MM[:SS]) or 'reset=1'";
				SendJsonResponse(response, jsonResponse);
				return;
			}

			if (!ParseTimeOfDay(timeIt->second, timeOfDay))
			{
				response.setStatus(net::http::OutgoingAnswer::BadRequest);
				jsonResponse["status"] = "INVALID_PARAMETER";
				jsonResponse["message"] = "Parameter 'time' must be a 24 hour time of day formatted as HH:MM[:SS]";
				SendJsonResponse(response, jsonResponse);
				return;
			}
		}

		// Transition length in seconds, optional
		uint32 transitionMs = DefaultTimeOfDayTransitionMs;
		if (transitionIt != arguments.end() && !transitionIt->second.empty())
		{
			const std::string& text = transitionIt->second;
			if (text.size() > 2 || !std::all_of(text.begin(), text.end(), [](const char c) { return c >= '0' && c <= '9'; })
				|| std::stoul(text) * 1000 > MaxTimeOfDayTransitionMs)
			{
				response.setStatus(net::http::OutgoingAnswer::BadRequest);
				jsonResponse["status"] = "INVALID_PARAMETER";
				jsonResponse["message"] = "Parameter 'transition' must be a whole number of seconds (0-60)";
				SendJsonResponse(response, jsonResponse);
				return;
			}

			transitionMs = static_cast<uint32>(std::stoul(text)) * 1000;
		}

		TimeOfDayManager& manager = m_service.GetTimeOfDayManager();
		if (reset)
		{
			manager.Reset(transitionMs);
		}
		else
		{
			manager.SetTimeOfDay(timeOfDay, transitionMs);
		}

		jsonResponse = TimeOfDayToJson(manager);
		jsonResponse["status"] = "SUCCESS";
		SendJsonResponse(response, jsonResponse);
	}
	void WebClient::handleSetSubsystem(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		const auto& arguments = request.getPostFormArguments();
		const auto nameIt = arguments.find("name");
		const auto enabledIt = arguments.find("enabled");

		json jsonResponse;
		if (nameIt == arguments.end() || enabledIt == arguments.end())
		{
			response.setStatus(net::http::OutgoingAnswer::BadRequest);
			jsonResponse["status"] = "MISSING_PARAMETER";
			jsonResponse["message"] = "Expected parameters 'name' and 'enabled'";
			SendJsonResponse(response, jsonResponse);
			return;
		}

		game::Subsystem subsystem;
		if (!game::FindSubsystemByName(nameIt->second.c_str(), subsystem))
		{
			response.setStatus(net::http::OutgoingAnswer::BadRequest);
			jsonResponse["status"] = "UNKNOWN_SUBSYSTEM";
			jsonResponse["message"] = "Unknown subsystem '" + nameIt->second + "'";
			SendJsonResponse(response, jsonResponse);
			return;
		}

		WorldManager* worldManager = m_service.GetWorldManager();
		if (!worldManager)
		{
			response.setStatus(net::http::OutgoingAnswer::InternalServerError);
			jsonResponse["status"] = "INTERNAL_SERVER_ERROR";
			jsonResponse["message"] = "World manager not available";
			SendJsonResponse(response, jsonResponse);
			return;
		}

		const bool enabled = enabledIt->second == "1" || enabledIt->second == "true";
		worldManager->SetSubsystemEnabled(subsystem, enabled, m_service.GetPlayerManager());

		jsonResponse["status"] = "SUCCESS";
		jsonResponse["subsystem"] = nameIt->second;
		jsonResponse["enabled"] = enabled;
		SendJsonResponse(response, jsonResponse);
	}

	void WebClient::handleGetCluster(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		ClusterReport* report = m_service.GetClusterReport();
		if (!report)
		{
			response.setStatus(net::http::OutgoingAnswer::ServiceUnavailable);

			json jsonResponse;
			jsonResponse["status"] = "UNAVAILABLE";
			SendJsonResponse(response, jsonResponse);
			return;
		}

		const String& text = report->Get();
		response.finishWithContent("application/json", text.data(), text.size());
	}

	void WebClient::InvalidateClusterReport() const
	{
		if (ClusterReport* report = m_service.GetClusterReport())
		{
			report->Invalidate();
		}
	}

	void WebClient::handleGetShards(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		json jsonResponse;
		jsonResponse["shards"] = json::array();
		jsonResponse["queues"] = json::array();

		if (const ShardService* shards = m_service.GetShardService())
		{
			for (const ShardInfo& shard : shards->GetDirectory().List())
			{
				json entry;
				entry["id"] = shard.id.to_string();
				entry["map"] = shard.mapId;
				entry["node"] = shard.node;
				entry["state"] = GetShardStateName(shard.state);
				entry["players"] = shard.players;
				if (const std::optional<GameTime> remaining = shards->GetShardClosingTime(shard.id))
				{
					entry["closesIn"] = *remaining / constants::OneSecond;
				}
				WorldManager* worlds = m_service.GetWorldManager();
				const std::shared_ptr<World> node = worlds ? worlds->GetWorldById(shard.node) : nullptr;
				entry["direct"] = node && node->IsDirect();
				entry["languages"] = json::object();
				for (const auto& [locale, players] : shard.languages)
				{
					entry["languages"][LocaleCode(locale)] = players;
				}
				jsonResponse["shards"].push_back(std::move(entry));
			}

			for (const auto& [mapId, length] : shards->GetQueues())
			{
				jsonResponse["queues"].push_back({ { "map", mapId }, { "length", length } });
			}
		}

		SendJsonResponse(response, jsonResponse);
	}

	void WebClient::handleDrainShard(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		const auto& arguments = request.getPostFormArguments();
		const auto idIt = arguments.find("id");
		const auto id = idIt != arguments.end() ? InstanceId::from_string(idIt->second) : std::nullopt;

		json jsonResponse;
		ShardService* shards = m_service.GetShardService();
		if (!shards || !id || !shards->Drain(*id))
		{
			response.setStatus(net::http::OutgoingAnswer::NotFound);
			jsonResponse["status"] = "UNKNOWN_SHARD";
			jsonResponse["message"] = "There is no such shard";
			SendJsonResponse(response, jsonResponse);
			return;
		}

		InvalidateClusterReport();

		jsonResponse["status"] = "SUCCESS";
		SendJsonResponse(response, jsonResponse);
	}

	void WebClient::handleCloseShard(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		json jsonResponse;
		ShardService* shards = m_service.GetShardService();
		if (!shards)
		{
			response.setStatus(net::http::OutgoingAnswer::NotFound);
			SendJsonResponse(response, jsonResponse);
			return;
		}

		const auto& arguments = request.getPostFormArguments();
		const auto idIt = arguments.find("id");
		const auto id = idIt != arguments.end() ? InstanceId::from_string(idIt->second) : std::nullopt;

		const std::optional<GameTime> countdown = ReadCountdown(request, response, *shards);
		if (!countdown)
		{
			return;
		}

		const std::optional<ClosingRefusal> refusal = shards->CloseShard(id.value_or(InstanceId{}), *countdown);
		if (refusal)
		{
			const bool isUnknown = refusal->reason == ClosingRefusal::Reason::UnknownShard;
			response.setStatus(isUnknown ? net::http::OutgoingAnswer::NotFound : net::http::OutgoingAnswer::Conflict);
			jsonResponse["status"] = isUnknown ? "UNKNOWN_SHARD" : "NOT_POSSIBLE";
			jsonResponse["message"] = DescribeRefusal(*refusal);
			SendJsonResponse(response, jsonResponse);
			return;
		}

		InvalidateClusterReport();

		jsonResponse["status"] = "SUCCESS";
		jsonResponse["closesIn"] = *countdown / constants::OneSecond;
		SendJsonResponse(response, jsonResponse);
	}

	void WebClient::handleGetNodes(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		json jsonResponse;
		jsonResponse["nodes"] = json::array();

		const ShardService* shards = m_service.GetShardService();
		WorldManager* worlds = m_service.GetWorldManager();
		if (shards && worlds)
		{
			for (const NodeInfo& node : shards->GetDirectory().ListNodes())
			{
				const std::shared_ptr<World> world = worlds->GetWorldById(node.id);
				json entry;
				entry["id"] = node.id;
				entry["name"] = world ? world->GetWorldName() : "";
				entry["state"] = node.isRetiring ? "retiring" : "active";
				entry["players"] = node.players;
				entry["capacity"] = node.playerCapacity;
				entry["shards"] = node.shards;
				entry["dungeons"] = node.instances > node.shards ? node.instances - node.shards : 0;
				entry["dungeonPlayers"] = json::array();
				for (const uint64 characterGuid : node.dungeonPlayers)
				{
					if (const Player* player = m_service.GetPlayerManager().GetPlayerByCharacterGuid(characterGuid))
					{
						entry["dungeonPlayers"].push_back(player->GetCharacterName());
					}
				}
				jsonResponse["nodes"].push_back(std::move(entry));
			}
		}

		SendJsonResponse(response, jsonResponse);
	}

	void WebClient::handleRetireNode(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		json jsonResponse;
		ShardService* shards = m_service.GetShardService();
		if (!shards)
		{
			response.setStatus(net::http::OutgoingAnswer::NotFound);
			SendJsonResponse(response, jsonResponse);
			return;
		}

		const std::optional<GameTime> countdown = ReadCountdown(request, response, *shards);
		if (!countdown)
		{
			return;
		}

		const auto result = shards->RetireNode(FindNodeByName(request), *countdown);
		if (const auto* refusal = std::get_if<RetireRefusal>(&result))
		{
			const bool isUnknown = refusal->reason == RetireRefusal::Reason::UnknownNode;
			response.setStatus(isUnknown ? net::http::OutgoingAnswer::NotFound : net::http::OutgoingAnswer::Conflict);
			jsonResponse["status"] = isUnknown ? "UNKNOWN_NODE" : "NOT_POSSIBLE";
			jsonResponse["message"] = DescribeRefusal(*refusal);
			SendJsonResponse(response, jsonResponse);
			return;
		}

		InvalidateClusterReport();

		const RetirePlan& plan = std::get<RetirePlan>(result);
		jsonResponse["status"] = "SUCCESS";
		jsonResponse["players"] = plan.players;
		jsonResponse["newShards"] = plan.newShards;
		jsonResponse["countdown"] = *countdown / constants::OneSecond;
		SendJsonResponse(response, jsonResponse);
	}

	void WebClient::handleCancelRetiring(const net::http::IncomingRequest& request, web::WebResponse& response) const
	{
		json jsonResponse;
		ShardService* shards = m_service.GetShardService();
		if (!shards || !shards->CancelRetiring(FindNodeByName(request)))
		{
			response.setStatus(net::http::OutgoingAnswer::NotFound);
			jsonResponse["status"] = "NOT_RETIRING";
			jsonResponse["message"] = "No such node is retiring, or it is shutting down already";
			SendJsonResponse(response, jsonResponse);
			return;
		}

		InvalidateClusterReport();

		jsonResponse["status"] = "SUCCESS";
		SendJsonResponse(response, jsonResponse);
	}

	NodeId WebClient::FindNodeByName(const net::http::IncomingRequest& request) const
	{
		const auto& arguments = request.getPostFormArguments();
		const auto name = arguments.find("name");
		const ShardService* shards = m_service.GetShardService();
		WorldManager* worlds = m_service.GetWorldManager();
		if (name == arguments.end() || !shards || !worlds)
		{
			return 0;
		}

		for (const NodeInfo& node : shards->GetDirectory().ListNodes())
		{
			if (const std::shared_ptr<World> world = worlds->GetWorldById(node.id); world && world->GetWorldName() == name->second)
			{
				return node.id;
			}
		}
		return 0;
	}

	std::optional<GameTime> WebClient::ReadCountdown(const net::http::IncomingRequest& request, web::WebResponse& response, const ShardService& shards) const
	{
		const auto& arguments = request.getPostFormArguments();
		const auto it = arguments.find("countdown");
		if (it == arguments.end())
		{
			return shards.GetLimits().closeCountdown;
		}

		uint32 seconds = 0;
		const auto [end, error] = std::from_chars(it->second.data(), it->second.data() + it->second.size(), seconds);
		if (error != std::errc() || end != it->second.data() + it->second.size())
		{
			response.setStatus(net::http::OutgoingAnswer::BadRequest);
			json jsonResponse;
			jsonResponse["status"] = "INVALID_COUNTDOWN";
			jsonResponse["message"] = "The countdown is a number of seconds";
			SendJsonResponse(response, jsonResponse);
			return std::nullopt;
		}
		return constants::OneSecond * seconds;
	}
}
