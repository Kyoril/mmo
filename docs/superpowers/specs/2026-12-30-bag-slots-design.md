# Purchasable bag slots and realm bags: design

Status: approved by the user on 2026-12-30. Size: a project.

Marks used below: **(user)** was decided by the user, **(proposal)** is our call and can be corrected.

## Intent

Characters have exactly four bag slots today. Players should be able to grow their inventory, and to pass items between
their own characters without mailing them. Bag slots are also something the project could later sell to finance itself, so
buying one must not be tied to gold for ever.

## Goals

- A character buys additional bag slots, one after the other, until all are unlocked. **(user)**
- **Realm bags** (German: Realm-Taschen): bag slots, bought the same way, that belong to all characters of an account on this realm. A bag in such
  a slot and everything in it is there for whichever of these characters is played. **(user)**
- Slots are bought with a plus button at the bag slots in the inventory window. **(user)**
- Sorting never moves an item between the character's bags and the realm bags. It sorts each kind for itself. **(user)**
- The inventory scrolls vertically once it would be higher than a certain height. **(user)**

## Non-goals

- A premium currency, a shop or any real-money payment. **(user)** Design note for later: a slot may have several prices, and the
  player chooses whether to pay with gold or with another currency, so that nobody has to spend money. **(user)**
- Bags shared between realms, or between players (a guild bank would be a service of its own).
- More bank bag slots.

## Anti-goals

- An item is ever duplicated or lost, whatever crashes.
- The realm bags fill up without the player putting something there.

## Rules

### Slots and prices

| | Slots at the start | Can be bought | Prices **(proposal)** |
|---|---|---|---|
| Character | 4 | 4 more, 8 in all **(proposal)** | 50 silver, 2 gold, 10 gold, 25 gold |
| Realm bags | 0 | 4 **(proposal)** | 10 gold, 50 gold, 100 gold, 200 gold **(user)** |

The bank's slots cost 10 silver, 1, 10 and then 25 gold each (`GetBankBagSlotPrice`). Gold is paid by the character that is being played.
The server decides price and order; the client only names the kind of slot and the number it expects to get, so that a double click does not buy two.
A purchase needs a living character that is in the world, and no NPC.

### What may go into realm bags

- Only items that are not bound. **(user)** The server checks the `Bound` flag of the item itself, on every way into a realm slot,
  including the item that comes back in a swap.
- No quest items, and nothing that is locked by a trade. **(proposal)**
- The bag in a realm bag slot must not be bound either, and putting it there does not bind it, unlike a bag slot of the character. **(proposal)**
  Only ordinary bags, no quivers. **(proposal)**
- A bag can only be moved into or out of a realm bag slot while it is empty, as everywhere else today.
- An item equipped straight out of a realm bag is bound as usual. What was worn before goes into the character's own bags; without room
  there, nothing happens and the player gets the normal "inventory full" message. **(proposal)**

### How realm bags take part in the game **(proposal)**

- They can be reached everywhere, not only at a bank.
- Loot, quest rewards, purchases, mail and crafted items never go there on their own, not even onto a stack that has room.
- Items there count as owned: for recipes, reagents and quests, and they can be used, sold, mailed and traded. What is consumed is taken from the
  character's own bags first, then from the realm bags, then from the bank.
- Quests: another character may have changed the realm bags in the meantime, so quests that ask for items are evaluated anew whenever a
  character enters the world. A finished quest can become unfinished again, and the other way round. Handing in a quest checks all required
  items before it takes the first one; today it takes them one by one and can stop halfway.
- An item with a carry limit counts in the realm bags too. If a character is above the limit because another one stored such an item, it keeps
  everything and cannot get more.
- Right-clicking an item moves nothing between own and realm bags. Dragging does. With the bank open, right-click deposits from both, and
  withdraws into the character's own bags.
- Deleting a character does not touch the realm bags. Deleting the account does.

### Sorting

One button. The server sorts the character's backpack and bags as today, and the realm bags as a second, separate group. Stacks are
merged only within a group. If one group cannot be sorted, the other still is.

## Approaches

- **A, chosen (user): part of the character's inventory with a storage of its own.** The world node loads the realm bags with the character
  into their own range of slots, as it does with the bank. Moving, stacking, tooltips and prediction use what exists. What it costs: the
  account has to be locked until the previous character is written.
- **B: a service on the realm that owns the items.** Every move would be a request, and every move between own and realm bag a handover between two
  processes. That is right for what several players share, which is the rule in [realm-services.md](../../realm-services.md), but only one
  character of an account is ever online. Not chosen: more work and more ways to lose an item, without a gain.

## How it works

### Slot numbers

The four bag slots (19 to 22) are followed directly by the backpack, and existing numbers must not move: they are stored in the database
and used by the client. So the new slots follow the glider slot (86), as the glider slot itself once followed the buyback range:

- character bag slots 5 to 8: 87 to 90
- realm bag slots: 91 to 94

Their content is addressed as for every bag, `(bag slot << 8) | slot`. The guid fields and the two counters of unlocked slots are appended at the
end of the player fields, visible to the owner only.

`InventorySlot` gets the new categories, and the lists of the carried bags in `Inventory::ForEachBag` and `SlotManager::ForEachBag` become
one shared list. Realm bags are *not* in it, so nothing is stored there by itself. Every place that asks for `IsBag`, `IsBagPack`,
`IsBagBar`, `IsCarried` or the bank equivalents has to be looked at once: roughly 40 in the server, and the client's cursor, item handles,
script API and bots, which partly have their own constants.

A locked slot refuses every item on the server, whatever the client shows.

### Storage

Additive migration on the realm database:

