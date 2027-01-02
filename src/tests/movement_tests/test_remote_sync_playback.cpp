// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "test_helpers/test_scene.h"
#include "test_helpers/test_net_client.h"
#include "test_helpers/test_game_unit.h"
#include "test_helpers/triangle_collidable.h"
#include "client_data/project.h"
#include "game/movement_info.h"
#include "game/movement_type.h"
#include "math/capsule.h"
#include "math/quaternion.h"
#include "math/vector3.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <random>
#include <vector>

// ---------------------------------------------------------------------------
// What an observer sees of another player, from end to end: the owner runs the real movement
// simulation and sends packets like the client does (on every change and every 500 ms). They
// travel with a varying latency to an observer whose frame rate can be as bad as it gets. The
// copy must stay on the ground and on the way the owner took, and move evenly, whatever the
// frame rate. Showing it a moment later is fine.
// ---------------------------------------------------------------------------

namespace mmo
{
	namespace
	{
		constexpr float kRadius = 0.25f;
		constexpr float kLineHalfHeight = 0.65f;
		constexpr float kRunSpeed = 7.0f;
		constexpr float kTurnSpeed = 3.14f;
		constexpr int kStepMs = 10;

		void addQuad(TriangleCollidable& target, const Vector3& a, const Vector3& b, const Vector3& c, const Vector3& d)
		{
			target.AddTriangle(a, b, c);
			target.AddTriangle(a, c, d);
		}

		/// @brief Ground over the given area whose height is a function of the position.
		void addGround(TriangleCollidable& target, const std::function<float(float, float)>& height,
			const float minX, const float maxX, const float minZ, const float maxZ, const float cell)
		{
			for (float x = minX; x < maxX - 0.001f; x += cell)
			{
				for (float z = minZ; z < maxZ - 0.001f; z += cell)
				{
					const auto at = [&height](const float px, const float pz) { return Vector3(px, height(px, pz), pz); };
					addQuad(target, at(x, z), at(x, z + cell), at(x + cell, z + cell), at(x + cell, z));
				}
			}
		}

		std::shared_ptr<TestGameUnit> createUnit(TestScene& scene, TestNetClient& net, const proto_client::Project& project,
			const Vector3& feet, const bool local)
		{
			auto unit = std::make_shared<TestGameUnit>(scene, net, project, 0);
			unit->SetLocallyControlledForTest(local);
			unit->SetSpeed(movement_type::Run, kRunSpeed);
			unit->SetSpeed(movement_type::Walk, 2.5f);
			unit->SetSpeed(movement_type::Backwards, kRunSpeed * 0.5f);
			unit->SetSpeed(movement_type::Turn, kTurnSpeed);
			unit->SetColliderForTest(Capsule(
				feet + Vector3(0.0f, kRadius, 0.0f),
				feet + Vector3(0.0f, kRadius + kLineHalfHeight * 2.0f, 0.0f),
				kRadius));
			scene.GetRootSceneNode().AddChild(*unit->GetSceneNode());
			unit->GetSceneNode()->SetPosition(feet);
			return unit;
		}

		/// @brief What the owner does from a point in time on.
		struct Command
		{
			int atMs;
			uint32 flags;
			bool jump = false;
		};

		/// @brief The frame times of an observer, repeated.
		using FrameTimes = std::vector<int>;

		struct Result
		{
			float deepest = 0.0f;			///< How far the copy was below the ground at worst.
			float highest = 0.0f;			///< How far it was above the ground at worst while walking.
			float offPath = 0.0f;			///< How far it was from the way the owner took at worst (horizontally).
			float backwards = 0.0f;			///< Distance it moved against the direction of the owner at worst in one frame.
			float fastest = 0.0f;			///< Highest horizontal speed it was shown at, over a tenth of a second.
			float restError = 0.0f;			///< Distance to the owner once both stand still.
		};

