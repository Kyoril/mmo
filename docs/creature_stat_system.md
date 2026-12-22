# Creature Stat-Based System

## Overview

The stat-based creature system enables creatures to use a flexible, class-based stat calculation system similar to players. This system is fully backward compatible with the existing legacy system.

## Key Features

- **Unit Classes**: Define stat calculations, power types, and scaling formulas
- **Flexible Stat Sources**: Health, mana, armor, and attack power can be derived from any combination of base stats
- **Level Scaling**: Automatic stat progression with level
- **Elite Modifiers**: Simple multipliers for elite creatures
- **Backward Compatibility**: Legacy creatures continue to work without changes

## System Components

### 1. Unit Classes (`unit_classes.proto`)

Unit classes define:
- Base stat values per level
- Power type (mana, rage, energy)
- How health/mana/armor/attack power are calculated from base stats
- Regeneration rates
- Movement speeds and attack timings

### 2. Creature Stat Fields (`units.proto`)

Each creature entry can now include:
- `unitClassId`: Reference to a unit class template
- Base attribute values come from the unit class's `levelbasevalues.attributes` (indexed by attribute id, see `attributes.proto`)
- `eliteStatMultiplier`: Multiplier for elite creatures
- `useStatBasedSystem`: Enable/disable the new system

### 3. Stat Constants (`stat_constants.proto`)

Defines consistent stat IDs and power types used across the system.

## How It Works

### Runtime Calculation (GameCreatureS::CalculateStatBasedStats)

1. **Attributes**: The unit class's values of the creature's level × elite multiplier
2. **Health**: Base health + health from stat sources (e.g., Fortitude above 20 × factor)
3. **Mana**: Base mana + mana from stat sources (e.g., Fervor above 20 × factor)
4. **Armor**: Base armor + armor from stat sources (e.g., Finesse above 20 × factor)
5. **Attack Power**: Base attack power + attack power from stat sources (e.g., Might above 20 × factor)
6. **Damage**: Calculate min/max damage with variance and attack power scaling

### Editor Integration

The editor provides:
- **Unit Class Editor**: Create and edit unit class templates
- **Creature Editor**: Enhanced with stat-based system controls
- **Stat Preview**: Real-time calculation preview at different levels
- **Class Selection**: Choose from available unit classes

## Example Usage

### 1. Create a Unit Class (Warrior)

```
id: 1
name: "Warrior"
internalName: "warrior"
powertype: RAGE

// One entry per level: health and mana, and one value per attribute id (0 to 4 are unused)
levelbasevalues: {
  health: 220
  mana: 0
  attributes: [0, 0, 0, 0, 0, 19, 27, 30, 23, 27]
}

// 10 health per point of Fortitude above 20
healthStatSources: {
  statId: 7   // attribute id (attributes.data)
  factor: 10.0
}

// 2 attack power per point of Might above 20
attackPowerStatSources: {
  statId: 5
  factor: 2.0
}

// 2 armor per point of Finesse above 20
armorStatSources: {
  statId: 6
  factor: 2.0
}
```

### 2. Configure a Creature

```
id: 12345
name: "Orc Warrior"
useStatBasedSystem: true
unitClassId: 1

// Elite multiplier (1.0 = normal, 1.5 = elite, 3.0 = boss)
eliteStatMultiplier: 1.0
```

### 3. Result

- **Health**: 220 + (30 - 20) × 10 = 320
- **Attack power from Might**: 0, because 19 is not above 20
- **Armor from Finesse**: (27 - 20) × 2 = 14

## Migration Strategy

1. **Phase 1**: Create unit classes for common creature types
2. **Phase 2**: Convert existing creatures to use the new system gradually
3. **Phase 3**: Add new creatures using the stat-based system
4. **Phase 4**: Eventually deprecate legacy fields (optional)

## Benefits

- **Consistency**: Creatures use the same stat calculation rules as players
- **Flexibility**: Easy to create different creature archetypes
- **Maintainability**: Changes to stat formulas apply to all creatures using a class
- **Scalability**: New stat sources and calculations can be added easily
- **Balance**: Elite modifiers provide simple but effective creature scaling

## Technical Details

### Attributes are data

Attributes (Might 5, Finesse 6, Fortitude 7, Fervor 8, Instinct 9) are defined in `attributes.data`; stat
sources reference them by attribute id. Ids 0 to 4 belonged to the attributes before the rework of 2026-12
and are not used. Mana regeneration, melee crit and dodge come from the unit class's `manaRegenSources`,
`meleeCritSources` and `dodgeSources` (attribute value / pointsPer). See
`docs/superpowers/specs/2026-10-29-data-driven-attributes-design.md` and
`docs/superpowers/specs/2026-12-22-attribute-rework-design.md`.

The rework kept the values of creatures: their unit classes have their own factors, and Finesse still gives
them armor, which is Fortitude's job for players.

### Object Fields

The system uses existing object fields:
- `Stat + attribute id` (one field per attribute slot, `MaxAttributes` of them)
- `MaxHealth`, `MaxMana`, `Armor`, `AttackPower`
- `MinDamage`, `MaxDamage`, `PowerType`

### Backward Compatibility

- Legacy creatures (useStatBasedSystem = false) continue to work unchanged
- All new fields have sensible defaults
- No breaking changes to existing data or protocols

### Performance

- Stat calculations are done in RefreshStats() (called infrequently)
- No runtime performance impact on legacy creatures
- Minimal memory overhead for new fields