- `characters.extra_bag_slots`
- `character_extra_bag_items`: like `character_items`, for everything in slots 87 to 90 and in the bags there
- `account_bags`: account, unlocked realm slots, and which character holds them
- `account_bag_items`: like `character_items`, by account

The extra character bags have a table of their own on purpose. A server build from before this change deletes and rewrites all
rows of `character_items`, so after a rollback of the nightly it could destroy what it does not know. It never touches the new tables.

One save of the inventory writes all three item tables in one transaction. A move between own and realm bag is therefore stored completely or not at
all. The number of slots and the character's money are written in one transaction too, by the save of the character, which is
ordered right after a purchase.

### Who has the realm bags

Two safeguards, because this is where items could be duplicated:

1. **Directory.** It already decides which session may use a character, on all workers, and gives it on only when everything is written, also
   what a world node still keeps after a lost link. That is enough: before a worker loads a character, it claims the character that had the realm
   bags last, makes the new one the holder and gives the old one back. It never holds both, so two logins cannot block each other. The Directory
   itself does not change, and a restart of the hub is covered as well, because the holder is in the database.
2. **Database.** The holder is stored in `account_bags`. The save of the character (it contains gold and unlocked slots) and the save
   of the inventory write nothing at all if another character is the holder, not even the character's own items, because half of a move is a duplicate.
   It is handled like an outdated session today. The holder is compared by character only. The session number stays the business of `CheckSession`:
   it is raised once more before saves that a node kept are written, and those must still be accepted. Quests and pets are saved as today.

What the player notices: normally nothing. If the previous character is still being written, entering the world takes a moment. After 15
seconds it fails, as today, but with a message of its own ("Your last character is still being saved, try again in a moment"); today the player only gets the
general "could not enter the world". This also holds for other characters of the account after
the crash of a node. **(proposal)** There is no way in without the realm bags.

A change of shard or node hands the realm bags over with the rest of the inventory. The holder stays the same.

### Buying

One packet for both kinds, with a result as for the bank's slots. Price and payment are separate from unlocking: one function names the price of the
next slot, one takes the payment, one unlocks. That is all the preparation for another currency; no currency type is
introduced now. Prices are constants next to `GetBankBagSlotPrice`, used by server and client.

Packets and player fields change, and so may what realm and node exchange: bump the protocol versions as `CLAUDE.md` describes.

### Inventory window

```
+-- Inventar ------------------------ [Sortieren] [x] --+
|  [ Suche ........................................ ]   |
|  Taschen   [B][B][B][B][B] [+]                      ^ |
|  [ ][ ][ ][ ][ ][ ][ ][ ]                           # |
|  [ ][ ][ ][ ][ ][ ][ ][ ]                           # |
|  [ ][ ][ ][ ][ ][ ][ ][ ]                           | |
|  Realm-Taschen   [B][B] [+]                         | |
|  [ ][ ][ ][ ][ ][ ][ ][ ]                           | |
|  [ ][ ][ ][ ][ ][ ][ ][ ]                           v |
|                                  12 G  40 S  7 K      |
+-------------------------------------------------------+
```

- Two sections with a heading, first the character's, then the realm bags. Each has its bag slots in a row and its items below.
  **(proposal)** Today's column at the left edge would be higher than the window with up to 12 slots.
- The plus button stands behind the last unlocked slot of each section. Its tooltip names price and effect. A click asks for confirmation with the
  price. Without enough gold it is greyed out and the tooltip says so. It disappears when all slots are unlocked.
- Without any realm slot the section shows its heading, the plus button and one line that explains what realm bags are.
- The window grows with its content as today, up to 10 rows of items or what the screen has room for, whichever is less. **(proposal)** Beyond that, both sections
  scroll together. Title, search and money stay in place. The mouse wheel works everywhere over the items. The scroll bar only shows when needed.
- The scrolling follows the bank window: a fixed number of buttons moves over the list of slots. The position survives an update of the inventory.
- Search covers both sections. An item that may not go into a realm bag shows the reason in the error line.
- All texts in all locales. German name: Realm-Taschen.

The look is checked with `ui_test` and shown to the user before the rest of the window is finished.

### Tutorial

The tutorial explains both kinds of bags (user, 2026-12-30), with two hints of the existing kind, once per account:

- **Bags:** when the inventory is open for the first time after the guided start. Bags go into the free bag slots, the plus button buys more slots.
- **Realm bags:** afterwards, at least 20 seconds later, while the inventory is open. All characters on the realm use what is in them, slots are
  bought with the plus button, and bound items and quest items stay out.

Closing the window hides a hint without completing it, so it comes back the next time.

## Tests

- **Unit (`game_server_tests`)**: locked slots; bound and quest items on every way into a realm bag (move, swap, split, sort, equip); nothing is stored
  there by itself; two groups when sorting; order of consumption; item quests after another
  character changed the realm bags; handing in a quest with one of several items missing; purchase with too little gold, at the limit and repeated.
- **Unit (`realm_server_tests`)**: the Directory's claims with two characters of an account, on two workers and with a node that keeps saves; a save by a character that is no longer the holder; saves a node kept are
  still written after the session number was raised.
- **UI (`client_ui_tests`)**: slot list and scroll limits.
- **E2E**: one scenario, because it needs real persistence: buy a realm slot, put a bag and an item in, log in with a second character, take the item
  out, return to the first one, and it is gone there. First look for an existing scenario that can take this.

## Order of the work

1. Slot categories and additional character slots, storage included
2. Realm bags: storage, holder, Directory
3. Rules, sorting and purchase
4. Inventory window and texts

It is merged as one branch when all of it works, since a merge to `develop` reaches players the next morning.

## Left to the builder

Names of classes, packets and fields, the layout of the messages between realm and node, the exact split of the slot categories, and how the
client's constants are brought together.
