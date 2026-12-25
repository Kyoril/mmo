// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"
#include "messaging/message_lists.h"

namespace mmo
{
	/// How far the realm is from ending.
	enum class ShutdownState : uint8
	{
		None,

		/// Announced, the time is running.
		Pending,

		/// It is due. Nothing changes that any more.
		ShuttingDown
	};

	/// A feature that was switched since the realm started.
	struct SwitchedSubsystem
	{
		/// See game::Subsystem.
		uint8 id = 0;
		uint8 isEnabled = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(id) << io::write<uint8>(isEnabled); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint8>(id) >> io::read<uint8>(isEnabled)); }
	};

	/// Everything that concerns the whole realm. Times of day are in milliseconds since midnight.
	struct RealmStateKnown
	{
		static constexpr MessageId Id = MessageId::RealmStateKnown;

		String motd;
		uint64 timeOfDay = 0;
		uint64 systemTimeOfDay = 0;

		/// From the system time to the time of day.
		uint64 offset = 0;
		uint8 isTimeOverridden = 0;
		ShutdownState shutdown = ShutdownState::None;

		/// Only while a shutdown is pending.
		uint32 remainingSeconds = 0;
		std::vector<SwitchedSubsystem> switches;

		/// The name of the realm.
		String name;

		void Write(io::Writer& writer) const
		{
			writer << io::write_dynamic_range<uint32>(motd) << io::write<uint64>(timeOfDay) << io::write<uint64>(systemTimeOfDay) << io::write<uint64>(offset)
				<< io::write<uint8>(isTimeOverridden) << io::write<uint8>(static_cast<uint8>(shutdown)) << io::write<uint32>(remainingSeconds);
			WriteList(writer, switches);
			writer << io::write_dynamic_range<uint8>(name);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			uint8 value = 0;
			if (!(reader >> io::read_container<uint32>(motd) >> io::read<uint64>(timeOfDay) >> io::read<uint64>(systemTimeOfDay) >> io::read<uint64>(offset)
				>> io::read<uint8>(isTimeOverridden) >> io::read<uint8>(value) >> io::read<uint32>(remainingSeconds)) || value > static_cast<uint8>(ShutdownState::ShuttingDown))
			{
				return false;
			}
			shutdown = static_cast<ShutdownState>(value);
			return ReadList(reader, switches) && reader >> io::read_container<uint8>(name);
		}
	};

	/// Request: how is the realm?
	struct AskRealmState
	{
		static constexpr MessageId Id = MessageId::AskRealmState;
		using Answer = RealmStateKnown;

		void Write(io::Writer&) const {}
		[[nodiscard]] bool Read(io::Reader&) { return true; }
	};

	/// Answer to SetMotd.
	struct MotdStored
	{
		static constexpr MessageId Id = MessageId::MotdStored;

		/// If not set, the old text stays.
		uint8 isStored = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(isStored); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint8>(isStored)); }
	};

	/// Request: a new message of the day.
	struct SetMotd
	{
		static constexpr MessageId Id = MessageId::SetMotd;
		using Answer = MotdStored;

		String text;

		void Write(io::Writer& writer) const { writer << io::write_dynamic_range<uint32>(text); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read_container<uint32>(text)); }
	};

	/// Request: another time of day. The answer is the state after it.
	struct ChangeTimeOfDay
	{
		static constexpr MessageId Id = MessageId::ChangeTimeOfDay;
		using Answer = RealmStateKnown;

		/// Back to the system time. timeOfDay means nothing then.
		uint8 isReset = 0;
		uint64 timeOfDay = 0;

		/// How long clients blend over.
		uint32 transitionMs = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(isReset) << io::write<uint64>(timeOfDay) << io::write<uint32>(transitionMs); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint8>(isReset) >> io::read<uint64>(timeOfDay) >> io::read<uint32>(transitionMs)); }
	};

	/// Answer to ScheduleShutdown and CancelRealmShutdown.
	struct ShutdownOrdered
	{
		static constexpr MessageId Id = MessageId::ShutdownOrdered;

		uint8 isDone = 0;

		/// Before the order.
		ShutdownState shutdown = ShutdownState::None;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(isDone) << io::write<uint8>(static_cast<uint8>(shutdown)); }
		[[nodiscard]] bool Read(io::Reader& reader)
		{
			uint8 value = 0;
			if (!(reader >> io::read<uint8>(isDone) >> io::read<uint8>(value)) || value > static_cast<uint8>(ShutdownState::ShuttingDown))
			{
				return false;
			}
			shutdown = static_cast<ShutdownState>(value);
			return true;
		}
	};

	/// Request: end the realm. Replaces a shutdown that is pending.
	struct ScheduleShutdown
	{
		static constexpr MessageId Id = MessageId::ScheduleShutdown;
		using Answer = ShutdownOrdered;

		/// At most MaxShutdownDelaySeconds.
		uint32 seconds = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint32>(seconds); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint32>(seconds)); }
	};

	/// Request: do not end the realm after all.
	struct CancelRealmShutdown
	{
		static constexpr MessageId Id = MessageId::CancelRealmShutdown;
		using Answer = ShutdownOrdered;

		void Write(io::Writer&) const {}
		[[nodiscard]] bool Read(io::Reader&) { return true; }
	};

	/// Answer to SwitchSubsystem.
	struct SubsystemSwitchedDone
	{
		static constexpr MessageId Id = MessageId::SubsystemSwitchedDone;

		/// Whether there is such a feature.
		uint8 isKnown = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(isKnown); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint8>(isKnown)); }
	};

	/// Request: switch a feature on or off for the whole realm.
	struct SwitchSubsystem
	{
		static constexpr MessageId Id = MessageId::SwitchSubsystem;
		using Answer = SubsystemSwitchedDone;

		/// See game::Subsystem.
		uint8 id = 0;
		uint8 isEnabled = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(id) << io::write<uint8>(isEnabled); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint8>(id) >> io::read<uint8>(isEnabled)); }
	};

	/// Event: there is a new message of the day.
	struct MotdChanged
	{
		static constexpr MessageId Id = MessageId::MotdChanged;

		String text;

		void Write(io::Writer& writer) const { writer << io::write_dynamic_range<uint32>(text); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read_container<uint32>(text)); }
	};

	/// Event: the time of day was changed. The world nodes tell the players.
	struct TimeOfDayChanged
	{
		static constexpr MessageId Id = MessageId::TimeOfDayChanged;

		uint64 timeOfDay = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(timeOfDay); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(timeOfDay)); }
	};

	/// Event: the players are to hear how long the realm still runs.
	struct ShutdownAnnounced
	{
		static constexpr MessageId Id = MessageId::ShutdownAnnounced;

		/// Or ShutdownCountdownCancelled.
		uint32 seconds = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint32>(seconds); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint32>(seconds)); }
	};

	/// Event: a feature that the realm owns was switched. The world nodes report theirs themselves.
	struct SubsystemSwitched
	{
		static constexpr MessageId Id = MessageId::SubsystemSwitched;

		/// See game::Subsystem.
		uint8 id = 0;
		uint8 isEnabled = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(id) << io::write<uint8>(isEnabled); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint8>(id) >> io::read<uint8>(isEnabled)); }
	};

	/// Answer to StopSessions.
	struct SessionsStopped
	{
		static constexpr MessageId Id = MessageId::SessionsStopped;

		void Write(io::Writer&) const {}
		[[nodiscard]] bool Read(io::Reader&) { return true; }
	};

	/// Request to a worker: log everybody out, the realm ends.
	struct StopSessions
	{
		static constexpr MessageId Id = MessageId::StopSessions;
		using Answer = SessionsStopped;

		void Write(io::Writer&) const {}
		[[nodiscard]] bool Read(io::Reader&) { return true; }
	};
}
