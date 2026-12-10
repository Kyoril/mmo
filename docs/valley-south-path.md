# The valley's south path (quests 110–120)

The south way from Briarwatch through the woods to Old Tam's ferry, for levels 5 to 7. The region
concept is [the valley concept design](superpowers/specs/2026-12-08-falwyn-valley-concept-design.md);
the people and places are in [the world bible §3.14](world/bible.md). The guard test
`tools/tests/test_valley_south_data.py` keeps the rules below true.

## The quests

| Quest | Name | Giver → ender | Mechanic | Where |
|---|---|---|---|---|
| 110 | Timber for the Builders | Thalric Stonehammer (36) → Aldo Fennick (202) | conversation, leads into the woods | Briarwatch → woodcutters' stand (−217, 748) |
| 111 | Counted Logs | Aldo (202) | armband drop (item 250) + chalk the Stolen Timber Pile (object 40) | thieves' camp (−270, 810) |
| 112 | The Cart Must Roll | Berrin Fennick (203) | escort with ambush (2 × Red-Band Waylayer 214) | trail → wood cart (−152, 700) |
| 113 | Before the Wind Turns | Hobb Sootwell (201) | cover 3 Smouldering Heap Vents (object 41) | Charcoal Clearing (−195, 815) |
| 114 | Too Many Tusks | Garth Holloway (204) | kill 6 Thicket Boars (208) | woods along the trail |
| 115 | Snares in the Thicket | Garth (204) | spring 5 Poacher's Snares (object 42) | thickets north and south of the Hunter's Lodge |
| 116 | A Light on the Water | Dunstan Rowe (205) | light Dunstan's Lantern (object 43): two waves of poachers, then Wenlow Crake (215) | Backwater Jetty (−190, 962) |
| 117 | Mallow and Feverfew | Elspeth Mallow (206) | gather 5 Mallow Roots (object 44) + 4 Feverfew (object 45) | shore by the hut, slope south-east of it |
| 118 | The Stones Remember | Elspeth (206) | touch the Moss-Grown Hearthstone (object 46) | Old Stone Ring (−82, 1076) |
| 119 | Sweethearts in the Wood | Lark Dunmore (207) | lead 3 Wandering Sows (213) home with Lark's Turnip Sack (item 253) | woods east of the pasture → pasture (−188, 652) |
| 120 | Eel for the Ferryman | Dunstan (205) → Old Tam Carrow (139) | deliver the Smoked Backwater Eel (item 254); Jory rows the player across | Backwater Jetty → west ferry landing |
| 121 | Across the River | Old Tam (139) → Goodwife Hesper Wainbrook (133) | conversation: the second way onto the west bank | west ferry landing → Wainbrook Farm (−712, 562) |

Chains: 110 → 111 → 112 (the Fennicks), 114 → 115 (Garth), 117 → 118 (Elspeth), 116 → 120 → 121 (Dunstan to
the ferry, Old Tam on to the Wainbrooks). 113, 114, 116, 117 and 119 are open from the start, so the woods can be walked in any order.

## Threads

- **The Thorn:** the timber thieves wear the red armband with the black thorn (q111); Aldo knows it from
  the bandits south of Oakenshire. Nothing resolves it here; it resolves in Haven at level 10.
- **The song under the barrows:** the hearthstone is warm and something hums beneath the ground (q118).
  Elspeth says the barrows are singing again and sends the player across the river with open ears.

## XP

Quest XP adds up to 6100, kill objectives (6 boars, Wenlow Crake) to about 650 more, before any
other kills on the way: enough for level 5 → 7 (6400 XP on the shared class curve), well short of level 8.
Every quest sets `rewardxp` and `rewardclassxp`.

## IDs

| Kind | IDs |
|---|---|
| quests | 110–120, 121 (entry to the west bank) |
| units | 213 Wandering Sow, 214 Red-Band Waylayer, 215 Wenlow Crake (inactive spawner at the jetty) |
| items | 250 Thorn-Marked Armband, 251 Mallow Root, 252 Feverfew, 253 Lark's Turnip Sack, 254 Smoked Backwater Eel |
| objects | 40–46 (displays 16–20 are new: log pile, coal heap, rope ring, mossy stone, daisies) |
| triggers | 204–205, 208 escort; 206 ambush; 207 wood cart reached; 209 hearthstone; 210 lantern waves; 211 Crake's yell; 212–213 sows |
| area triggers | 60 ambush, 61 wood cart, 62 pasture |
| conditions | 50 (armband drops only while q111 is open) |
| unit loot | 60 armband, 61 mallow, 62 feverfew |

## The west bank from the ferry

q121 is the second way onto the west bank, beside the bridge quest q78 at the Crossroads Inn. Everything of the Haven Road (q79–q92) can be taken without q78 except q79 and q81, which follow q78 at the inn; q80 is handed in at Wainbrook Farm whichever side the player came from. The guard test checks both.
