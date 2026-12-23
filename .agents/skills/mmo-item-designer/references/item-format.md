# Item JSON Format

## Document Shape

```json
{
  "format": "mmo-item",
  "version": 1,
  "item": {
    "name": "Example Item",
    "itemclass": 0,
    "subclass": 0,
    "displayid": 0,
    "quality": 1,
    "flags": 0,
    "buycount": 1,
    "buyprice": 0,
    "sellprice": 0,
    "inventorytype": 0,
    "allowedclasses": -1,
    "allowedraces": -1,
    "itemlevel": 1,
    "requiredlevel": 1,
    "maxcount": 0,
    "maxstack": 1,
    "stats": [],
    "spells": [],
    "sockets": [],
    "name_loc": [],
    "description_loc": []
  }
}
```

The importer accepts optional fields, but explicit core defaults make generated files easier to review. Import ignores source IDs and retains the destination item ID.

Prices use copper: `100` copper is `1` silver and `10000` copper is `1` gold.

## Numeric Enums

Quality:

| Value | Name |
|---:|---|
| 0 | Poor |
| 1 | Common |
| 2 | Uncommon |
| 3 | Rare |
| 4 | Epic |
| 5 | Legendary |

Inventory type:

| Value | Name | Value | Name |
|---:|---|---:|---|
| 0 | NonEquip | 15 | Ranged |
| 1 | Head | 16 | Cloak |
| 2 | Neck | 17 | TwoHandedWeapon |
| 3 | Shoulders | 18 | Bag |
| 4 | Body | 19 | Tabard |
| 5 | Chest | 20 | Robe |
| 6 | Waist | 21 | MainHandWeapon |
| 7 | Legs | 22 | OffHandWeapon |
| 8 | Feet | 23 | Holdable |
| 9 | Wrists | 24 | Ammo |
| 10 | Hands | 25 | Thrown |
| 11 | Finger | 26 | RangedRight |
| 12 | Trinket | 27 | Quiver |
| 13 | Weapon | 28 | Relic |
| 14 | Shield |  |  |

Binding: `0` none, `1` pickup, `2` equip, `3` use.

Spell trigger: `0` on use, `1` on equip, `2` chance on hit.

Damage type: inspect `src/shared/game/damage_school.h`; physical is normally `0`.

Stat type:

| Value | Name |
|---:|---|
| 0 | Mana (adds to maximum mana) |
| 1 | Health (adds to maximum health) |
| 2-31 | retired: 2-6 were the hard-coded attributes, 7-31 combat ratings the server never applied |
| 64 + attribute id | that attribute |

Attribute stats are `64 + attribute id`, with the attribute ids of `data/editor/data/attributes.data`
(shipped: 5 Might, 6 Finesse, 7 Fortitude, 8 Fervor, 9 Instinct). So Might is 69, Finesse 70,
Fortitude 71, Fervor 72 and Instinct 73. The types 64-68 belong to the removed attributes 0-4.

Item flags are a bitmask: bound `1`, conjured `2`, openable `4`, wrapped `8`, wrapper `512`, party loot `2048`, unique equipped `4096`.

## Nested Fields

Damage:

```json
"damage": {"mindmg": 4.0, "maxdmg": 7.0, "type": 0}
```

Stat:

```json
{"type": 65, "value": 2}
```

Spell:

```json
{
  "spell": 123,
  "trigger": 0,
  "charges": 0,
  "procrate": 0.0,
  "cooldown": -1,
  "category": 0,
  "categorycooldown": -1
}
```

Socket:

```json
{"color": 0, "content": 0}
```

## Supported Scalar Fields

`description`, `itemclass`, `subclass`, `displayid`, `quality`, `flags`, `buycount`, `buyprice`, `sellprice`, `inventorytype`, `allowedclasses`, `allowedraces`, `itemlevel`, `requiredlevel`, `requiredskill`, `requiredskillrank`, `requiredspell`, `requiredhonorrank`, `requiredcityrank`, `requiredrep`, `requiredreprank`, `maxcount`, `maxstack`, `containerslots`, `armor`, `holyres`, `fireres`, `natureres`, `frostres`, `shadowres`, `arcaneres`, `delay`, `ammotype`, `bonding`, `lockid`, `sheath`, `randomproperty`, `randomsuffix`, `block`, `itemset`, `durability`, `area`, `map`, `bagfamily`, `material`, `totemcategory`, `socketbonus`, `gemproperties`, `disenchantskillval`, `disenchantid`, `foodtype`, `minlootgold`, `maxlootgold`, `duration`, `extraflags`, `lootentry`, `questentry`, `rangedrange`, `skill`, `requiredproficiency`.

Class and subclass IDs are project data, not hardcoded enums. Always inspect them.

## Weapon Displays

The display of a weapon needs `weapon_subclass`, the same ID as the item's `subclass` (none for shields). Creatures wear displays without an item, so this field gives them the stance and the swings; without it they punch. `tools/tests/test_weapon_looks.py` checks this.

## Shield Displays

Every shield display needs its own variant per playable model (8 human male, 7 human female, 102 elf male, 101 elf female), because arms, backs and hair differ. Copy the variants of an existing shield with the same mesh:

- `attached_bone_drawn`: bone `lowerarm_l`, the forearm running through the straps, the mesh's -X facing away from the arm and its +Y toward the elbow. Not `Weapon_Shield`, which hangs off the hand.
- `attached_bone_sheath` and `attached_bone_default`: bone `Back_M`, clear of the cape and the default hair style.

`tools/tests/test_shield_fit.py` checks this.
