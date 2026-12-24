// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
// Stub implementations for realm Player and World methods that are referenced
// by PlayerManager but are not needed for unit tests.
// These satisfy the linker without pulling in the full Player/World implementations.

#include "realm_server/player.h"
#include "realm_server/world.h"

namespace mmo
{
    // ---- Player stubs ----

    void Player::Kick(std::optional<auth::SessionKickReason>) {}

    void Player::SendAuthChallenge() {}

    void Player::SendMessageOfTheDay(const std::string&) {}

    void Player::SendShutdownCountdown(uint32) {}

    void Player::ClearDungeonBindingByInstanceId(InstanceId) {}

    void Player::RegisterPacketHandler(uint16, PacketHandler&&) {}

    void Player::ClearPacketHandler(uint16) {}

    bool Player::IsSubsystemAvailable(game::Subsystem) const { return true; }

    // ---- World stubs ----

    void World::SendPlayerPetData(uint64, const std::vector<PersistentPetData>&) const {}
}
