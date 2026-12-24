// Implementation of HasPlayers and BroadcastGameTime methods for WorldInstance class

#include "world_instance.h"
#include "visibility_grid.h"
#include "visibility_tile.h"
#include "tile_subscriber.h"
#include "each_tile_in_sight.h"
#include "vector_sink.h"
#include "log/default_log_levels.h"
#include "game/object_type_id.h"
#include "game/hour_chime.h"
#include "game_server/objects/game_object_s.h"

#include <set>

namespace mmo
{
    bool WorldInstance::HasPlayers() const
    {
        for (const auto& [guid, object] : m_objectsByGuid)
        {
            if (object && object->GetTypeId() == ObjectTypeId::Player)
            {
                return true;
            }
        }
        return false;
    }

    void WorldInstance::BroadcastGameTime(const uint32 transitionMs)
    {
        // Get the current game time from the world instance
        const auto& gameTime = GetGameTime();

        // Prepare game time packet
        std::vector<char> buffer;
		io::VectorSink sink(buffer);
		game::OutgoingPacket packet(sink);
		packet.Start(game::realm_client_packet::GameTimeInfo);
        packet
            << io::write<GameTime>(gameTime.GetTime())
            << io::write<float>(gameTime.GetTimeSpeed())
            << io::write<uint32>(transitionMs);
        packet.Finish();

        // A player watches every tile in its sight range, so collect each one once: a transition
        // must start exactly once per client. Only existing tiles have watchers: GetTile would create the
        // whole grid, a million tiles per instance.
        std::set<TileSubscriber*> subscribers;
        m_visibilityGrid->ForEachExistingTile([&subscribers](VisibilityTile& tile)
            {
                for (auto* subscriber : tile.GetWatchers())
                {
                    if (subscriber->IsRemoteView())
                    {
                        continue;
                    }

                    subscribers.insert(subscriber);
                }
            });

        for (auto* subscriber : subscribers)
        {
            subscriber->SendPacket(packet, buffer, true);
        }

        DLOG("Game time broadcast: " << m_gameTime.GetTimeString() << " (speed: " << m_gameTime.GetTimeSpeed() << "x, transition: " << transitionMs << " ms) to " << subscribers.size() << " players");
    }

    void WorldInstance::SetTimeOfDay(const GameTime timeOfDay, const uint32 transitionMs)
    {
        m_gameTime.SetTime(timeOfDay);
        BroadcastGameTime(transitionMs);

        // A game master setting a full hour hears it struck right away, not on the next tick
        CheckHourOfDay();
    }

    void WorldInstance::CheckHourOfDay()
    {
        // The authoritative time, not the blended one: a settime transition must not ring the
        // hours the sky sweeps through on its way to the new time.
        uint32 hour = 0;
        if (!m_hourChime.Update(m_gameTime.GetTargetTime(), hour))
        {
            return;
        }

        // Nobody would hear it, and an empty open-world map must not keep trigger timers running
        if (m_playerCount == 0)
        {
            return;
        }

        FireInstanceTriggerEvent(trigger_event::OnHourOfDay, nullptr, { GetHourOfDayEventValue(hour * constants::OneHour) });
    }
}
