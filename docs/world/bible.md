# Alestia Online — World Bible (v1.1)

How the world has to look (style, light, composition, water, placement): [art direction](art-direction.md).

Version 1.1, 2026-09-28. Built from:

- the user's setting notes ([setting-notes-2026-09-27.md](setting-notes-2026-09-27.md));
- the user's **layout sketch** of Oakenshire and its surroundings
  ([reference/oakenshire-layout-sketch.webp](reference/oakenshire-layout-sketch.webp));
- the user's **continent sketch**, "Alestia — The Known Lands"
  ([reference/alestia-known-lands.webp](reference/alestia-known-lands.webp));
- the content already in the game (`python tools/world/extract_canon.py --map 0`) and the terrain itself.

Places are referenced by their atlas id in `data/world/atlas/map_0.json` (see `tools/world/README.md`).
The two sketches show **intent**, not a survey. Where a sketch and the terrain disagree about an
exact position, the terrain and the atlas pins decide; where they disagree about what exists, section 12
lists it.

## 1. How to use this bible

Every statement ends with a tag saying where it comes from:

- **[E] Established.** From the user's notes, or confirmed by the user. This is binding.
- **[C] In-game canon.** Already in the shipped quests, units, items or zones. It is binding until the user changes it. Where possible the tag names its source: `q12` for quest 12, `u41` for unit 41.
- **[?] Open.** An undecided question or a contradiction. Do not build on it without asking; section 12 lists them all.

Rules for agents:

- Agents may add **[C]** statements when they ship content, naming the quest and unit ids. Only the user promotes anything to **[E]**.
- When new content contradicts this document, stop and ask. Do not quietly pick one side.
- **Compass:** north is **−Z** and east is **+X**, as on the in-game minimap (`src/mmo_client/ui/minimap.cpp`). Review maps from `tools/world/render_map.py` are drawn north-up. Always check a direction word against the map before writing it into quest text. [C]

## 2. Identity and tone

- Alestia Online is medieval high fantasy with a grounded, lived-in feel. [E]
- The look is stylized, colourful and hand-painted, not realistic. Locations should feel distinct through colour and texture. [E]
- Local troubles drive the opening region: dangerous wildlife, banditry and kobolds. Ordinary people give places their everyday life: farmers, healers, guards, trainers. [E]
- Inspiration is the sense of place and adventure of classic MMORPGs, especially WoW Classic. [E]
- The world should feel huge, and journeys through it should keep their meaning. [E]
- The in-game tone is practical, dry and humane. People talk about work, harvests, supplies, bounties and rations. Heroism is shown as duty and competence rather than glory ("Steel is easy to swing. Duty is harder to bear." — Baldric Steelheart, q21). [C]
- Wider history and mythology are still undefined. [E]

## 3. Geography

The opening region is **Falwyn Forest** and its neighbour **Briarwatch March**, on map 0 (Alestia; directory `Development`). [C]

- The spawns cover roughly 1 km × 1.4 km (x −650..930, z −480..980).
- The sculpted terrain covers x −1090..1040, z −530..1600.
- The original terrain pages reach much further (x −2670..2130, z −3200..2130), but that land is flat and empty, at height 0. [C]
- Around them, a rough blockout of the whole continent now covers x −10670..17070, z −7470..11200 (section 3.12). [C]

### 3.0 The shape of the land (terrain and layout sketch)

A north-up overview is in `generated/world/review/oakenshire-sketch/map_0.png` (regenerate it with `tools/world/render_map.py`).

- **Oakenshire lies in a basin inside a ring of mountains.** [E] (layout sketch) The terrain has this ring. [C]
  - The basin covers about x 90–420, z 440–840, with its floor at 0–20 m.
  - The ring rises to 60–83 m, and the south-west massif to about 120 m.
- **The ring's only gap faces west, and the West Gate stands in it** (the fortress towers at x 84–109). [E][C]
  - The westward road is the main route to civilisation (Haven). [E]
  - The ring makes Oakenshire feel protected but also isolated. [E]
- **North of the ring** a plateau at about 45 m falls away to lower uplands (20–27 m) with cliff edges. [C] The sketch calls this the direction of the hunting areas. [E]
- **A river runs north–south about 600 m west of the gate**, at x ≈ −520. [C]
  - It is 30–50 m wide and about 7 m deep.
  - It has a loop at its north end (z −450), a branch east at z 50, and a shallow ford (2 m) at z 150–200.
  - Its riverbed is painted with the path splat layer; the tools ignore submerged cells when finding roads.
  - The layout sketch has this river flowing south past Haven. [E] It has no name yet. [?]
- **A lake** up to 23 m deep lies north-west of everything (x −1050..−650, z −270..80). It is on neither sketch. The user removed its atlas pin (2026-10-01), so it is not a named place. Whether it stays in the terrain is open. [C][?]
- **West of the river** the land is flat and empty, with no zone. [C] The layout sketch puts the river valley, farmlands, a crossroads inn and Haven there (section 3.11). [E]
- **East of the ring** the land is flat and unsculpted. [C] The sketch calls the east "wilder, more dangerous areas" and the west "civilized lands". [E]

### 3.1 Falwyn Forest (zone 1)

- The light forest region containing the human starting experience. [E]
- The zone covers the western lowlands: the Mirewater, the Barrowfield and the far west. Its quest content runs from level 7 to 10. [C]
- Sub-zones: **Mage Tower** (zone 5) is the Bergsee massif north of Oakenshire, see 3.15. **Greystone Pass** (zone 6) has terrain since 2026-12-30 (rock gap at 862 / −170, level ground at 931 / 52, see `docs/falwyn-ring.md`), but the zone is not painted on it yet. [C]

### 3.2 Oakenshire (zone 2, sub-zone of Falwyn Forest) — atlas `oakenshire_hub`, `forest_camp`

- A settlement near a valley pass, connected by road to Haven. [E]
- It was redesigned because the first version felt too small and too close to Haven. [E]
- The sketch shows a palisaded village in the middle of the basin. Its only exit is the West Gate (atlas `oakenshire_west_gate`). [E]
- **Around the ring** (layout sketch) [E]:

  | Place | Sketch | Atlas pin |
  |---|---|---|
  | North High Ridge | Steep and rocky, with little paths; leads to the hunting areas | `north_high_ridge`, `high_ridge_hunting_grounds` |
  | Hidden cave entrance | Small cave on the east side, not obvious. **Kobolds live inside, perhaps with a hidden treasure chest.** [E] | `hidden_cave`, at the east cliff (421, 644) |
  | Waterfall | South-east; a good landmark, with herbs growing | `ring_waterfall`, at (427, 763); no water exists there yet |
  | South Ridge | Rocky slopes, some leading to a quarry or mine. **The quarry is separate from the bandit camp.** [E] | `south_ridge_quarry`, beside the Forest Bandit tents |

  All of these pins are canon (2026-10-01). The user dropped the sketch's Old Watchtower, so the only watchtower in the region is the Kingsroad bandits' Ruined Watchtower (zone 11). [E]
- **Ring dressing** (layout sketch), to use when dressing any stretch of the ring [E]:
  - rocky outcrops and cliffs;
  - pines and dead trees;
  - small caves and mine entrances;
  - an abandoned watch post;
  - hunting camps;
  - herbalist and gathering spots;
  - ruined stone walls and an old road;
  - occasional waterfalls and streams.
- In the game, Oakenshire is the first hub (levels 1–6). [C] It has:
  - a **Town Hall** whose ground floor holds the class trainers (q3, q4, q7, q23);
  - an **Inn** run by Old Harbin, with a rat-infested cellar (q10). The shadowmancer Malrik Duskwright teaches in that cellar, and Harbin is paid to keep quiet about it (q75-q77). Guests complain of muttering and cold below the floor; Harbin blames rats (q72). [E] (2026-11-02)
  - a **west gate** held by the **Oakenshire Watch** (u46, u47);
  - a **market** east of the Inn's front steps (atlas `oakenshire_market`, placeholder) with Eliza Thorne (General Goods), Garret Blackwood (Weapons), Roland Stonehelm (Mail & Plate) and Derrick Longstride (Leather Armor). On 2026-10-16 the user had them moved here from the buried old-Haven market. [E]
- Farms and woodcutters lie in the valley south-east of town, and boars trample them (q1, q5, q6). [C]
- A bandit camp lies in the woods south of town (q9, q24, q31, q33). [C]
- **Forest Camp** is where the human story begins, and the player starts there, not in a town. [E]
  - Its formal name is not settled. [E]
  - In the data, its NPCs (Farmer Haldor, Healer Mirenna, Guard Emrik, the binder Aralin the Kindling) stand at about (300, 550), just west of the Oakenshire trainers (`forest_camp`). [C]
  - **Forest Camp is part of Oakenshire.** Its atlas pin is named "Oakenshire". [E] Quest texts may still say "camp" for the NPCs' corner of town.

### 3.3 Haven (zone 3; Market, zone 4, is its sub-zone) — atlas `haven` (canon)

- A walled town and major human hub, reached around level 10. It has guards, vendors and class trainers. [E]
- **Haven lies south-west of Oakenshire, at the end of the river valley.** [E] It is reached by the Haven Road (section 3.11), with the river passing on its east side.
  - The town WMO `Models/Haven/Haven_Town.hwmo` stands at (−689, 1025). Its north gate (z ≈ 950) faces the harbour bridge. [C]
  - Layout, north to south: the north gate, the **lower court** with four market stalls (z ≈ 976), stairs up to the **upper square** with the summoning stone (−689, 1020; the runestone Oakenshire uses, replaced the plaza brazier 2026-10-24) and the main street between the inn (west) and the Haven Exchange bank (east), the fountain (−689, 1035), a curved terrace, and the Keep (z ≈ 1060+). [C]
- **Its story** — the harbour the sea left, who rules, the six quarters, the main story — is in section 3.16. [E]
- **People of Haven** (populated 2026-10-24): [C]
  - The **Haven Watch** under Watch-Captain Corwin Ashby (u98, gives q73) at the north gate; Haven Guards (u97) at the gate and the Keep stairs, and two patrols.
  - Lower-court market: Tobias Wainwright (General Goods), Hilda Brandt (Weapons), Corin Hale (Mail & Plate), Wenna Thistle (Leather Armor). By day they call out their wares, with voice lines.
  - Upper square: Magister Calloran, the binder, at the summoning stone (u25; ends q73, gives q74); bankers Osric Penhallow (ends q74) and Ysolde Marrow at the Haven Exchange; Mariana Silkspun (Clothier), moved here from the buried old-Haven site.
  - Class trainers on the Keep terrace: Swordmaster Gareth Lowe, Magistra Ilyana Crest, Mother Agatha Brightwell, Duskmaster Edwin Sorrel, Ranger Tamsin Reed (u111–u115). Lowe won his post in a bet with Captain Ashby. Crest put out the inn's chimney fire on her first evening and has taught since. Mother Agatha was sent forty years ago to found a chapel that never got a roof. Sorrel passes for a teacher of astronomy. Reed was hired because she got through Ashby's gate unseen.