		Result play(TestScene& scene, const Vector3& start, const std::vector<Command>& commands, const int durationMs,
			const FrameTimes& frameTimes, const std::function<float(const Vector3&)>& groundAt)
		{
			proto_client::Project project;
			TestNetClient net;
			const auto owner = createUnit(scene, net, project, start, true);
			const auto remote = createUnit(scene, net, project, start, false);

			struct Packet
			{
				int arrival;
				MovementInfo info;
			};
			std::vector<Packet> packets;
			std::vector<Vector3> path;
			std::mt19937 random(7);
			std::uniform_int_distribution<int> latency(60, 140);

			MovementInfo state;
			state.facing = Radian(0.0f);
			state.position = start;
			int lastArrival = 0;
			const auto send = [&](const int now)
				{
					state.position = owner->GetPosition();
					state.timestamp = 100000 + now;
					// The connection keeps the order of the packets.
					lastArrival = std::max(lastArrival, now + latency(random));
					packets.push_back({ lastArrival, state });
				};

			remote->EnqueueRemoteMovement([&] { MovementInfo spawn = state; spawn.timestamp = 100000; return spawn; }());

			Result result;
			size_t nextCommand = 0;
			size_t nextPacket = 0;
			size_t nextFrame = 0;
			int lastSent = 0;
			int observerTime = 0;
			int nextObserverFrame = frameTimes[0];
			float fallSeconds = 0.0f;
			Vector3 previous = start;
			float shownWay = 0.0f;
			float shownSeconds = 0.0f;
			for (int now = kStepMs; now <= durationMs; now += kStepMs)
			{
				if (nextCommand < commands.size() && commands[nextCommand].atMs <= now)
				{
					const Command& command = commands[nextCommand++];
					state.movementFlags = (state.movementFlags & movement_flags::Falling) | command.flags;
					if (command.jump)
					{
						owner->GetUnitMovement()->SetMovementMode(MovementMode::Falling);
						const Vector3 velocity = owner->GetUnitMovement()->GetVelocity();
						owner->GetUnitMovement()->SetVelocity(Vector3(velocity.x, 8.0f, velocity.z));
						state.movementFlags |= movement_flags::Falling;
						state.jumpVelocity = owner->GetUnitMovement()->GetVelocity();
						state.fallTime = 0;
						fallSeconds = 0.0f;
					}
					send(now);
					lastSent = now;
				}

				// One step of the owner.
				const float dt = kStepMs / 1000.0f;
				if (state.movementFlags & movement_flags::TurnLeft)
				{
					state.facing = Radian(state.facing.GetValueRadians() + kTurnSpeed * dt);
				}
				owner->GetSceneNode()->SetOrientation(Quaternion(state.facing, Vector3::UnitY));
				if (state.movementFlags & movement_flags::Forward)
				{
					owner->AddInputVector(owner->GetForwardVector() * kRunSpeed);
				}
				owner->GetUnitMovement()->Tick(dt);
				path.push_back(owner->GetPosition());
				fallSeconds += dt;

				const bool falling = owner->GetUnitMovement()->IsFalling();
				if (falling != ((state.movementFlags & movement_flags::Falling) != 0))
				{
					state.movementFlags ^= movement_flags::Falling;
					state.jumpVelocity = owner->GetUnitMovement()->GetVelocity();
					fallSeconds = 0.0f;
					state.fallTime = 0;
					send(now);
					lastSent = now;
				}
				else if ((state.movementFlags & movement_flags::PositionChanging) && now - lastSent > 500)
				{
					state.fallTime = falling ? static_cast<GameTime>(fallSeconds * 1000.0f) : 0;
					send(now);
					lastSent = now;
				}

				if (now < nextObserverFrame)
				{
					continue;
				}

				// One frame of the observer: handle the packets that came in, then update.
				while (nextPacket < packets.size() && packets[nextPacket].arrival <= now)
				{
					remote->EnqueueRemoteMovement(packets[nextPacket++].info);
				}
				const float frameSeconds = static_cast<float>(now - observerTime) / 1000.0f;
				observerTime = now;
				nextFrame = (nextFrame + 1) % frameTimes.size();
				nextObserverFrame = now + frameTimes[nextFrame];
				remote->UpdateRemoteMovement(frameSeconds);

				const Vector3 shown = remote->GetPosition();
				const float above = shown.y - groundAt(shown);
				result.deepest = std::max(result.deepest, -above);
				if (!remote->GetUnitMovement()->IsFalling())
				{
					result.highest = std::max(result.highest, above);
				}

				float closest = 1000.0f;
				for (const Vector3& point : path)
				{
					closest = std::min(closest, std::hypot(point.x - shown.x, point.z - shown.z));
				}
				result.offPath = std::max(result.offPath, closest);

				const Vector3 step = shown - previous;
				previous = shown;
				result.backwards = std::max(result.backwards, -(step.Dot(remote->GetForwardVector())));
				shownWay += std::hypot(step.x, step.z);
				shownSeconds += frameSeconds;
				if (shownSeconds >= 0.1f)
				{
					result.fastest = std::max(result.fastest, shownWay / shownSeconds);
					shownWay = 0.0f;
					shownSeconds = 0.0f;
				}
			}

			result.restError = (remote->GetPosition() - owner->GetPosition()).GetLength();
			return result;
		}

		struct Observer
		{
			const char* name;
			FrameTimes frameTimes;
		};

		const std::vector<Observer>& observers()
		{
			static const std::vector<Observer> list{
				{ "fast", { 10 } },
				{ "15 fps", { 60, 70 } },
				{ "7 fps", { 140 } },
				{ "hitches", { 20, 30, 20, 600, 20, 30, 250, 20, 20, 20 } },
			};
			return list;
		}

		void check(const Result& result)
		{
			INFO("deepest " << result.deepest << ", highest " << result.highest << ", off path " << result.offPath
				<< ", backwards " << result.backwards << ", fastest " << result.fastest << ", rest error " << result.restError);
			CHECK(result.deepest < 0.05f);
			CHECK(result.highest < 0.4f);  // the height of a step, when it stands on its edge
			CHECK(result.offPath < 0.45f);  // in a tight turn
			CHECK(result.backwards < 0.05f);
			CHECK(result.fastest < kRunSpeed * 1.5f);
			CHECK(result.restError < 0.1f);
		}
	}

