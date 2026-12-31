# Bag slots and realm bags

A character starts with four bag slots and can buy four more. **Realm bags** (German: Realm-Taschen) are bag slots that belong to all
characters of an account on the realm: a bag in such a slot, and everything in it, is there for whichever of them is played.

Background and decisions: [the design](superpowers/specs/2026-12-30-bag-slots-design.md).

## Slots and prices

| | At the start | Can be bought | Prices | Slots of bag 255 |
|---|---|---|---|---|
| Character | 4 | 4 | 50 silver, 2, 10 and 25 gold | 19 to 22, then 87 to 90 |
| Realm bags | 0 | 4 | 10, 50, 100 and 200 gold | 91 to 94 |

- Slots are bought one after the other with the plus button in the inventory window. No NPC is needed, but the character has to be alive.
- The prices are in `GetBagSlotPrice` in [bag_slots.h](../src/shared/game/bag_slots.h), in copper, for server and client.
- The content of a bag is addressed as `(bag slot << 8) | slot`, as for every bag. The new numbers follow the glider slot (86), because
  existing numbers are stored in the database and must not move.
- A locked slot takes nothing, whatever the client shows.

## What realm bags take

- No bound item and no quest item (class 9), on any way: moving, splitting, or coming back in a swap. The rule is
  `CanItemEnterRealmBag` in `bag_slots.h`.
- As a bag only an ordinary one that is not bound. The slot does not bind it, unlike a bag slot of the character.
- A bag can be moved only while it is empty, as everywhere else.
- Nothing that lies in the trade window. Such an item cannot be moved at all until the trade ends, neither into a realm bag nor out of one,
  and sorting has to wait as well.

## How the game uses them

- They can be opened everywhere. Items there can be used, equipped, sold, mailed and traded, and count for recipes and quests.
- **Nothing gets there by itself**, unless the player wants it for loot (next section). Rewards, purchases, mail and crafted items go into the character's own bags only. The list of
  bags that are filled is `CarriedBagSlots` in [item.h](../src/shared/game/item.h); realm bags are not in it.
  The one exception is an attachment out of a realm bag whose mail is refused (`Inventory::RestoreItem`): it returns to its slot, or to the own
  bags if that is taken, or to another free slot in the realm bags if those are full. Otherwise it would be lost.
- What is consumed comes from the own bags first, then from the realm bags, then from the bank.
- Equipping an item out of a realm bag puts the one worn before into the character's own bags. Without room there nothing happens.
- Sorting treats own bags and realm bags as two groups. No item changes from one to the other.
- Conjured items in realm bags vanish at logout, as everywhere else: the realm leaves them out when it loads a character (`MySQLDatabase::LoadItems`).
- Another character may have changed the realm bags, so quests that ask for items are checked again at every login.
- Deleting a character leaves the realm bags alone. Deleting the account deletes them.

## Loot into realm bags

**Options > Interface > Inventory > "Put loot into realm bags"** makes looted items go into the realm bags. It is off until the player switches it
on, applies to all characters of the account on the realm and needs a bought realm slot. Decisions: [the design](superpowers/specs/2026-12-31-realm-bag-loot-design.md).

- It covers everything that may enter a realm bag, except conjured items. The rule is `IsLootedIntoRealmBags` in `bag_slots.h`. Items that bind
  when they are picked up are bound already, so they stay with the character.
- Order: stacks with room in the realm bags, free slots there, then the own bags as usual, even if there is a stack with room. A stack may be split
  between both. If all of them together have no room, nothing is placed and the item stays in the loot.
- Loot is what goes through `Inventory::AddLoot`: the loot window, a won roll and what a loot master hands out. In a group the setting of
  the character that receives the item counts. Everything else calls `Inventory::CreateItems`, which never uses realm bags.
- The server decides. The client sends `SetLootToRealmBags` and sees the player field `LootToRealmBags`, which is stored in `account_bags` together
  with the number of slots, by the holder only.

## Tables of the realm database

| Table | Content |
|---|---|
| `characters.extra_bag_slots` | how many additional slots the character has bought |
| `character_extra_bag_items` | what is in the slots 87 to 90 and in the bags there |
| `account_bags` | per account: bought realm slots, whether loot goes there (`loot_to_realm_bags`), and the `holder`, the character that has the realm bags |
| `account_bag_items` | what is in the slots 91 to 94 and in the bags there |

`GetItemStorage` in [item_storage.h](../src/realm_server/item_storage.h) decides which table an item goes to. The additional bags have a
table of their own because a server from before this feature deletes and rewrites all rows of a character in `character_items`. After a
rollback it would destroy what it does not know.

One save writes all three item tables in one transaction, so a move between own and realm bags is stored completely or not at all. Gold
and the number of slots are written together too, right after a purchase.

## The handover from one character to the next

The world node loads and saves the realm bags together with the character. So the next character of the account must not load them
before the last one is written, or items would be lost or doubled. Two things take care of that:

1. **Claims.** `RealmBagHandover` waits for the character that is the holder, makes the new one the holder and only then lets it in. See
   "Accounts and characters" in [realm-services.md](realm-services.md).
2. **The database.** A save of gold, slots or items by a character that is not the holder writes nothing at all.

Players normally notice nothing. If the last character is not written after 15 seconds, they get the message that it is still being
saved (`player_login_response::CharacterBeingSaved`) and can try again. Nobody enters the world without the realm bags.

## Packets

`BuyBagSlot` names the kind and how many slots of it the client believes to have, so a double click buys one slot. `BuyBagSlotResult` is
the answer. Both go between client and world node. The player fields are listed in [protocol_versions.md](protocol_versions.md) (game 63 and 64).

## Another currency

There is only gold. No other currency exists, and no type or setting prepares one. It could be attached at three functions, which
are separate for this reason:

| Step | Function |
|---|---|
| Price | `GetBagSlotPrice` (`bag_slots.h`) |
| Payment | `ConsumeMoney`, called by `GamePlayerS::BuyBagSlot` |
| Unlocking | `GamePlayerS::UnlockNextBagSlot` |

A second currency would get a price of its own next to the gold price, and `BuyBagSlot` would have to say with which one the
player wants to pay. Gold should stay a choice for every slot.

## Tests

- Rules, sorting, purchase, loot (`[realm_loot]`): `bag_slots_test.cpp`, `inventory_sort_split_test.cpp` and `item_quest_revalidation_test.cpp` in `game_server_tests`.
- Handover: `test_realm_bag_handover.cpp` in `realm_server_tests`.
- Window: `test_inventory_frame.cpp` in `client_ui_tests`.
- Database, and the next character entering while the last one is being saved, and the loot option for both: the E2E scenario `realm_bags.lua`.
