#pragma once
#include "base/typedefs.h"

namespace mmo
{
    enum class DamageSchool : ::uint8
    {
        Physical,
        Holy,
        Fire,
        Nature,
        Frost,
        Shadow,
        Arcane,
    };


    namespace damage_flags
    {
        enum Type
        {
            None = 0,

            Crit = 0x01,

            Crushing = 0x02,

            /// The target was immune to the damage. The amount is zero and clients should
            /// display a localized "Immune" text instead of a damage number.
            Immune = 0x04,

            /// The attack was (partially) blocked. The blocked amount is reported separately;
            /// clients show "X (Y blocked)" or a localized "Blocked" when fully absorbed.
            Block = 0x08,

            /// The damage was dealt by the receiving player's pet (or another unit it owns), not by
            /// the player. Clients show it in the pet's own colour.
            Pet = 0x10,
        };
    }

    typedef damage_flags::Type DamageFlags;

    namespace damage_type
    {
        enum Type
        {
            AttackSwing,

            PhysicalAbility,

            MagicalAbility,

            RangedAttack,

            Periodic,

            /// @brief Damage from the surroundings (fall, drowning, lava, fire) without an attacker. Gives no rage.
            Environmental,
        };
    }

    typedef damage_type::Type DamageType;

    /// @brief Enumerates environmental damage types.
    namespace environmental_damage_type
    {
        enum Type : uint8
        {
            /// @brief Damage caused by falling from a height.
            Fall = 0,

            /// @brief Damage caused by drowning.
            Drowning = 1,

            /// @brief Damage caused by lava.
            Lava = 2,

            /// @brief Damage caused by fire.
            Fire = 3,

            Count_
        };
    }

    typedef environmental_damage_type::Type EnvironmentalDamageType;

    namespace melee_attack_outcome
    {
	    enum Type
	    {
			/// Target is immune to attacks and evaded it completely. 100% of the damage are evaded.
            Evade,

			/// The attacker missed the target (hit chance was too low). 100% of the damage are missed.
            Miss,

            /// The target dodged the attack (dodge chance was high enough). 100% of the damage are dodged.
            Dodge,

			/// The target blocked the attack (block chance was high enough). Damage is reduced by the block value.
            Block,

			/// The target parried the attack (parry chance was high enough). 100% of the damage is parried.
            Parry,

            /// The attack barely hit the target (target level was too high). Most of the damage is missing.
            Glancing,

			/// The attack was a critical hit. Damage is doubled.
            Crit,

			/// The attack was a crushing hit (target level was too low). The damage is increased by 300%.
            Crushing,

            /// The attack was a normal hit for 100% damage.
            Normal,

            Immune,
	    };
    }

	typedef melee_attack_outcome::Type MeleeAttackOutcome;
}