	TEST_CASE("a remote player on hills stays on the ground at any frame rate", "[remote_sync]")
	{
		TestScene scene;
		const auto height = [](const float x, float) { return 2.2f * std::sin(x * 0.28f) + 0.4f * std::sin(x * 0.9f); };
		TriangleCollidable ground;
		addGround(ground, height, -4.0f, 60.0f, -4.0f, 4.0f, 2.0f);
		scene.SetCollidables({ &ground });

		for (const Observer& observer : observers())
		{
			DYNAMIC_SECTION(observer.name)
			{
				check(play(scene, Vector3(0.0f, 0.05f, 0.0f),
					{ { 300, movement_flags::Forward }, { 3000, 0 }, { 3600, movement_flags::Forward }, { 6500, 0 } }, 8500, observer.frameTimes,
					[](const Vector3& position)
					{
						// Between two rows of vertices the ground is straight.
						const float x0 = std::floor(position.x / 2.0f) * 2.0f;
						const auto at = [](const float x) { return 2.2f * std::sin(x * 0.28f) + 0.4f * std::sin(x * 0.9f); };
						return at(x0) + (at(x0 + 2.0f) - at(x0)) * (position.x - x0) / 2.0f;
					}));
			}
		}
	}

	TEST_CASE("a remote player in a building stays on its floor and not on the land below", "[remote_sync]")
	{
		TestScene scene;
		TriangleCollidable ground;
		addGround(ground, [](float, float) { return 0.0f; }, -6.0f, 30.0f, -12.0f, 6.0f, 6.0f);

		// A house on a base: two steps up to a floor the land continues under.
		TriangleCollidable house;
		const auto addStep = [&house](const float x, const float bottom, const float top, const float endX)
			{
				addQuad(house, Vector3(x, bottom, -12.0f), Vector3(x, top, -12.0f), Vector3(x, top, 6.0f), Vector3(x, bottom, 6.0f));
				addQuad(house, Vector3(x, top, -12.0f), Vector3(x, top, 6.0f), Vector3(endX, top, 6.0f), Vector3(endX, top, -12.0f));
			};
		addStep(4.0f, 0.0f, 0.35f, 4.5f);
		addStep(4.5f, 0.35f, 0.7f, 30.0f);
		scene.SetCollidables({ &ground, &house });

		for (const Observer& observer : observers())
		{
			DYNAMIC_SECTION(observer.name)
			{
				check(play(scene, Vector3(0.0f, 0.05f, 0.0f),
					{ { 300, movement_flags::Forward }, { 2400, movement_flags::Forward | movement_flags::TurnLeft },
						{ 2900, movement_flags::Forward }, { 3500, 0 } }, 5500, observer.frameTimes,
					[](const Vector3& position)
					{
						// The round end of the capsule is on an edge before its centre is.
						const float x = position.x;
						return x < 4.0f ? 0.0f : (x < 4.5f ? 0.35f : 0.7f);
					}));
			}
		}
	}

	TEST_CASE("a remote player jumping while it runs lands without sinking in", "[remote_sync]")
	{
		TestScene scene;
		TriangleCollidable ground;
		addGround(ground, [](float, float) { return 0.0f; }, -6.0f, 42.0f, -6.0f, 6.0f, 6.0f);
		scene.SetCollidables({ &ground });

		for (const Observer& observer : observers())
		{
			DYNAMIC_SECTION(observer.name)
			{
				check(play(scene, Vector3(0.0f, 0.05f, 0.0f),
					{ { 300, movement_flags::Forward }, { 1000, movement_flags::Forward, true }, { 2300, movement_flags::Forward, true },
						{ 2600, 0 } }, 5500, observer.frameTimes,
					[](const Vector3&) { return 0.0f; }));
			}
		}
	}

	TEST_CASE("a remote player that swims is not put on the ground of the lake", "[remote_sync]")
	{
		proto_client::Project project;
		TestScene scene;
		TestNetClient net;
		TriangleCollidable ground;
		addGround(ground, [](float, float) { return 0.0f; }, -6.0f, 30.0f, -6.0f, 6.0f, 6.0f);
		scene.SetCollidables({ &ground });

		const auto remote = createUnit(scene, net, project, Vector3(0.0f, 2.0f, 0.0f), false);
		remote->SetSpeed(movement_type::Swim, 4.0f);
		float lowest = 100.0f;
		for (int now = 0; now < 3000; now += 50)
		{
			if (now % 500 == 0)
			{
				MovementInfo info;
				info.movementFlags = movement_flags::Swimming | (now < 2000 ? movement_flags::Forward : 0);
				info.timestamp = 1000 + now;
				info.position = Vector3(std::min(now, 2000) * 0.004f, 2.0f, 0.0f);
				remote->EnqueueRemoteMovement(info);
			}
			remote->UpdateRemoteMovement(0.05f);
			lowest = std::min(lowest, remote->GetPosition().y);
		}
		CHECK(lowest == Approx(2.0f).margin(0.01f));
		CHECK(remote->GetPosition().x == Approx(8.0f).margin(0.05f));
	}
}
