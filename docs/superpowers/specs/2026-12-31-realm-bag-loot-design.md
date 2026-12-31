# Loot into realm bags: design

Status: approved by the user on 2026-12-31. Size: a small change. Builds on [realm bags](2026-12-30-bag-slots-design.md).

Marks: **(user)** was decided by the user, **(proposal)** is our call and can be corrected.

## Intent

Realm bags are filled by hand today. Whoever collects for all characters should not have to move every item. Sharing stays a deliberate
choice: the option is off until the player switches it on. **(user)**

## Rules

- The option covers **every item that may enter a realm bag**, not only crafting material. **(user)**
- Never: items that are bound or bind when picked up, quest items, conjured items. **(user)** Conjured items may be moved there by hand
  today; that stays as it is.
- Order: stacks in the realm bags that have room, free slots in the realm bags, then the character's own bags in their usual order. This holds
  even if the own bags have a stack with room. **(proposal)**
- One looted stack may be split between realm bags and own bags. Only if both together have no room, the player gets "inventory full" and
  the item stays in the loot. Nothing is placed halfway. **(proposal)**
- Carry limits count everything the character owns, as today.
- Loot is what comes out of a loot window, a won roll and what a loot master hands out. In a group the setting of the character that
  **receives** the item decides, not the one of the looter. **(proposal)**
- Quest rewards, purchases, mail, trade, crafted items and GM items go into the own bags, as today. **(proposal)**
- Items for quests that are not of the quest class count for the quest in realm bags too, as today.

## The setting

- One setting per account and realm, like the realm bags. **(proposal)**
- In the options under Interface, group "Inventory": a checkbox "Loot into realm bags" (German: "Beute in Realm-Taschen legen") with a tooltip that names
  what stays out and what happens when they are full. Not shown before a character is in the world, greyed out without a bought realm slot. **(proposal)**

## Approaches

- **A, chosen (user): stored with the realm bags.** A column in `account_bags`, loaded and saved with the number of realm slots, and a player field that
  only the owner sees. The node, which places the item, always knows it, also after a change of shard. Costs a protocol bump and a migration.
- **B: a setting of the client**, sent at every login. No database, but it belongs to the computer: another account there would share its loot
  without having chosen to, and on a second computer the choice is gone.
- **C: per character.** Finer, but it has to be switched on for each character, although the bags belong to all of them.

## How it works

- `bag_slots.h` gets the rule whether an item entry is looted into realm bags. It uses `CanItemEnterRealmBag` with the flags the item will have.
- The inventory gets a way of its own to add loot, used by the three places above. `CreateItems` keeps its promise never to use realm bags.
- `account_bags.loot_to_realm_bags`, default 0, additive migration. It is written only by the holder, by the same statement as the slots.
- A client packet switches the option; the node refuses it without a realm slot. The answer is the changed player field.
- Game protocol 64. Auth protocol too, because the character data between realm and node grows.

## Tests

- `game_server_tests`: off by default; each kind of item that stays out; order of the slots; split; both full; carry limit; `CreateItems` still never
  uses realm bags; refused without a realm slot.
- `client_ui_tests`: the option is greyed out without a realm slot.
- E2E: one more assert in `realm_bags.lua`: the second character finds the option switched on.

## Left to the builder

Names, the exact place in the options, and how the slot search is shared with the one for own bags.