- **Day and night** (`Haven - Day/Night Routine`, trigger 116, on map 0's hour event): [C]
  - 06:00–21:00: Herald Aldous Penn, the town crier, at the fountain, and citizens about the courts.
  - 19:00–22:00: Ned Wickham, the lamplighter, walks the main street.
  - 21:00–06:00: Old Brannoc, the night watchman, walks the main street and calls 22:00, midnight, 02:00 and 04:00; two extra night patrols; two tipsy patrons sit outside the inn.
  - Services stay open at all hours.
- **The Haven inn** (populated 2026-12-29) stands on the upper square. Rosalind Tull keeps the bar inside. The old bargeman Jory Pell (u262) and the toll clerk Mabeth Crane (u263) play dice at the window, the potman Dickon Sprule (u264) serves, and a stonemason (u265) and a carpenter (u266) of the building site drink here from 21:00 to 06:00. Mabeth rules the empty column for letters with the royal seal every month. The hearth is new: the chimney was taken out in blocks after Magistra Crest froze its fire. [C]
- **The building site** (atlas `haven_worksite`, placeholder; added 2026-12-27) lies west of the north gate, between the wall and the bay. [C]
  - It shows that Haven is being rebuilt, which will take a long time. The plan on the table is the city as it is meant to be. The site stays until that city is built. [E] How that city comes into the world was decided on 2026-12-28 (section 3.16); what the builder says has to follow (section 12, item 24).
  - **Maud Ashlar**, Master Builder (u239), runs it and tells what is going on. Her stonemasons (u240, u245, u248), a carpenter (u241) and labourers (u242–u244, u246, u247) replace old masonry in the wall, dress stones, mix and carry mortar and unload a barge. They work from 07:00 to 19:00 and go home at night (trigger 383). [C]
- **Before the south gate** (atlas `haven_south_gate`, placeholder; added 2026-12-27) a few rough houses stand round two yards on the south road. Whoever comes too late for the town finds a bed, a wheelwright and a light there. [C]
  - **Hesper Dunn**, Tavern Keeper (u249), keeps the tavern and knows what people say about the ship. By day also a rope maker (u250), a carter (u251), a wheelwright (u252), a gardener (u253) and a swineherd (u254) with pigs. One of the pigs is called Mayor. [C]
- **The stranded ship** (atlas `haven_stranded_ship`, placeholder; added 2026-12-27) lies on a ridge south-west of the south gate, far from any water that could carry it. It is a large wooden ship, red-brown with remains of blue and gold, with a curled stem. A ramp leads up to its forward deck, with a view over Haven. [C]
  - Nobody in Haven knows where it came from. Some say it was there before the wall, some say it sailed on the grass. [C] What really happened is told in section 3.16. [E] Whose ship it was is open. [?]
- The remaining buried Haven NPCs at the map origin (Injured Guards of q8) are leftovers. They have to move to the new Haven, or be removed. [?]
- The Westwatch Training Yard (q21: "not far from here") stands with them. Does it move into Haven, or stay near Oakenshire as a place of its own? [?]

### 3.4 Westwatch Training Yard

- A training yard run by Armsmaster Theobald Kerrin, "not far" from Oakenshire (q21). The warrior's level-10 trial is fought in its ring (q22). [C]
- In the data it stands at about (46, −48), next to the buried Haven vendors (atlas `haven`). [C]
- "Westwatch" also names armour in the notes. [E] Whether Westwatch is part of Haven or a place of its own is open. [?]

### 3.5 Briarwatch March (zone 8) and its sub-zones

- A frontier march west of Oakenshire's west gate that is being reclaimed. [C]
  - The gatewarden's view: "Now it belongs to whoever is stubborn enough to keep it." (q25) [C]
  - Its quest content runs from level 4 to 7. [C]
- **Thalric's Camp / Briarwatch Camp** (zone 9, atlas `briarwatch_camp`, about (−60, 510)):
  - Foreman Thalric Stonehammer's work camp just beyond Oakenshire's west gate. It raises ditches and palisades (q19, q25). [C]
  - Also here: Quartermaster Harlan Pike, Scout Mirelle Voss, the soul binder Hearthkeeper Maida Thorn, and a full row of class trainers. [C]
- **Ruined Cottages** (zone 10): young wolf packs settle around ruined cottages west along the road (q26). [C] The Kingsroad Waypost also lies in this zone. [C]
- **Ruined Watchtower** (zone 11, atlas `kingsroad`): a hardened bandit gang (Kingsroad Cutthroats and Hexers) nests around the ruined watchtower on the Old King's Road (q27, q39). [C]
- **Deepwood Fringe** (zone 12): the thicker forest where the grown Forest Wolves hunt (q29). [C]
- **Marsh Edge** (zone 13): broken ground and rotten reeds where marsh ambushers lie in wait (q30). [C]

#### The green-valley concept (2026-10-18)

- The user gave concept art for where Briarwatch should go: **"Briarwatch — The Green Valley"** (`docs/world/reference/briarwatch-green-valley-concept.webp`), "woodland frontier, sheltered wetlands, connected ground-level routes". [E]
  - It looks south from above Briarwatch: the Oakenshire gate and Briarwatch camp on the left, mixed woodland with trails in the middle, the river on the right with meadows, the Old Stone Bridge and a Crossroads Inn, farmland on the far bank, and Haven on the river in the distance. [E]
- The valley was shaped after it the same day, and reworked on the user's review: rolling hills and open woodland on both banks, the river rerouted from its old straight course south of the Mirewater (it now crosses the King's Road under a four-arch Old Stone Bridge, meanders east past the river meadows and opens into a broad harbour bay with an island in front of Haven's north wall), the Crossroads Inn just past the bridge, farmsteads and gently rolling fields on the west bank, the Haven road to Haven's north gate, a woodland backwater pond, and a barrow ridge south of the ring. The atlas carries them as placeholders. [C]
- The user is fine with moving roads, atlas places and their NPC spawns to follow the concept. [E]
- The concept puts the **Mirewater backwater** in the woodland south of the road and a **barrow ridge** far to the left of the view. In the game the Mirewater (q44–q47) and the Barrowfield (q48–q53) lie north-west of the road. The pond and the ridge exist now, but the quests have not moved. [?]

### 3.6 The Old King's Road / Kingsroad — atlas `kingsroad_waypost`, `kingsroad`

- The old road running west from Oakenshire's west gate through Briarwatch March. [C]
- Wayfarer Captain Aldric Vane holds the **Kingsroad Waypost** on it, a house with a stable at about (−202, 455) (q41). [C]
- **The seed wagon.** A wagon from Briarwatch was stopped east of the waypost: the harness was cut, a crate marked with a chalk thorn, a shuttered lantern left behind (q135). The marauders pass word of every wagon by three signal lanterns to the ruined watchtower at (−283, 402) (q136). [C]
- **Lorcan Vetch**, a former Haven carter with a thumb on the scales, counts wagons, guards and hours for them in a tally book. The crates go "to the reeds", to the Mirewater Poachers, and a small inked thorn stands beside every sum: the Thorn's mark (q137). Vane does not know what the mark means. [C]
- **The watchtower was a beacon**: when Vane was a boy it burned through every night of the harvest. Quest 138 lights it again. [C]
- **The Gale Eyrie** is a plateau south-east of Briarwatch (atlas `gale_eyrie`) that only gliders reach. The **Windwatchers** once sat on every height from here to Haven; **Isbel Rowan** is the last of them. **Murrow, the Queen of the Gale**, a crow as big as a house, nests at its far end. Eleven years ago four Windwatchers went against her, and Isbel alone came back (q140, q141). [C]
- **The Falconer's Ledge** (atlas `falconers_ledge`) is a hidden glider ledge north of the road. Nobody remembers the falconer. [C]
- The road "belongs to the King" and its wagons carry the King's seal (q42, q43). [C] See section 4 on the King.
- The road painted on the terrain runs from the West Gate west past Briarwatch Camp and the Kingsroad Waypost, then north-west to the river at (−495, 355). [C] A house and two piers stand at that crossing. The atlas traces it as `old_kings_road`.
- The layout sketch calls the first stretch beyond the gate the **Forest Road**, and has it reach the river at the **Old Stone Bridge** (atlas `old_stone_bridge`). [E]
- **The Westroad is Oakenshire's road from the town through the West Gate** (atlas `westroad`). Beyond the gate it continues as **the Old King's Road** (atlas `old_kings_road`) to the river. Both are canon. [E] The sketch's "Forest Road" is that stretch beyond the gate.
- The user drew the Northroad north from about (−56, 408) towards (−24, 116), the old Haven site. Where it leads now that Haven is in the south-west is open. [?]

### 3.7 The Mirewater — atlas `mirewater`, `mirewater_camp`

- A marsh north-west of the Kingsroad Waypost (the quest text says "southwest"; see section 12). [C]
- Expedition Leader Maren Duskvale charts the old causeways from a camp at about (−330, 230) (q44). [C]
- Its dangers: dog-sized **Bog Rats** hunting in packs (q45), **Mire Prowlers** that mark territory with musk (q46), and **Mirewater Poachers** who buy bandit plunder and lay snares (q43, q47). [C]

### 3.8 The Barrowfield and the Barrowfront — atlas `barrowfield`, `barrowfront`, `barrowfront_camp`

- Old grave mounds west of the Mirewater (q48). The mounds are "older than the kingdom" (q48). [C]
- **Barrowfront Camp:** Chaplain Osric Dawnmere's palisade camp at about (−436, 262), with Scout Brialla Fenn, a soul binder and a row of class trainers. [C]
- The dead walk here:
  - **Risen Laborers**: causeway builders from a hundred years ago (q49);
  - **Barrow Skeletons**: honed into weapons (q50);
  - **Gravebound Cultists** ("gravespeakers"): they sing the dead up with bone fetishes (q51, q52, q64).
- They serve **Barrow-King Morthas**, a warlord buried under the greatest mound four centuries ago (q53). [C]
- The whispering under the mounds comes from **The Hollow Choir** (map 1), whose stair lies beneath the ruined abbey east of here (q133, section 3.9). [C]

### 3.9 The Hollow Choir (map 1, group dungeon)

- A crypt beneath a ruined abbey. [C] It is the "dungeon beyond the forest line" planned for the opening slice. [E]
- **The people:** the sexton **Edwin Ashcombe** (u221) stands at the west arch and buried every brother of the house. **Brother Oswin** writes the names down in the Hall of Vigil, **Sister Mereth** mourns them beneath the cloister, **Cantor Veyr** sings them in the apse. Their seals bar the way to Veyr. [C]
- **The red thread** (user decision, 2026-12-22: Edwin is the centre): the brothers once sang each name in the burial registers, for the dead. Since the abbey fell, they sing the names of people who are still alive. Veyr was buried before he had finished his last tune. The gravespeakers in the Barrowfield hum that tune, and its last four bars are heard at night (q133). Edwin finds his own name in Oswin's handwriting (q123). [C]
- **The bell:** it lost its rope, and still counted the guards at Oakenshire's gate and one more (q122). In the evening, from 20:00 to midnight, it strikes a minute late and once too often: nine strokes at eight o'clock (triggers 222–226, heard within 230 m of the tower). When Edwin is told that Veyr is silent, it strikes once: "That was for him." (trigger 227) [C]
- **The quests**, all given and ended by Edwin unless noted: [C]
  - Two ways in: Gatewarden Elias Rook (q122, level 9) or Chaplain Osric Dawnmere after the barrow king (q133, level 10).
  - Alone at level 9: the three registers in the cloister (q123); then eight Oathbound Remains, who turn to face the door (q125), and four grave lamps (q126).
  - With a group at level 10, after q123: Oswin (q124), Mereth (q134) and Veyr (q59), to be taken together for one run. q59 offers the Choirbinder's Sash, the Reliquary Bracers or the Sexton's Gloves.
  - After q59: the dailies q60, q61 and q62. Whoever brought the tune from Osric (q133) also takes his sheet back to him (q127).
  - After q59 as well, the way to the fourth book: the three pieces of a key (q128), wax and iron for it, brought to Magister Calloran in Haven (q129), the right note from the middle stone of the Old Stone Ring (q130, given by Calloran), then Prior Wystan (q131) and the daily q132.
  - q57 and q58 have no giver any more. Whoever still carries them hands them in to Osric.
- **The fourth book** (user decision, 2026-12-22): the abbey kept four registers, not three. The fourth belonged to **Prior Wystan** (u225), and the names in it were written down *before* the people died. Oswin, Mereth and Veyr locked him into the scriptorium with his book and divided the key among them. Its last page is torn out, and the hundred before it are in a hand Edwin does not know: "They are older than the abbey" (q131). Whose hand that was is open. [C]
- **The grounds:** Oathbound Remains, two Abbey Sentinels and an Ashen Chorister keep the reed pools, the switchback and the lawns around the church. A few of the Remains walk a round, the others stand and look at the door (level 9–10; the Sentinels are elites and stand away from the registers and the lamps). [C]
- The ruined bell tower overlooks a path north-west of Oakenshire. [E] The path leaves the Old King's Road at (59, 498), runs between the reed pools and climbs a switchback to the west arch. The pin (`dungeon_entrance`) stays at (103, 346) on the plateau edge. The portal lies across the court at (140, 345). [C]
- **What a pilgrim passes**, from the road up: the **pilgrims' gate**, a broken arch over the path just past the fork (57, 486), with a lantern on each side; the **reed pools** left and right of the path (z 335–400), with a few old graves sinking at the water's edge; the switchback between walls of pale limestone; the court with the west arch. Looking back through the arch, the view stays open over the hollow to the west. [C]
- **The churchyard** lies around the church: a few rows on the narrow north lawn, most of the graves on the south lawn, with a low broken wall. The stones face east, as the brothers were laid. An alley between the rows leads to a taller monument with candles. [C]
- **The nave** has lost its roof, and the portal building closes its west end. The way in is through a fallen window of the apse, over two slabs; inside, an aisle bends around a fallen arch to a small altar where candles still burn. Nobody says who lights them. [C]
- The name fits an abbey: a choir is the part of an abbey church where the monks sang. [?]
- The stair lies beneath the abbey's broken choir. [C]
- Who first cut the stair beneath the choir is still unknown. [?]

### 3.10 The wider world: Alestia, the Known Lands (continent sketch)

- The continent sketch is titled **"Alestia — The Known Lands"**. [E]
  - Its legend reads: "A world of ancient realms, forged by light, shadow and time. From the high peaks of the North to the sunlit shores of the South, nations rise, empires fall, and legends endure."
  - So Alestia names the world, or at least its known lands. The map shows one large landmass with islands. [E]
- **Oakenshire and Haven lie near the centre of the landmass**, in green, wooded country crossed by rivers and roads. [E] Falwyn Forest is not labelled on it. [?]
- The sketch's scale bar reads 0–200 miles, which makes the landmass roughly 1,400 miles across. The game compresses distance heavily: Oakenshire to Haven is about 60 miles on the sketch and 500–1,000 m in the game. How that compression works is open. [?] The map 0 blockout (section 3.12) uses about 17.7 m per sketch pixel, so the sketch's 200 miles become about 4.9 km.

| Region | Position on the sketch (relative to Oakenshire) | Look |
|---|---|---|
| Whispering Woods | Just north | Dense forest |
| Frostward Peaks | Far north | Snow-capped mountains |
| Stonehelm Clans | North-east | Mountain realm |
| Ironspine Wastes | North-east, below the Stonehelm mountains | Brown badlands |
| Dawnbreak Plains | East | Open golden plains |
| Emberreach | Far east, across the water | Volcanic land with a dark fortress |
| The Blackmoors | South-east | Dark moorland |
| Silvermere | South, below Haven | A town or city with a fortress |
| Sands of Korash | Far south | Desert with a fortress city |
| Greenvale Forest | South-west | Forest |
| Valemarch | West | A realm with a fortress |
| Westerfell | Far west | Hills with a fortress |
| The Silver Sea | North-west | Sea |
| The Shattered Sea | North-east | Sea |
| The Trade Sea | South-east | Sea |
| The Sunset Sea | South-west | Sea |

All entries are [E] from the continent sketch.

- The legend on the sketch distinguishes major cities, cities or towns, fortresses, points of interest, roads, rivers and borders. [E] Which markers are which is not readable at this size. [?]
- A possible expansion order was discussed: Heartlands → Northern Mountains → Far Coast → a foreign kingdom → an unknown continent. This is not established. [?] On the continent sketch:
  - the Heartlands would be the central lands around Oakenshire and Haven;
  - the Northern Mountains would be the Frostward Peaks or the Stonehelm Clans;
  - the unknown continent would lie beyond the four seas.
  This mapping is a suggestion. [?]

### 3.11 The river valley and the road to Haven (layout sketch) — atlas `old_stone_bridge`, `river_valley`, `farmlands_and_hamlets`, `crossroads_inn`, `haven`, road `haven_road`

The sketch numbers the stops beyond the West Gate [E]:

1. West Gate — Oakenshire
2. Forest Road
3. Forward Outpost, north-west across the river
4. Old Stone Bridge
5. River Valley, where the views get wider and the terrain softer
6. Farmlands and Hamlets
7. Crossroads Inn
8. Haven Road (south-west)
9. Haven (major city)

On the map [C]:

- Stops 1, 2 and 4 match what exists: the gate, the painted road and the river crossing.
- Stops 5–9 were shaped with the green valley (section 3.5) and hold quests since 2026-11-12 (section 3.13).
- Stop 3 matches no existing camp west of the river. Briarwatch Camp (Thalric's work camp) and Barrowfront Camp (Osric's palisade, on the east bank) are the nearest candidates. [?]
- Today the quest levels rise from the gate westward: Briarwatch March is 4–7, the Mirewater 7–8 and the Barrowfield 8–10.
- The valley beyond the river is the approach to Haven. It was built as a second level 6–10 route beside the Mirewater and the Barrowfield, not as a level 9–11 zone (section 3.13). [C]

The sketch's side view reads, from west to east: Haven, the valley, Oakenshire, the mountain ring. It is labelled "civilized lands ← main road through the valley → wilder, more dangerous areas". [E]

#### The jug at the Crossroads (side story without a quest, 2026-12-29) [C]

Three inns each know one part of it, and only the player hears all three:

- **Oakenshire.** Old Harbin never wipes one line off his slate: eleven beers, Ewan Tarrow, eleven years old. The weaver Nessa Thrale (u255) knew the brothers as boys. The peddler Tamsel Birch (u258) walks between the inns and noticed that they all have the same name in them.
- **The Crossroads Inn.** The chair by the fire stays free. Ewan ate his last soup there. His brother, the carter **Wat Tarrow** (u259), sits beside it and leaves one jug of Wainbrook cider there from every cask he takes to Haven.
- **Haven.** Rosalind Tull has counted one jug too few for eleven years. Who tells her about the chair learns that Ewan used to sleep in the room above the stairs.

**Ewan Tarrow** was one of the four Windwatchers who went against Murrow (section 3.6), and the friend Isbel Rowan built the glider for (q141). None of the innkeepers knows more than that he did not come back.

Other people of the two inns: the barmaid Bryn Colley (u256) and the woodcutter Dunstan Rook (u257) in Oakenshire; Marta Coldwell's daughter Lina (u260) and the mapmaker Osk Fennimore (u261) at the Crossroads. Osk's old harbour charts show ships where cows graze, a hint at section 3.16.

### 3.12 The continent blockout on map 0 (scale study, 2026-10-01)

The continent sketch is laid over map 0 as a rough blockout, so that the size of the world can be judged in game. It is a scale study, not finished land: coastlines follow the sketch, heights follow a rough profile per region plus noise, there are no rivers, roads or textures, and the new land has no navmesh. [C]

- **Anchor:** the sketch's Oakenshire pin sits on the Oakenshire town hall (atlas `oakenshire_hub`). [C]
- **Scale:** about **17.7 m per sketch pixel**. The distance from Oakenshire to Haven on the sketch, compared with the canon Haven pin, implies 21.3 m. That would push Emberreach past the east edge of the 64 × 64 page grid (34 km), so the largest scale that still fits was used. [C]
- **Size:** the page rect is 12,18 to 63,52: 52 × 35 pages, or 27.7 × 18.7 km. The landmass is about 26 × 17.5 km, roughly the size of a classic WoW continent. Walking across it at 7 m/s takes over an hour. [C]
- **Pages:** 1,096 new land pages and 261 ocean pages, in a one-page ring around the land. The 66 existing pages were not touched. The new land falls smoothly to height 0 within 1.5 km of them, so the seams match. [C]
- **Ocean:** ocean water (type 2, `Worlds/Water_Ocean.hmat`) at −0.5 m. The coast sits at +1.5 m; the sea floor falls to about −48 m. Open sea beyond the ring has no pages. [C]
- **Heights:** the Frostward Peaks reach about 360 m; the heartland plains lie at 0–20 m. [C]
- **The sketch's Haven** lands at about (625, 1607), about 1.45 km east of the canon Haven pin (−781, 1249). The canon pin wins; the blockout keeps Haven's zone at the pin. [C][?]
- **Regenerate** with `py -3.14 tools/terrain_gen/alestia_blockout.py`. Review maps are written to `generated/terrain/alestia/`. [C]

New zones (atlas placeholders; each is a top-level zone on map 0 with duelling allowed). The heartland around Oakenshire and Haven uses Falwyn Forest (zone 1). The new zones were painted onto the new pages only. The existing pages keep their zones. [C]

| Zone | Id | | Zone | Id |
|---|---|---|---|---|
| Whispering Woods | 14 | | The Blackmoors | 20 |
| Frostward Peaks | 15 | | Silvermere | 21 |
| Stonehelm Clans | 16 | | Sands of Korash | 22 |
| Ironspine Wastes | 17 | | Greenvale Forest | 23 |
| Dawnbreak Plains | 18 | | Valemarch | 24 |
| Emberreach | 19 | | Westerfell | 25 |

Open [?]:
- Is this the right scale? It is the largest that fits one map; a larger world would need Emberreach (or more) on a map of its own.
- Should Emberreach, across the strait, be its own map?
- Zone borders, level bands and themes are placeholders.

### 3.13 The Haven Road (quests 78–94, 2026-11-12) — atlas `crossroads_inn`, `haven_road_lamps`, `wainbrook_farm`, `thistledown_farm`, `valley_cottage`, `thornhand_landing`, `gate_island`, `haven_trading_basin`

The level 6–10 route west of the river, from the Old Stone Bridge down the Haven Road into Haven. The quests, their mechanics and the open points are in [docs/haven-road-quests.md](../haven-road-quests.md). The new atlas places are placeholders. [C]

- **The Crossroads Inn** stands just past the Old Stone Bridge, where the Haven Road turns south (q78). [C]
  - Marta Coldwell keeps it. A waystone stands before it; Waykeeper Tomas Reedley binds souls to it ("Four roads meet at this stone").
  - **Road-Warden Petra Lowell** of the Haven Watch keeps the road from here: "one sword and forty miles of lamps" (q78). The Haven Watch, not the Oakenshire Watch, answers for the road west of the river.
  - **The road is lamp-lit** from the inn to Haven. Pip Wickham, nephew of Haven's lamplighter Ned Wickham, is meant to light the posts down to Wainbrook Farm every evening (q80).
- **The Old Stone Bridge has no toll.** "The King's road has no toll and never had" (q79). A man called Brask took one at its east end "for the King", with two thugs. [C]
- **Wainbrook Farm** (Odell and Hesper Wainbrook) lies west of the road, a little south of the inn, with corn and turnip fields west of the house. It sends a cask of cider to the Haven inn every week (q82, q86). **Thistledown Farm** (the widow Annis Thistledown; her husband Bram is dead) lies south of it (q89). These are the valley farms that feed Haven (section 12, item 19). [C]
- **Dusklings in the fields.** Furrow Dusklings roam the Wainbrook fields by night and are gone by day. They did not come by themselves: someone buried **dusk-lures** there — charred wooden tokens with a black thorn burned in — to frighten the farmer into selling the fields by the river (q83–q85). The largest thing they drew was **Harrow, the Field-Haunt**. [C]
- **Old Tam Carrow**, a ferryman of forty years, lives in the cottage in the River Valley and knows every boat on the river by the sound of its oars (q87). [C]
- **Thornhand Landing**: smugglers put in on the west bank where the river turns for the harbour, under Bosun Kerrick. They sink marked crates off the bank, to be lifted later. The crates carry the King's seal and were stolen on the Old King's Road (q87, q88; compare q43). [C]
- **Gate Island** is the rock in the river before Haven's north gate, between the two bridges. Harbourmaster Lysa Fairwind keeps her office there and gets the Watch's weekly road report (q81). [C]
- **The Haven Trading Basin** is a half-built quay west of the gate bridge, outside the wall, without lamps (q92). [C]
- **Ambrose Tallow**, chandler, kept a stall in Haven's lower court for eleven years and was the Thorn's purse (section 4). He ran for the Trading Basin when confronted and was brought down there; his ledger went to Watch-Captain Ashby (q90–q92). The game still shows him at his stall for players who have not come that far. [C]
- **The waystones hum.** Magister Calloran says the summoning stone and every waystone on the road sound one long note, which carries a bound soul home; the stone at the Briarwatch camp sounds a quarter-tone flat because the dead of the Barrowfield are "being sung to" (q93). [C] How soul binding works beyond this is open. [?]
- **The causeway builders had names.** Chaplain Dawnmere found forty-three of them on tally sticks; Mother Agatha Brightwell reads them at evening bell in Haven's chapel (q94). Haven has a chapel and a bell. [C]

### 3.14 The valley concept: "The world opens up" (2026-12-08) — atlas `east_ferry_landing`, `west_ferry_landing`, `charcoal_clearing`, `hunters_lodge`, `backwater_fishers`, `backwater_herbwife`, `old_stone_ring`

The region concept for the valley between Oakenshire and Haven is
[docs/superpowers/specs/2026-12-08-falwyn-valley-concept-design.md](../superpowers/specs/2026-12-08-falwyn-valley-concept-design.md).
The user approved it on 2026-12-08.

- **The first ten levels are one arc in three steps:** sheltered (Oakenshire), the world opens up (the green river valley that feeds Haven), civilisation (Haven). [E]
- **The valley is alive, bright and everyday.** Its troubles are local and ordinary. It is not a broken land to be reclaimed; that idea is kept for a later, more dangerous region. [E]
- **The mystery stays at the edge.** The barrows and the abbey's bell tower can be seen from afar, and people only speak of them quietly. [E]
- **Two equal ways cross the river from Briarwatch.** The north way runs along the King's Road past the waypost and the watchtower to the Old Stone Bridge and the Crossroads Inn. The south way runs through the woods, past the backwater and across the river meadows to **Old Tam's ferry**. Both reach the west bank at about level 7. [E]
- **The existing content:** the Haven Road (q78–q92) and the Barrowfield arc (q48–q53, q56, q93, q94) stay. Briarwatch (q25–q30, q41, q54, q55) and the Mirewater (q42–q47) are replaced by later work. [E]
- **The two threads:** the Thorn (everyday crime, resolved at level 10 in Haven) leaves early clues on both ways. The song under the barrows is teased by a stone ring at the woodland edge and leads back to the abbey above Briarwatch and into the Hollow Choir. [E]
- The south way's new places (ferry landings, Charcoal Clearing, Hunter's Lodge, Backwater Jetty, Herbwife's Hut, Old Stone Ring) are placeholders until the user confirms them. [?]
- **Old Tam moves to the west ferry landing**, beside the river. His old cottage stood about 250 m from the water. [C]
- **The people of the south way** (units 201–207). Each has a small everyday wish that a quest can grow from. Their days are told here; in the game they keep to their places, because they give quests on the main way. [C]
  - **Hobb Sootwell**, collier at the Charcoal Clearing. Thirty years of charcoal for Briarwatch's smiths and Haven's forges; few words, smells of smoke. He sleeps beside his heaps, because a heap that catches air burns a week's work in a breath. *Wish:* turf to cover a heap before the wind turns.
  - **Aldo and Berrin Fennick**, woodcutters at the wood cart on the trail. They cut timber for Briarwatch's new houses and send it by cart. Aldo counts every log; Berrin teases him for it. *Wish:* their logs keep vanishing at night (the Thorn); the cart must reach Briarwatch.
  - **Garth Holloway**, huntsman at the Hunter's Lodge. Out at first light, skinning and salting by day; venison goes to the Crossroads Inn. He hates snares, which maim more than they catch. *Wish:* thin the boars on the trail; find the poachers' snares.
  - **Dunstan Rowe**, fisher at the Backwater Jetty. On the jetty at first light, mending nets in the afternoon; pike and eel for Briarwatch. *Wish:* nets that are not his are strung across the reeds.
  - **Elspeth Mallow**, herbwife by the backwater. Gathers in the morning, brews in the afternoon; remedies for Briarwatch. She knows the old tales of the stone ring and will not go near it after dusk. *Wish:* mallow root and feverfew; and someone to look at the stones, which she will not do.
  - **Lark Dunmore**, swineherd on the pasture above the river meadows. Drives Briarwatch's pigs out at dawn and home at dusk. *Wish:* the boars from the wood keep courting her sows.
- **The south way's quests** (q110–q120, levels 5–7) are listed in [docs/valley-south-path.md](../valley-south-path.md). Two leave early Thorn clues: the timber thieves wear the red armband with the black thorn (q111) and Aldo knows it from the bandits south of Oakenshire. The stone ring's hint (q118) resolves nothing: the moss on the old hearthstone is warm and a low note hums beneath the ground; Elspeth says the barrows are singing again. The last quest (q120) carries Dunstan's eel across the river to Old Tam. [C]
- **The south way's foes:** Thicket Boars (5–6) in the woods, Hillside Wolves (6–7) on the slope east of the backwater, Backwater Poachers (6–7) on its west shore (the Mirewater poachers moved here), and Red-Band Timber Thieves (6–7) of the Thorn in a camp west of the trail. They fight only players: the valley folk, the wild beasts and the thieves leave each other alone (faction templates 14–16), so no fight starts by itself beside a quest giver. [C]

### 3.15 The Bergsee (zone 5, Mage Tower) — atlas `bergsee`, `mage_tower`, `bergsee_notch`, `bergsee_west_ledge`, `bergsee_north_ledge`, `the_needle`, `gorge_grotto`, `floating_islands`, `tower_top`, `gorge_shelves`, road `northroad_mountain`

A mountain massif north of Oakenshire with a lake in a high basin and the mage tower on its island. Design: [docs/superpowers/specs/2026-11-26-falwyn-bergsee-design.md](../superpowers/specs/2026-11-26-falwyn-bergsee-design.md). The atlas places are placeholders. [C]

- **Where:** map 0 pages 31–32 × 29–30 (x −533..533, z −1600..−533); the whole massif is zone 5 "Mage Tower", a sub-zone of Falwyn Forest. [C]
- **Shape:** a horseshoe rim around a basin ("Kessel", floor 70 m above the foreland), open only at a notch in the south. Highest point: the Westhorn at about 150 m. The rim's faces are rock (Dreamscape kit cliffs with grass on their tops); the outer slopes and the basin are forest and meadow. [C]
- **The lake** lies at 68 m. The **mage tower** stands on an island west of its centre, reached by a stone bridge from the north shore; it has furniture inside and no door leaf. [C]
- **The way in:** the Northroad continues north from its atlas end at (11.3, 171.1) as a dirt road, then as a paved mountain path up the west flank of a slot canyon, across **bridge 1** (deck 64 m), along the east terrace, back across **bridge 2** (deck 66 m) and through the notch into the basin. This path is the only way into the basin on foot. Inside, two crest trails climb to the **Westhorn ledge** (120 m) and the **North Ridge ledge** (100 m). [C]
- **Glider places** (reached only or mainly with the glider): the Needle (a rock pillar south-west of the rim, top 90 m, glide from the Westhorn ledge), three floating islands over the lake (118 / 107 / 96 m, from the North Ridge ledge's updraft), the gorge grotto (52 m, 12 m below bridge 1), the tower top (attic floor 130.5 m, from the island's updraft), and the long way down from the notch to a pond in the foothills over four landing shelves in the canyon walls (38 / 33 / 25 / 24 m): from each of the first three a jump off its canyon edge into the updraft beside it, a short climb and a glide of 55–70 m to the next; from the fourth a free glide to the pond. [C]
- **Updrafts:** area triggers 30–34, strength 8: north ledge (a glider reaches 130 m), gorge shelves 1–3 (each beside its shelf over the canyon, so landing on the shelf is not lifted), tower island (reaches 140.5 m). [C]
- What is found at the glider places, and any quests, NPCs or creatures here, are for a follow-up project. [?]

### 3.16 Haven: the harbour the sea left (story, 2026-12-28)

The story of the city that will stand on the hill south of today's town. The user decided the five points of the first
list. An agent proposed the rest, and the user approved it for this bible on 2026-12-28. **None of it is in the game
yet**, except what is tagged [C]. All new names, of people as well as of quarters, are placeholders. [?]

**Decided by the user:**

- Haven is a harbour the sea ran away from, and now it gets the sky. [E]
- The change to the air draws inventors and engineers, who build gliders. [E]
- Players can become citizens of a quarter. [E]
- The hill comes into the live world in one piece, with one update, as if it had always been there. After that the quarters open one after another. [E]
- The Reeve is the secret head of the Thorn. [E]

**Two secrets.** Only the Reeve knows that the King no longer answers, and in Haven nobody suspects that the Reeve stands behind the Thorn. Texts outside the main story may hint at both, but never say them. [E]

#### The water

- The water once stood high. The town lay on top of the hill, and each of its four terraces was a quay. [E]
- It fell in steps, and each time the town built anew one step further down. In the end only the river was left at the foot of the hill, where the Keep and today's town stand. The top grew quiet. [E]
- The high vaults with wide gates in the terrace walls were boathouses. Hulls were built in them. [E]
- The **Beacon Tower** on the hilltop was the lighthouse, and later the highest seat of the Windwatchers (q140). It is the end of a chain of fires whose first link is the watchtower of quest 138. It has been dark for eleven years. [E]
- The **stranded ship** (section 3.3) came to anchor when the water still reached the lowest terrace, and never got away. [E]
- The Mirewater and its sunken causeways are the last of the old water. [E]
- The river still has a tide at Haven (q92). [C] Since the spring there has been salt water in the well of the Keep. [E]

#### The inventors: the Skywrights

- They come because of one woman. **Master Elowen Marsh** (u216, q95–q100) on Gate Island has been jumping off things on purpose for twelve years, and the harbour calls her the Skywright, "not always kindly" (q95). [C] Since her glider flies, clockmakers, mill builders, kite makers and shipwrights without ships stand at her door. The mocking name has become the name of their guild, **the Skywrights** (German: die Himmelsschmiede). [E]
- They live in the old boathouses, which nobody has wanted for decades. They have no quarter of their own; they are found in every terrace wall. [E]
- They can be seen and heard: heaps of straw below the terrace edges, nets over the lanes, chalk marks for the longest landing. The town's rule: whoever lands pays for the washing line. [E]
- Every quarter has an opinion of them. Ropers, clothmakers and founders earn well and lose their apprentices to them, the chapel splints the bones, the orchard counts broken branches, and the carters fear for their trade. [E]
- **Two ways to fly.** The Windwatch flew long before them, with single gliders made by hand for one person each, like the one Isbel Rowan gives away (q141). Elowen calculates and draws, so that anyone can build one. Isbel knows the wind, Elowen the wings. They think little of each other, and neither gets further without the other. [E]
- **There is no magic in a glider**: ash, cloth, arithmetic (q96) and a great deal of hope (q97). Keep the tone dry and a little comic. [E]
- Elowen's quests stay the way in; after them she sends players up the hill to the boathouses. Each workshop builds differently, along the four glide values the game already has (speed, agility, lift, endurance). Glider building becomes a profession later. [E]
- The airship is their great common work. Its dock stands empty because the ship is still being built. [E]

#### Who rules Haven

- **Formally the King.** He is far away and has not answered for eleven years. [E]
- **The Reeve** (German: der Vogt) sits in the Keep and holds the seal. He writes the King's letters himself by now. [E]
- **The council** has seven chairs. Six belong to the quarters, which pay for everything and argue about everything. The seventh belonged to the shipwrights and has been empty since the last ship cast off. The Skywrights want it. [E]
- **The Harbourmaster**, by the old Town Book, is the head of Haven. The office shrank with the water. Lysa Fairwind counts barges on Gate Island and does not know it. [E]
- **The Haven Watch** does not know that its pay came from stolen goods. Neither does Captain Ashby. [E]

#### The quarters

Today's town becomes the lowest part of the city. Six quarters lie around the hill, with the High Town on top. [E]

| Quarter | People and everyday life | What players come for | A story there |
|---|---|---|---|
| **Keep Town** (today's Haven) | Watch, traders, bank, inn | First arrival at about level 10, bank, binding stone | The Reeve and the King's letters |
| **High Town** | Guild halls, the dark Beacon Tower, the yard at the airship dock | Guild houses, airship, launch place for gliders | Lighting the tower again |
| **Ropers** | Ropes, sails, boats on dry land | Glider gear, fishing | A rope somebody had cut into before the flier fell |
| **Clothmakers** | Weavers, dyers, washing in the wind | Tailoring, dyes, finish of the glider races | The blue that cost a dyer the seat in the council |
| **Founders** | Bells, brass, the clay pit | Smithing, weapons and armour | A bell nobody ordered, which strikes by itself |
| **Orchard** | Orchards, granaries, caravans from the south | Cooking, feasts, tasks in new lands | The granaries are full, the books say empty |
| **Chapel** | Mother Agatha, healers, the graveyard on Linden Hill | Healing, trials of the clerics, the thread to the abbey | Names on gravestones whose bearers are still alive |
| **Carters** | Stables, stores, the cart road | Mounts and pack animals, trading tasks | Who tells the robbers when the wagons leave |

All rows [E]. The Skywrights in between hold gliders, flying tasks and a rival whose wings look much like Elowen's stolen folio (q97). Magister Calloran gets a house at the hilltop court, and Edwin Sorrel teaches in secret in an old boathouse. [E]

#### What the city is for

- **All journeys start here.** The airship flies from fire to fire. Whoever lights the fire in a new land can fly there from Haven afterwards. [E]
- **Players belong to it.** One quarter per character, and a change is possible. A quarter gives looks and convenience, never an advantage in a fight. [E]
- **Players build it.** They bring stone, timber and cloth to the building site and the yard. When there is enough, the next quarter opens. [E]
- **Everything large has its house here:** professions, classes, guilds, trade. Small places keep the most necessary. [E]
- **Another city lies below:** walled-up quays and boathouses inside the terraces, room for a dungeon and for hidden places. [E]
- Not built yet: airship, citizenship, common deliveries, glider building and more professions, auction house, guild houses, and letters sent by quests. [C]

#### The main story: The Seventh Chair (level 10–15)

**The man who keeps Haven alive is the man who has its roads robbed.** [E]

What really happened [E]:

1. Eleven years ago four Windwatchers went against Murrow, and only Isbel came back (q141). So the Beacon Tower went dark, the end of the chain of fires over which Haven spoke with the King. Since then neither letter nor silver has come.
2. The March still pays its dues. Those are the wagons under the King's seal (q42, q43), which nobody may touch, not even the Reeve. If he broke it, everyone would know that the King is silent, and nobody would pay any more.
3. The Watch needed its pay. So the Reeve let the wagons disappear on the road, Ambrose Tallow turned the loot into money, and the Reeve paid the Watch with it.
4. Then the band outgrew him: the toll on the bridge, the lures in the fields, attacks on people who have nothing to do with the King. Now he pays the Watch and the robbers it fights.

**The Reeve, Aldwin Amberley**, is friendly, tired and thrifty. Players should like him. He even writes to thank them for catching Tallow, and half means it. In the open world he is known only by his letters and by a light in the top window of the Keep. He is met in person only in the dungeon, because all players share one city, and there he would still stand in his place after his fall. [E]

| Step | What the players do | What they learn |
|---|---|---|
| 1. **The line he did not read aloud** | Captain Ashby asks for a word without witnesses. They escort the Watch's pay chest. It is empty. | No pay has come since Tallow was caught. The Thorn Ledger (q92) names the same sum every month, always on the day before pay day. Ashby did not read that line aloud. |
| 2. **Red wax** | They look for the crates with the scraped seals (q90) and compare the wax in Tallow's shop, in the chapel and on the Reeve's letters. | Tallow never bought tallow (q90) because he poured his candles from the King's seals. Mother Agatha has lit them for eleven years. The Reeve's letters carry the same wax, but he may have bought it in good faith. |
| 3. **The empty chair** | The Skywrights claim the shipwrights' chair. The players gather the voices of the six quarters. | A fresh letter from the King forbids it. It carries the red wax. The King never wrote it. |
| 4. **The night without a watch** | Robbers attack the airship yard, and half the Watch has not turned up. Ropers, founders and carters hold the wall. The players glide from the terrace to the dock. | The Reeve did not order this. **Jessamy Sloe** leads the red armbands now and wants the whole city. (The sloe is the fruit of the blackthorn.) |
| 5. **Below the Keep** (dungeon, 5 players) | They follow the robbers into the walled-up quays: halls full of crates, old boathouses, Sloe at the end. | Behind her the Reeve sits at a table full of letters to the King. He does not fight. He asks: "You broke the purse. Who pays the Watch now?" |
| 6. **The Town Book** | They bring the old Town Book to the council and read from it. | Haven is the Harbourmaster's. The quarters pay the Watch themselves from now on, and the Skywrights get the seventh chair. The Reeve has to serve Lysa Fairwind as a clerk. Captain Vane, whose wagons were robbed, does not shake his hand. |
| 7. **The light** | Isbel Rowan comes from the Gale Eyrie, Elowen Marsh from Gate Island. The players light the Beacon Tower. | Far away in the night a second fire answers. Somebody is there. The airship goes there first. |

All steps [E]. No existing quest has to change for this. These things in the game gain a meaning [E]:

- The town crier's "By order of the Keep", and the bank that keeps everything "under the Keep's own seal": nobody ever says who sits in the Keep.
- Tallow's stall is eleven years old (q90), and Murrow beat the Windwatch eleven years ago (q141): the same year and the same cause.
- The ledger's "buyer for farms nobody wanted to sell" (q92) is the Reeve. He believes that the salt water in the well means the sea is coming back, and wants the shore for the city.
- The buyer of Elowen's folio (q97) is the Reeve too. Elowen thinks of the man in the cell. Whoever can fly can reach the King and bring back the truth.

Further threads [E]: on arrival (level 10) the Harbourmaster needs signatures from all quarters, and none wants to sign first. Six short stories, one per quarter (10–15), lead to citizenship. The salt water stays a thread for later. Recurring tasks: express post by glider, lighting lanterns, escorting wagons, races between the quarters, and a flight day with races and long flights from the terraces.

#### Still open

- Why the King is silent, and where he sits. It must be further away than Silvermere, or the traders from the south would know. Needed only once players can reach the second fire. [?]
- Whether the sea really comes back. [?]
- How long ago the water left, and what the people of Haven still know about it. Hesper Dunn says nobody knows where the stranded ship came from (section 3.3), so either it was very long ago or the town has forgotten it. [?]
- The names: Aldwin Amberley, Jessamy Sloe, the Reeve's title, the Beacon Tower and the quarters. [?]

## 4. Peoples and factions

- **Humans of Falwyn** are the playable people of the opening region. [E] Other playable peoples are open. [?]
- **The Oakenshire Watch** guards Oakenshire's gate and roads (u46, u47, q24: "Take this with the Watch's thanks"). [C]
- **Guards of Haven:** a Haven patrol was ambushed near "the eastern ridge" (q8). Haven Guard gear exists in drafts. [E]/[C]
- **The Crown / the King:** the Old King's Road, the King's wagons and the King's seal (q27, q42, q43), and a *kingdom* younger than the barrows (q48). [C] The notes called a monarchy unconfirmed. [E] See section 12. [?] The King has not answered Haven for eleven years, which only the Reeve knows (section 3.16). [E]
- **Forest Bandits** operate in the woods south of Oakenshire. They wear a **red armband marked with a black thorn** (q24), and self-taught **Bandit Mages** ("hedge-wizards with stolen incantations") ride with them (q33). [C] Bandits also ambush travellers on the western approach. [E]
- **Kingsroad bandits** are "no hedge thieves" but a hardened gang with cutthroats and hexers (q27). They are followed by bannerless **Roadside Marauders** (q136). [C]
- **Mirewater Poachers** buy plunder from the road bandits and move it through the reeds (q43). [C]
- **The Thorn** is the ring behind them. The plunder goes from the March through the reeds and down the river to Haven: **Thornhand** smugglers land it above the harbour, and a chandler in Haven's market paid for it all — bridge tolls, harbour clerks, even a buyer for farms nobody wanted to sell. "The red armbands in Oakenshire's woods were only ever the hands. This was the purse." (q92) The black thorn on the Forest Bandits' armband (q24) is its mark. [C] Its secret head is the Reeve of Haven, who pays the Haven Watch with the loot (section 3.16). [E]
- **The Haven Watch** keeps the Haven Road as well as the town, with a road-warden at the Crossroads Inn (q78). [C]
- **The Reeve, the council of the quarters and the Skywrights** of Haven: section 3.16. [E]
- **The Mirewater Expedition** (Maren Duskvale, Surveyor Wick Farrow) charts the old causeways. [C]
- **Gravespeakers** (Gravebound Cultists) sing the dead awake. Their numbers regrow ("They are not being recruited. They are being made." — q64). [C]
- **Kobolds** are an established creature group of the region. [E]
  - They live in the hidden cave in Oakenshire's ring (atlas `hidden_cave`), perhaps with a hidden treasure chest. [E]
  - The only kobold units in the data are marked OBSOLETE and are not spawned (u2, u3).
  - Their society is open. [?]

## 5. Named characters

| Name | Role | Where (atlas) | Unit | Gives / ends quests | Layer |
|---|---|---|---|---|---|
| Farmer Haldor | farmer; boars threaten his fields | `forest_camp` | 15 | 1, 5, 6 / 1, 5, 6 | [E][C] |
| Healer Mirenna | healer; sells minor potions after q2 | `forest_camp` | 16 | 2, 7 / 2 | [E][C] |
| Guard Emrik | camp guard; sends new adventurers to their trainers (but not acolytes: he knows nothing of Malrik and only sends them to look into the noises in the inn cellar, q72), and on to the west gate once Haldor's young boars are dealt with (q66) | `forest_camp` | 17 | 3, 4, 23, 72, 66 / – | [E][C] |
| Aralin the Kindling | Oakenshire binder | `forest_camp` | 24 | – | [C] |
| Baldric Steelheart | warrior trainer | `oakenshire_hub` (Town Hall) | 10 | 21, 31, 32 / 3, 31, 32 | [E][C] |
| Vivienne Emberglow | mage trainer | `oakenshire_hub` | 11 | 33, 34 / 4, 33, 34 | [C] |
| Clarissa Whiteshield | cleric trainer | `oakenshire_hub` | 12 | 8, 35, 36 / 7, 8, 35, 36 | [C] |
| Malrik Duskwright | shadowmancer trainer, in the Inn cellar | `hub_near_old_harbin` | 13 | 37, 38, 75, 77 / 37, 38, 72, 76, 77 | [C] |
| Elira Hawke | scout trainer | `oakenshire_hub` | 38 | 39, 40 / 23, 39, 40 | [C] |
| Milly Goldwyn | clothier | `oakenshire_hub` | 20 | – | [C] |
| Old Harbin | innkeeper of the Oakenshire Inn | `hub_near_old_harbin` | 27 | 10, 76 / 10, 75 | [C] |
| Lina Groveroot | herbalist; robbed on the trail south of town | `hub_near_lina_groveroot` | 26 | 9 / 9 | [C] |
| Guard-Corporal Rowan Hale | Oakenshire Watch, west gate | `oakenshire_west_gate` | 46 | 24, 54 / 24, 66 | [C] |
| Gatewarden Elias Rook | Oakenshire Watch, west gate | `briarwatch_west_gate` | 47 | 25, 122 / – | [C] |
| Edwin Ashcombe | sexton of the ruined abbey, at its west arch | `dungeon_entrance` | 221 | 59–62, 123–129, 131, 132, 134 / 59–62, 122–126, 128, 130–134 | [C] |
| Armsmaster Theobald Kerrin | runs the Westwatch Training Yard | `haven` (placeholder) | 41 | 22 / 21, 22 | [E][C] |
| Sergeant Bram Halford | veteran; final opponent of q22 | `haven` | 43 | – | [E][C] |
| Thalric Stonehammer | foreman and master builder of the Briarwatch camp | `briarwatch_camp` | 36 | 19, 26, 27, 110 / 19, 25, 26, 27 | [C] |
| Quartermaster Harlan Pike | Briarwatch supplies | `briarwatch_camp` | 53 | 28, 55 / 28, 55 | [C] |
| Scout Mirelle Voss | Briarwatch pathfinder | `briarwatch_camp` | 52 | 29, 30, 41 / 29, 30, 54 | [C] |
| Hearthkeeper Maida Thorn | soul binder | `briarwatch_camp` | 68 | – | [C] |
| Wayfarer Captain Aldric Vane | holds the Kingsroad Waypost | `kingsroad_waypost` | 62 | 135–138, 43, 44, 78 / 41–43, 135–138 | [C] |
| Wilmot Ansell | carpenter; promised four families a roof before winter | `briarwatch_camp` | 227 | 139 / 139 | [C] |
| Isbel Rowan | the last Windwatcher | `gale_eyrie` | 230 | 140, 141 / 140, 141 | [C] |
| Expedition Leader Maren Duskvale | leads the Mirewater expedition | `mirewater_camp` | 63 | 45–48 / 44–47 | [C] |
| Surveyor Wick Farrow | expedition surveyor; escort in the Barrowfield | `barrowfield` | 80 | 56 / 56 | [C] |
| Chaplain Osric Dawnmere | holds the Barrowfront Camp | `barrowfront_camp` | 64 | 49, 50, 53, 94, 133 / 48–50, 53, 57, 58, 127 | [C] |
| Scout Brialla Fenn | Barrowfront scout | `barrowfront_camp` | 65 | 51, 52, 63–65 / same | [C] |
| Lanternkeeper Edran Mosswick | soul binder | `barrowfront_camp` | 69 | – | [C] |
| Barrow-King Morthas | buried warlord; "Lord of the Sunken Barrow" | `barrowfield` | 61 | – | [C] |
| Brother Oswin | Keeper of the Vigil; writes the names | map 1 | 86 | – | [C] |
| Sister Mereth | The Mourning Voice; mourns them | map 1 | 87 | – | [C] |
| Cantor Veyr | The Hollow Choir; sings them | map 1 | 88 | – | [C] |
| Prior Wystan | Keeper of the Fourth Book; writes the living | map 1, scriptorium | 225 | – | [C] |
| Magister Calloran | Haven binder, at the summoning stone on the upper square | `haven` | 25 | 74, 93, 130 / 73, 93, 129 | [C] |
| Watch-Captain Corwin Ashby | commands the Haven Watch at the north gate | `haven` | 98 | 73, 91, 92, 95 / 90, 91, 92 | [C] |
| Osric Penhallow | banker of the Haven Exchange | `haven` | 104 | – / 74 | [C] |
| Road-Warden Petra Lowell | Haven Watch; keeps the Haven Road | `crossroads_inn` | 125 | 79, 81 / 78, 79 | [C] |
| Marta Coldwell | innkeeper of the Crossroads Inn | `crossroads_inn` | 126 | – | [C] |
| Waykeeper Tomas Reedley | soul binder at the Crossroads waystone | `crossroads_inn` | 127 | – | [C] |
| Pip Wickham | lamplighter's apprentice, nephew of Ned Wickham | `crossroads_inn` | 128 | 80 / – | [C] |
| Tollmaster Brask | took a toll on the Old Stone Bridge | `old_stone_bridge` | 129 | – | [C] |
| Farmer Odell Wainbrook | farms the fields by the Haven Road | `wainbrook_farm` | 132 | 83, 85 / 80, 83, 84, 85 | [C] |
| Goodwife Hesper Wainbrook | his wife; keeps the sows and the cider | `wainbrook_farm` | 133 | 82, 86 / 82, 121 | [C] |
| Widow Annis Thistledown | farms alone since her husband Bram died | `thistledown_farm` | 147 | 89 / 89 | [C] |
| Old Tam Carrow | ferryman of forty years | `west_ferry_landing` | 139 | 87, 88, 121 / 120 | [C] |
| Jory Carrow | Old Tam's grandson; pulls the ferry rope on the east bank | `east_ferry_landing` | 200 | – | [C] |
| Hobb Sootwell | collier; has burned charcoal in these woods for thirty years | `charcoal_clearing` | 201 | 113 / 113 | [C] |
| Aldo Fennick | woodcutter, the elder brother; cuts timber for Briarwatch | `woodland_trails` (the wood cart) | 202 | 111 / 110, 111 | [C] |
| Berrin Fennick | woodcutter, the younger brother | `woodland_trails` (the wood cart) | 203 | 112 / 112 | [C] |
| Garth Holloway | huntsman; supplies venison to the Crossroads Inn | `hunters_lodge` | 204 | 114, 115 / 114, 115 | [C] |
| Dunstan Rowe | fisher at the backwater | `backwater_fishers` | 205 | 116, 120 / 116 | [C] |
| Elspeth Mallow | herbwife; camps by the backwater in the gathering season | `backwater_herbwife` | 206 | 117, 118 / 117, 118 | [C] |
| Lark Dunmore | swineherd; grazes Briarwatch's pigs on the pasture above the meadows | `woodland_trails` (the pasture) | 207 | 119 / 119 | [C] |
| Wenlow Crake | leader of the backwater poachers; hangs a lantern on Dunstan's jetty as their signal (q116) | `backwater_fishers` | 215 | – | [C] |
| Bosun Kerrick | leads the Thornhand smugglers at the landing | `thornhand_landing` | 141 | – | [C] |
| Harbourmaster Lysa Fairwind | Haven Harbour | `gate_island` | 143 | 90 / 81, 87, 88 | [C] |
| Master Elowen Marsh | the Skywright; builds gliders and has jumped off things on purpose for twelve years | `gate_island` | 216 | 96–100 / 95–100 | [C] |
| Ambrose Tallow | chandler in Haven's lower court; the Thorn's purse | `haven`, `haven_trading_basin` | 144, 145 | – | [C] |
| Harrow, the Field-Haunt | what the dusk-lures drew into the Wainbrook fields | `wainbrook_farm` | 136 | – | [C] |
| Aldwin Amberley (placeholder name) | the Reeve of Haven; secret head of the Thorn (section 3.16) | `haven`, the Keep | not in data | – | [E][?] |
| Jessamy Sloe (placeholder name) | leads the red armbands after Tallow's fall (section 3.16) | below the Keep | not in data | – | [E][?] |
| Captain Arlen, Brakk the Redhand | draft names without a place | not in data | – | – | [?] |

Class trainers also stand at the Briarwatch camp and the Barrowfront camp:

- Briarwatch camp: Battlemage Serah Wren, Drillmaster Coren Ashfield, Sister Almira Deene, Duskscholar Veslin Marr, Trailmaster Joren Slate (u70–u74). [C] Wren warms the mortar and lights the ditches, Ashfield drills farmhands into guards, Deene bandages the builders, Slate slept under the oak before the camp came. Marr passes for a harmless old man with damp books and writes down the echoes of the dead. [C]
- Barrowfront camp: War-Adept Ilsa Corvain, Veteran Hargen Dray, Field-Chaplain Rosalind Merek, Duskcaller Nerith Vael, Pathfinder Quinn Aldery (u75–u79). [C] Corvain cracks bones with frost and then fire. Dray was on his way home with his discharge papers and stayed for nine bad recruits. Merek buries the causeway workers and crosses their names off the old wage list. Aldery marks a safe path between the mounds with white pebbles, and every morning some of them lie closer to the big mound. Vael passes for the camp's mourner and listens to the gravespeakers' song; she takes only what the dying have let go, and that is the difference she insists on. [C]
- The Haven vendors, trainers and townsfolk are listed in section 3.3. [C]

## 6. Creatures and threats

| Family | Where | Levels | Meaning in the story | Layer |
|---|---|---|---|---|
| Young Forest Boar / Forest Boar / **Grimtusk, the Ironback** | Oakenshire valley, south-east | 1–5 | Trample farms; Grimtusk is the old herd leader (q6) | [E][C] |
| Cellar Rat | Oakenshire Inn cellar | 2–3 | Nuisance (q10) | [C] |
| Forest Bandit / Bandit Mage | Woods south of Oakenshire | 3–4 | Robbers wearing the black-thorn armband | [E][C] |
| Young Forest Wolf / Forest Wolf | Briarwatch March, Deepwood Fringe | 3–8 | Packs circling the camps; a sickness runs through the deep packs (q35) | [C] |
| Duskfang Stalker | West of the gate | 5–6 | New black-pelted pack; pulls couriers off horses (q54) | [C] |
| Kingsroad Cutthroat / Hexer / Roadside Marauder | Old King's Road, ruined watchtower | 6–7 | Hardened road gang and scavengers | [C] |
| Marshland Ambusher / Hexer | Broken ground by the marsh | 7 | Road bandits turned ambushers (q30) | [C] |
| Bog Rat / Mire Prowler | Mirewater | 7–8 | Marsh beasts preying on the expedition | [C] |
| Mirewater Poacher | Mirewater | 7–8 | Fences for the road bandits | [C] |
| Risen Laborer / Barrow Skeleton / Gravebound Cultist / Barrow-King Morthas | Barrowfield | 8–10 | The raised dead and those who sing them up | [C] |
| Oathbound Remains / Abbey Sentinel (elite) / Ashen Chorister (elite) | The abbey ruin and its pools | 9–10 | The abbey's own dead, risen and facing the door (q125) | [C] |
| Hollow Choir (husks, acolytes, bosses) | Map 1 | 11–12 | The crypt beneath the ruined abbey | [C] |
| Stubble Boar / **Old Rootsnout** | Fields of the valley farms | 7–8 | Root up turnips; Rootsnout "looks at you" (q89) | [C] |
| Valley Wolf | River Valley, east of the Haven Road | 7–8 | Why the lamplighter's apprentice will not walk the road (q80) | [C] |
| Furrow Duskling / **Harrow, the Field-Haunt** | Wainbrook fields, by night | 7–8 | Dusklings drawn by buried lures (q83–q85) | [C] |
| Toll Thug / Thornhand Waylayer, Smuggler, Enforcer / **Bosun Kerrick** / **Ambrose Tallow** | Old Stone Bridge, Haven Road, Thornhand Landing, Trading Basin | 6–10 | The Thorn's people along the river | [C] |
| Runaway Sow | Wainbrook fields | – | Livestock, not a foe: led home with turnips (q82) | [C] |
| Thicket Boar | Woodland Trails, between the meadows and the Hunter's Lodge | 5–6 | Root up the trail; court the swineherd's sows (u208) | [C] |
| Hillside Wolf | The slope east of the backwater | 6–7 | Packs on the hill below the vista (u209) | [C] |
| Backwater Poacher | The west shore of the backwater | 6–7 | The Mirewater poachers moved here; nets in the reeds, snares in the wood (u210) | [C] |
| Red-Band Timber Thief | A camp in the woods west of the trail, near the Charcoal Clearing | 6–7 | The Thorn's hands: they take the woodcutters' logs (u211) | [C] |
| Meadow Pig | The pasture above the river meadows | – | Lark Dunmore's pigs, not a foe (u212) | [C] |
| Red Fox / Forest Doe / Forest Stag / Field Crow | Oakenshire valley, North High Ridge, High Ridge hunting grounds; crows on the Wainbrook and Thistledown fields | 1–5 | Wildlife, not a threat: leaves travellers alone and only fights back (u151–u154) | [C] |
| **The White Stag** | High Ridge hunting grounds, at dusk and at dawn only | 5 | A being of the old magic, not game: it cannot be attacked and is gone when anyone comes within fifteen metres (u155) | [C] |
| Kobolds | – | – | Established threat, not in the data | [E][?] |

## 7. Classes in the fiction

| Class | Identity | Trainers | Layer |
|---|---|---|---|
| Warrior | Martial training; a formal trial of skill (Westwatch Training Yard, q21, q22). "Welcome to the brotherhood of the shield" (q32). | Baldric Steelheart; Theobald Kerrin; Coren Ashfield; Hargen Dray | [E][C] |
| Mage | Discipline over raw power ("Power without discipline burns its bearer first", q33); fire and frost. | Vivienne Emberglow; Serah Wren; Ilsa Corvain | [E][C] |
| Cleric | Healer and holy caster of **the Light** ("The Light is not merely a gift; it is a responsibility", q7). | Clarissa Whiteshield; Almira Deene; Rosalind Merek | [E][C] |
| Scout | Agile fighter with daggers or one-handed swords: "Eyes open, feet quiet" (q40). | Elira Hawke; Joren Slate; Quinn Aldery | [E][C] |
| Shadowmancer | Shadow and damage-over-time magic that feeds on the essence released at death ("the shadow takes", q37). Its students are called **Acolytes** (q38). The dark arts are not practised in public: people reach for a torch, so shadowmancers teach in hiding, and an acolyte binds their first **duskling** in secret (q75-q77). Dusklings are small demons of the dusk that gather wherever the shadow takes, and follow those who carry that pull; bound, one answers to its master alone. | Malrik Duskwright; Veslin Marr; Nerith Vael | [E][C] |

The source of magic, its institutions and its costs are undefined. [E] Whether "the Light" is a faith, a force or a church is open (section 12). [?]

### 7.1 Old magic and learned magic (user decision, 2026-12-04)

- **Two kinds of magic exist side by side.** The **old magic** sits in places and beings and is older than the kingdom. The **learned magic** is that of waystones, runes and magisters. [E]
- **Magical places are everyday.** People live beside them and have house rules for them; they are not rare wonders. Farmers plough around them and children know them. Write them without awe, in the valley's dry tone. [E]
- The magisters survey the old places but do not command them: a survey stand of pale stone stands beside the Ring under the Oak. [C]
- Where the old magic comes from stays undefined, like the source of all magic above. [E]
- Old-magic places built so far (2026-12-04), all placeholders in the atlas until the user confirms name and spot:
  - **The Ploughstone** (atlas `ploughstone`): a waist-high standing stone in the Wainbrook field. The furrows run around it and the field crows never settle on it. [C]
  - **The Ring under the Oak** (atlas `oak_ring`): a mushroom ring around a lone oak in the River Meadows, with small lights over it that show at night. A survey stand stands beside it. [C]
  - **The Waymark under the Oak** (atlas `oak_waymark`, built 2026-12-05): a rune stone at the foot of the old oak on the edge of the Oakenshire logging clearing, with a stone bowl and two candle stubs. People leave it a crumb in passing; Healer Mirenna says the boars bite less for it. [C]
  - Not built: a lit spring below the Oakenshire waterfall. The waterfall has no water yet, shallow prop water renders white, and particles are hidden in front of real water (2026-12-04).

## 8. Objects and motifs

- **Silverleaf Sprigs:** a local medicinal herb with a minty scent that grows near large trees. It goes into Healer Mirenna's potions (q2, item 37). [E][C]
- **Letters and dispatches** travel between camps and towns (q3, q25, q41). [E][C]
- **Crates, carts, wagons, mortar and stakes** show that supply and rebuilding matter on the frontier (q9, q19, q42). [E][C]
- **The red armband with the black thorn:** the mark of the southern bandits (q24). [C]
- **The black thorn** alone, burned into wood, marks the Thorn's dusk-lures (q84), and the ring's book is "the Thorn Ledger" (q92). [C]
- **Lamps and waystones** line the Haven Road: lamp posts lit every evening (q80) and a waystone at each resting place (q93). [C]
- **Ritual bone fetishes** anchor the gravespeakers' ritual (q51). [C]
- **Morthas' seal:** "not a mark of dominion, but of its ending" (q53). [C]
- **Mine carts** exist as concept art; the transport fiction is undefined (section 11). [E]
- **Field Journal / Bestiary** is a planned zone-organized creature lore book. Its form is open. [E]

## 9. Naming guide

Derived from the names already in the game. [C]

- **People:** given name + family name. Family names are often compounds of nature and craft words: Steelheart, Whiteshield, Emberglow, Duskwright, Stonehammer, Groveroot, Dawnmere, Duskvale.
  - Role titles come first: Farmer, Healer, Guard, Guard-Corporal, Gatewarden, Quartermaster, Scout, Chaplain, Expedition Leader, Wayfarer Captain, Armsmaster, Sergeant, Hearthkeeper, Lanternkeeper.
  - Trainer titles tie the class to the camp: Drillmaster, Battlemage, Sister, Duskscholar, Trailmaster, War-Adept, Veteran, Field-Chaplain, Duskcaller, Pathfinder.
  - Old folk go by a descriptor: "Old Harbin".
- **Named foes:** "<Name>, the <Epithet>" (Grimtusk, the Ironback; Ossuar, the Bonebinder; Sevrin Wax, the Coffinwright). Bosses carry a subname title: "Lord of the Sunken Barrow", "Keeper of the North Ossuary".
- **Creature units:** plain descriptive names made of a place or age word plus a noun: Young Forest Boar, Kingsroad Cutthroat, Mire Prowler, Gravebound Cultist. No digits in unit names.
- **Places:** English compounds built from landscape and settlement words (Oakenshire, Briarwatch, Barrowfield, Barrowfront, Mirewater, Deepwood, Westwatch, Kingsroad), and descriptive phrases ("Ruined Cottages", "the Old King's Road").
  - The continent sketch uses the same style: Whispering Woods, Frostward Peaks, Ironspine Wastes, Dawnbreak Plains, Greenvale Forest, Silvermere, Valemarch, Westerfell, the Blackmoors.
  - It also uses peoples' realms (Stonehelm Clans), one foreign-sounding name (the Sands of **Korash**), and one fiery name (Emberreach). [E]
  - Local landmarks from the layout sketch are plain: Old Stone Bridge, Crossroads Inn, Forward Outpost, High Ridge.
  - **Stonehelm** is both a realm (the Stonehelm Clans) and the family name of the Haven vendor Roland Stonehelm (Mail & Plate). A link or a coincidence? [?]
- **Spawn names:** `<Place> - <Unit name> NN`, where the place is an atlas place name (for example `Mirewater - Bog Rat 03`). The linter warns about new spawns that break this.
- **Items:** plain and physical (Torn Bandit Armband, Unbroken Wolf Fang, Reinforced Mortar Sack). Quest items are never grey quality.
- **Avoid:** modern words, puns, real-world names and in-jokes (the unit "Gossip Tester" is a test NPC, not canon). Don't use mismatched direction words: check the map.

## 10. Quest-writing guide

- **Voice:** plain and grounded. The NPC speaks to the player (`$N`) as someone with a job to do. Short sentences, concrete nouns, one clear ask. Dry humour is welcome; melodrama is not ("Maybe now my wine won't taste like rat feet." — q10). [C]
- **Text lengths:**
  - details: 2–5 sentences;
  - objectives: 1 sentence naming the target, the count, the place and whom to return to;
  - request: 1–2 sentences;
  - reward text: 1–3 sentences.
  Only milestone quests such as class trials run longer. [C]
- **Every quest ends with a turn-in at an NPC or object.** Gathering or killing never completes a quest on its own, and `AutoRewarded` is rejected by the validator. [E]
- **The arc of the opening region:** a local problem, then the road, then Haven. Small immediate problems (boars, herbs, rats) grow into regional ones (bandits on the road, the raised dead) and point towards the larger world (Haven, the King's road, the crypt). [E][C]
- **Design against the atlas:**
  - Every objective sits in a named atlas place, within about 250 m of its hub; the reachability report checks this.
  - A new place goes into the atlas as a placeholder with an `ask`.
  - Direction words must match the north-up map (north = −Z).
- **Give reasons that connect NPCs.** Most chains hand the player between named people (Emrik → trainers; Rook → Thalric → Vane → Duskvale → Dawnmere). Keep doing that instead of sending players to "a camp".
- **Rewards:** quest rewards and collect objectives are never grey items. Class chains reward the class's starter weapon. [C]

## 11. Travel and scale

- The world should feel huge; journeys keep their meaning. [E]
- A faster transport system without personal mounts is being considered. [E]
- Roads, passes, mine carts, carts and wagons, and ships all came up. [E]
- The Oakenshire–Haven road was sketched at 500–1,000 m. [E]
- From the Town Hall through the gate, over the bridge and down the valley to Haven's edge, the road is about 1.6 km (atlas `westroad`, `old_kings_road`, `haven_road`). The straight line to Haven's centre is about 1.3 km. [C]
- An airship will fly from Haven to every land whose beacon has been lit (section 3.16). [E] It is not in the game yet.
- No other route network, operators or fast-travel rules are established. [?]

## 12. Open questions and contradictions

### From the setting notes [?]

| Topic | Question |
|---|---|
| World | Partly answered: the continent sketch calls Alestia "a world of ancient realms" and maps its Known Lands (section 3.10). Are there lands beyond them? |
| History | Answered for Haven (section 3.16). What happened elsewhere before the player arrives, and why does it matter now? |
| Politics | Answered for Haven (section 3.16). Who governs Oakenshire and Falwyn Forest? Why is the King silent, and where does he sit? |
| Geography | Partly answered: the Forest Road runs west over the Old Stone Bridge to Haven (section 3.11). Where does the Northroad lead: north to the Whispering Woods? Where does the east (the "wilder areas") lead? |
| Peoples | Which playable peoples exist, where are their homelands, and how do they relate to humans? |
| Religion and magic | What do people believe, and where do cleric, mage and shadow magic come from? |
| Conflict | Answered for the bandits: the Reeve of Haven stands behind the Thorn (section 3.16). What makes the kobolds more than local enemies? |
| Dungeon | Who built the Hollow Choir, and why must a group enter it? Where is its entrance? |
| Travel | Which forms of transport exist, and who maintains them? |
| Tone | Which hardships and wonders define an ordinary journey? |

### Where the notes and the game disagree [?]

1. **Where the trainers are.**
   - Notes: Haven has trainers for Warrior, Mage, Cleric and Shadowmancer, and the Scout's training place is unknown.
   - Game: all five class trainers teach on the ground floor of **Oakenshire Town Hall** (q3, q4, q7, q23), and more trainer rows stand at the Briarwatch and Barrowfront camps.
2. **An Urgent Request.**
   - Notes: Guard Emrik forwards a letter from Baldric Steelheart and sends a warrior to Haven.
   - Game (q3): Emrik sends the player to Baldric in Oakenshire Town Hall, and there is no letter.
3. **Forest Camp vs Oakenshire.**
   - Notes: the player starts in a small camp, not a town.
   - Game: Haldor, Mirenna and Emrik stand inside the Oakenshire zone, about 40 m from the Town Hall trainers.
   - **Resolved 2026-10-01:** Forest Camp is part of Oakenshire (section 3.2). The notes' "small camp, not a town" is superseded.
4. **The Light and the King.**
   - Notes: "the Light" and "the Crown" were only possible expressions.
   - Game: clerics serve the Light (q7, q8, q35, q36), Haldor swears "By the Light" (q6), and the road, wagons and seals belong to the King (q27, q42, q43). Promote them to [E], or rewrite those texts.
5. **Shadowmancer or Acolyte?** Malrik is a "Shadowmancer Trainer", but his chain is "Path of the Acolyte" and the camp trainers are "Acolyte Trainer"s. Is "Acolyte" the rank of a shadowmancer student, or a different name for the class?
6. **Kobolds** are established in the notes but absent from the game (the only kobold units are OBSOLETE). Their home is now decided: the hidden cave in Oakenshire's ring (section 4). New kobold units are still needed.

### Errors in the game data found while building this bible

7. **q21 "The Warrior's Trial":** the reward text says "So. **Garrick** sent you", but the quest comes from Baldric Steelheart.
   **Resolved 2026-10-18:** the text now names Baldric.
8. **q8 "Hands of the Light":** it tells the player to return "to Clarissa Whiteshield **in Haven**", but she teaches in Oakenshire Town Hall.
   **Resolved 2026-10-18:** the objective now says "in Oakenshire".
9. **Compass directions:** some quests have north and south swapped. North is −Z (the minimap).
   - q29 says the Deepwood fringe is "south-west of camp"; the objective is **north-west**.
   - q30 says the broken ground is "south of camp"; it is **north-west**.
   - q44 says the Mirewater camp is "southwest of the Kingsroad Waypost"; it is **north**.
   - q55 says the Mirewater is "to the south"; it is **north-west**.
   - q56 says the Barrowfront palisade is "just north of here"; it is **south**.
   The Oakenshire quests (5, 6, 9, 24, 31, 33) are correct.
10. **q56 "Out of the Barrowfield"** had no NPC that accepts the turn-in (the escort could not be completed).
    **Resolved 2026-10-18:** Wick Farrow ends his own escort quest, like the other exploration quests (q8, q22); the quest's reward trigger 27 then stops him following and despawns him.
11. **q26:** the young wolves are "around the ruined cottages farther west". The nearest Young Forest Wolves spawn 45–70 m **east** of Thalric's camp, around (−15, 515). The Ruined Cottages (zone 10) lie about 200 m west.

### World facts that need a decision

12. **Haven, Market, Mage Tower and Greystone Pass** are zone rows that no terrain carries. About 95% of map 0's terrain has no zone at all.
13. **The Haven vendors, the Westwatch Training Yard NPCs and the Injured Guards** around the origin stand 3–7 m below the terrain (`tools/world/lint.py`, baselined). They look like leftovers of a removed or never-placed Haven.
14. **Ossuar's spawn.** Settled: the first roster (u81–u85) is retired, nothing spawns or asks for it any more. q58 and q61 name Oswin and Mereth.

### From the two sketches (2026-09-28)

15. **Where Haven is.** **Resolved 2026-10-01:** south-west, at (−781, 1249) (section 3.3).
    Still open:
    - the buried Haven NPCs at the origin have to move or go;
    - does the Westwatch Training Yard move with Haven?
    - where does the Northroad lead now?
    - the continent sketch's "Haven just south of Oakenshire" is only approximate at that scale.
16. **The Hollow Choir's entrance.**
    - Sketch and the user's pin: a ruined abbey on the plateau edge north-west of Oakenshire, at (103, 346).
    - q57: "a stair under the third mound" of the Barrowfield, at about (−474, 227), 600 m west. The Barrowfront chaplain gives the whole dungeon chain (q57–q62).

    **Resolved 2026-10-01:** the abbey is the only entrance. q57 ("Whispers Under the Abbey") and q62 were reworded in all four locales; the Barrowfront chaplain still gives the chain. Since 2026-12-22 Edwin Ashcombe gives it at the abbey, and the chaplain only sends the player there (q133, section 3.9).
17. **Which way is dangerous.**
    - The sketch calls the west "civilized lands" and the east, beyond the ring, the "wilder, more dangerous areas".
    - In the game, the west beyond the gate is a frontier being reclaimed (Briarwatch March, q25), and it holds the level 8–10 raised dead.

    These fit together if the civilized lands begin across the river.
18. **Two watchtowers.** **Resolved 2026-10-01:** the sketch's Old Watchtower was dropped; zone 11's Ruined Watchtower is the only one.
19. **Where the farms are.**
    - The game has farms in the basin south-east of town (q1, q5, q6).
    - The sketch shows farmlands and hamlets in the river valley beyond the gate.

    Both can be true: the basin farms feed Oakenshire, the valley farms feed Haven.
21. **The Thorn.** q92 makes the Forest Bandits, the Kingsroad gang's fences and the river smugglers parts of one ring paid from Haven, with the black thorn as its mark. Before, the armband belonged to the southern bandits only (q24). Is that the intended scope, and does anyone stand above the chandler?
    **Resolved 2026-12-28:** yes to both. The Reeve of Haven is its secret head (section 3.16).
22. **Ambrose Tallow after q92.** The world is shared, so he still stands at his stall and at the basin for other players. Should Haven show that the stall is empty for those who finished the chain (it needs per-player visibility, which the engine does not have)? [?]
23. **Zones west of the river.** The Crossroads Inn counts as Briarwatch March and the farms have no zone at all. Which zones should the Haven Road, the farms and the harbour belong to? [?]
24. **Maud Ashlar and the hill.** Today she says that the Haven people see is "a gate, a square and a good inn", and that a whole city exists only on her plan (gossip menu 121). Once the hill stands in the world as if it had always been there, that is wrong. Her words, and what section 3.3 says about the building site, have to change in the same update, for example to an old city that is won back quarter by quarter. [?]
20. **The South Ridge quarry and the bandit camp.** The Forest Bandit camp tents stand at the foot of the south ridge, exactly where the sketch draws the quarry buildings. Do the bandits hold the old quarry, or is the quarry a separate, working place? **Resolved 2026-10-01: separate.** Who works it is open.
21. **The Forward Outpost** (sketch stop 3) matches no existing camp west of the river (section 3.11).
