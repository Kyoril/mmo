# The Hollow Choir — boss rework

Status: **spells ready for manual testing** (2026-10-08, `feature/hollow-choir-bosses`).

The first roster (Sevrin Wax, Ossuar, Choirmistress Vell) is retired: their spawns are gone from
map 1 and their triggers 29-50 are deleted. The unit rows 81-85 remain, but nothing refers to them any
more: the quest line at Edwin Ashcombe names Oswin, Mereth and Veyr (`docs/world/bible.md`, section 3.9).

Order of work, as agreed with the user:

1. Boss and add NPCs — **done**, unspawned (the new layout has no coordinates yet).
2. **Done, awaiting the user's feedback:** the bosses' spells, each with cast animation, impact, sound and particles. Each spell is
   testable on its own: `learnspell <id>` on a GM character, then cast it at a hostile NPC.
3. Encounter logic in triggers (health thresholds, timers, add bookkeeping) — **not started**.

Target players are level 10-13, in a five-person group.

## Roster

| Id | Name | Subtitle | Level | Health | Melee | Loot |
|---|---|---|---|---|---|---|
| 86 | Brother Oswin | Keeper of the Vigil | 12 | 4822 | 55 every 2.4 s | 29 |
| 87 | Sister Mereth | The Mourning Voice | 13 | 5894 | 64 every 2.8 s | 30 |
| 88 | Cantor Veyr | The Hollow Choir | 14 | 7053 | 74 every 3.0 s | 28 (holds the epic) |
| 89 | Risen Novice | Oswin's add | 11 | 504 | 13 every 2.0 s | none |
| 90 | Mourning Chorister | Mereth's add | 12 | 179 | 10 every 2.4 s | none |
| 91 | Hollow Chorister | Veyr's add | 12 | 266 | 12 every 2.4 s | none |
| 225 | Prior Wystan | Keeper of the Fourth Book | 14 | 8012 | 74 every 3.0 s | 67 |
| 226 | Inkbound Scribe | Wystan's add | 12 | 504 | does not fight | none |

All are faction template 4 (hostile undead) and use the stat-based unit classes. On this system one
knob, `eliteStatMultiplier`, scales health and melee damage together, so the bosses swing slowly:
health carries the fight length and tank damage stays healable. These are first-test values.
The fight lengths in the brief (90-120 s, 120-150 s, 150-180 s) assume a group dealing about
50-60 damage per second; tune health once a real group has played them.

Authoring: spells, looks, triggers and rooms come from `author_spells.py`, `author_visuals.py`, `author_triggers.py`
and `author_interior.py` in `tools/hollow_choir/`; all four can be run again at any time. Do **not** run
`author_bosses.py` again: it wrote units 86-95 once, and they have been changed in the editor data since. Units 225
and 226, their loot and the quests were written directly into the editor data as well.

Each of the four loot tables drops exactly one blue per kill, never two and never none — see
[loot_design.md](loot_design.md). Tables 28 and 67 additionally hold an epic each.

## Spells

| Id | Boss | Name (brief) | Shape |
|---|---|---|---|
| 251 | Oswin | Grave Strike (Grabhieb) | 1.5 s cast, frontal cone, heavy physical hit |
| 252 | Oswin | Last Vigil (Letzte Wache) | 2 s cast, raises two Risen Novices |
| 253 | Oswin | Guttering Candle (Erlöschende Kerze) | marks the ground under a player; detonates after 2 s |
| 254 | Oswin | Guttering Candle — detonation | fire damage to everyone still inside |
| 255 | Mereth | Lament (Klagelied) | 3 s interruptible cast, shadow damage to the whole group |
| 256 | Mereth | Mourning Voices (Trauernde Stimmen) | 2 s cast, two Mourning Choristers on opposite sides |
| 257 | Mereth | Mourning Chorus | aura on Mereth: 40 % less damage taken while choristers live |
| 258 | Mereth | Silent Place (Schweigende Stelle) | 12 s ground zone under a player |
| 259 | Mereth | Silent Place — pulse | shadow damage and a 50 % slow while standing in it |
| 260 | Veyr | Dissonance (Dissonanz) | marks the ground under a player; sound wave after 2 s |
| 261 | Veyr | Dissonance — wave | shadow damage to everyone still inside |
| 262 | Veyr | Dirge of the Grave (Grabeshymne) | 5 s interruptible channel |
| 263 | Veyr | Dirge of the Grave — pulse | shadow damage to the whole group, once per second |
| 264 | Veyr | The Choir Rises (Der Chor erhebt sich) | 2 s cast, two Hollow Choristers |
| 265 | Veyr | Choral Resonance | +12 % damage for 6 s; each living chorister keeps its own copy on Veyr refreshed |
| 276 | Wystan | Written Name (Geschriebener Name) | writes a ring under a player (radius 3.5); the ink bursts after 2 s and stays for 12 s |
| 277 | Wystan | Written Name — pulse | shadow damage every 2 s while standing in the ink |
| 278 | Wystan | Reading Aloud (Vorlesen) | 3 s interruptible cast, shadow damage to the whole group |
| 279 | Scribe | Copying (Abschrift) | endless stun that holds the scribe at its desk; also its look |
| 280 | Wystan | Last Stroke (Letzter Strich) | roots him at the lectern for the first 5.5 s, until the door is shut |

The encounter rules from the brief that are *not* spells — health thresholds, cast timers,
"Dissonance comes more often below 30 %", removing Mourning Chorus when the choristers die — are
trigger work for step 3.

## Audio-visual design

Every spell gets a cast animation, an impact, a sound and particles. Each one has to read clearly
between pillars and under the players' feet in a dark crypt. Particles live in
`data/client/Particles/HollowChoir/`, their recipes in `tools/particle_gen/recipes/hollow_choir_*.py`,
sounds in `data/client/Sound/Spells/HollowChoir/`.

Each boss has its own palette, so a player can tell from a glance whose mechanic is on the floor:

| Boss | Palette | Motifs |
|---|---|---|
| Brother Oswin | beeswax gold, cold grave light, grey smoke | candle flames, wax, the vigil |
| Sister Mereth | grey-blue, pale lilac, mourning silver | sung threads, ghostly veils, hush |
| Cantor Veyr | cold violet, chalk white | close wave fronts, voices, choir columns |
| Prior Wystan | black ink, pale gold | handwriting, ink drops |

Ground telegraphs are built from a rim of light with a thin dark line inside it, so that it also reads on
pale stone, and from faint movement on the area. They build up over their warning time. They have to tell the player where the edge is, not just
where the danger is roughly.

| Spell | Cast (caster) | Release / success | Ground / impact | Sound |
|---|---|---|---|---|
| Grave Strike | 1.5 s wind-up: CastLoop, incense smoke at the censer hand, amber embers fanning forward over the ground in a 100° cone of 8 units | Attack_1H_02, forward dust and ash shockwave, bone shards | — | censer chain swing + rising groan; crushing slam |
| Last Vigil | ChannelUp loop, pale soul wisps rising around Oswin | EmoteRoar, ghost burst | — | stone lids grinding + low monk chant |
| Guttering Candle | instant: CastRelease | — | GROUND_ACTIVE 2 s: ring of guttering candle flames on the 3.5 rim, amber floor glow growing; GROUND_EXPIRED: flame pillar and embers | flame ignite + small bell (the warning); fire flare |
| Lament | 3 s CastLoop, lilac wail rings pulsing from the chest, rising tears | CastRelease, lilac sound ring sweeping outward | small lilac shiver on each player hit | wordless ghostly female wail; spectral shockwave |
| Mourning Voices | ChannelUp, choir wisps | EmoteCry | — | eerie choir swell |
| Mourning Chorus | — | — | AURA_IDLE: veil of ghostly ribbons around Mereth while the choristers live | — |
| Silent Place | instant: CastRelease | — | GROUND_ACTIVE 12 s loop: dark indigo pool, 4.5 rim, motes sinking into it, ripples running inward | muffled sub thump + whisper; low hush loop |
| Dissonance | instant: CastRelease | — | GROUND_ACTIVE 2 s: concentric violet rings contracting on the 4.0 rim; GROUND_EXPIRED: sonic ring burst and column | discordant bell cluster rising; discordant choir blast |
| Dirge of the Grave | CHANNELING 5 s: ChannelUp (conducting), violet voices spiralling up, a ring pulse every second | — | small violet hit on each player per pulse | dark male choir drone loop |
| The Choir Rises | ChannelUp, violet voices | EmoteShout, burst | — | choir crescendo |
| Choral Resonance | — | — | AURA_IDLE: violet voices orbiting Veyr | none (refreshed every few seconds) |

## Engine work the spells need

The spell runtime could not express three of the brief's mechanics as data:

- **Frontal cone.** `spell_effect_targets::ConeEnemy` existed in the enum with no resolver.
- **Summons from a spell.** `spell_effects::Summon` was an empty handler; only the trigger action
  `SummonCreature` could spawn units.
- **Ground zones.** `spell_effects::PersistentAreaAura` was an empty handler, and nothing told the
  client about an area on the ground.

All three now exist, plus two fixes the boss spells needed:

- **ConeEnemy** resolves enemies within `radius` and within `miscvalueb` degrees (default 90) of
  the caster's facing (`spell_target_resolver.cpp`, `IsInPlanarCone`).
- **Summon** spawns `summonunit` x `basepoints` creatures evenly on a circle of `radius` around
  the caster, starting at its right, so two summons stand on opposite sides. They despawn after
  the spell's `duration` (0 = never), attack the caster's victim, and their death raises
  `OnSummonedUnitDied` on the caster — the hook the encounter triggers will use.
- **PersistentAreaAura** creates a ground zone (`world/spell_zone_set.h`): `radius`, lifetime =
  spell `duration`, and every `amplitude` ms it casts `triggerspell` on each enemy inside. An
  amplitude equal to the duration means exactly one tick as the zone runs out — the delayed
  detonation of Guttering Candle and Dissonance. A zone lasts while its caster is in the world,
  dead or alive (a Candlebearer's flame outlives it), and ends when the caster leaves. Clients learn of
  it through `SpellZoneStart` / `SpellZoneEnd` (game protocol 19) and play the visualization's
  `GROUND_ACTIVE` kits at the position and its `GROUND_EXPIRED` kits on expiry.
- **CannotBeInterrupted** (`spell_attributes_b`, bit 11): kicks used to stop every cast. Grave
  Strike and the three summons opt out; Lament and Dirge of the Grave stay interruptible.
- **Summoned creatures reward nobody** (`GameCreatureS::GrantsKillRewards`): no experience, no
  class experience, no quest kill credit, no loot — for spell summons and for the
  `SummonCreature` trigger action alike, so a boss's adds cannot be farmed.
- An **interrupted channel** now removes the aura it put on its caster. Before, a kicked channel
  kept ticking to its natural end (Fire Barrage did too).

Covered by `game_server_tests` (`[cone]`, `[summon]`, `[spell_zone]`) and the E2E scenario
`hollow_choir_boss_spells.lua`.

## Testing the spells by hand

On a GM character: `learnspell <id>`, select a hostile NPC (a Training Dummy works well), cast.
The ground spells mark the floor under the selected NPC. Last Vigil, Mourning Voices and The
Choir Rises summon hostile adds next to the caster — godmode helps. Spells 254, 259, 261 and
263 are the internal hits of the zones and of the Dirge; they are not meant to be cast directly.

| Boss | Spells to learn |
|---|---|
| Brother Oswin | 251 Grave Strike, 252 Last Vigil, 253 Guttering Candle |
| Sister Mereth | 255 Lament, 256 Mourning Voices, 257 Mourning Chorus (self buff), 258 Silent Place |
| Cantor Veyr | 260 Dissonance, 262 Dirge of the Grave, 264 The Choir Rises, 265 Choral Resonance (target yourself or an ally; 6 s) |

Sounds were picked by measurement only and still need a listen; the sound agent flagged Lament
Cast (fades instead of building), Choir Rises Cast, the Dissonance bell pitch, and how much the
Candle Flare reads as fire. Every layer take is in `generated/hollow_choir/sfx/` for swapping.

## Feedback round 1 (2026-10-08)

The user tested every spell by hand. Changes made from it:

- Guttering Candle (and every spell but Grave Strike) no longer needs its target in front.
- Summoned adds dropped loot; summons now never reward their killers (see above).
- Dissonance flashed too much: its telegraph beats are shallower and stay in one colour, and
  the detonation flash and light are softer.
- Choral Resonance never went away: it was a permanent stacking aura waiting for triggers to
  take stacks off. It is now a 6 s aura per chorister, so it decays by itself.

## Layout (map 1, Monastery_001)

The dungeon geometry is the world model `Models/Dungeon/Monastery_001.hwmo`, placed at (8, 1, 0) and
turned 90 degrees. **The design sketch's north (towards the apse) is world -X, its east is world -Z.**
Floors: entrance hall and south yard y 1.2, Wake of the Dead and nave y 0.2, the raised west wing
(apse, cloister) y 5.2.

| Sketch | World area (x, z) | Notes |
|---|---|---|
| Eingang | x 9..17, z -2..2 | outside the door: the forecourt of the outdoor entrance (see below) |
| 01 Vorhalle | x -21..9, z -6..5 | |
| Skriptorium | x -25..11, z 6..30 (the former open south yard) | 3 x 2 rib-vaulted bays on pillars z 18, desks, lecterns, shelves |
| 02 Totenwache | x -21..9, z -46..-7 | sarcophagus x -10..-3, z -33..-11 |
| G1 | corridor x -32..-21, z -3..3 | seal at x -27 |
| 03 Kirchenschiff | x -79..-32, z -12..12 | pillar rows z -6 and +6, pews x -70..-40 |
| Sakristei | niche x -40..-34, z -24..-17 | |
| Treppe / G2 | x -86..-79, z -6..6 | seals at x -85.5: stair z +-2.85 (overlapping), side arches z +-9 |
| 06 Apsis | round room x -104..-85, z -12..12 | podium at the centre, passages north and south |
| Seitenkapelle | niche x -43..-31, z 12..22 | mirror of the sacristy, lectern and candlesticks |
| G Durchgang | x -73..-67, z 12..30, then west to the cloister wall at x -76 | nave y 1, stair z 18..24 up to y 5, door into the cloister's east walk at z 27 |
| 04 Kreuzgang | x -105..-76, z 18..48 | arcade pillars x -100.5 and -82 |
| L Galerie | east walk y 13 (x -82..-76, z 18..36), west and south walks y 17 | stair from the courtyard: x -89..-83, from z 36 (y 5) north to a landing at z 18..24 (y 13) |
| Krypta | landing x -130..-124, z 24..36 (y -3), corridor z 12..24, hall x -142..-112, z -12..12 | below the south-west stair; pillar rows z -6 and +6, burial niches, altar niche north. **Sister Mereth** at (-127, -3, -3), facing the corridor |

Every room is closed to the sky. The nave is vaulted in steps after the kit's demo hall: aisles
under small domes (y 13), the central nave on a clerestory with rib vaults between transverse
arches (y 21); the apse, sacristy, chapel, aisles of the Wake, cloister walks, cloister courtyard
(y 27) and crypt have cross vaults (`Ceiling_01`).

**View out of the entrance.** `Models/Dungeon/HollowChoir_Entrance_View.hwmo` is the forecourt of
`HollowChoir_Entrance_Outdoor_001.hwmo` (everything in front of its facade), placed in the Test
world in front of the dungeon door, so looking out shows the steps, graveyard and gate the
player came through. Child WMO references are saved but never instantiated at runtime, and the
outdoor model's full shell would run through the entrance hall, hence a separate placed model.
Copy the matching outdoor terrain over with the world editor's region copy (Terrain > Region
works across open worlds; area IDs stay the destination's unless "Paste area IDs too" is set).

`tools/hollow_choir/survey_layout.py` renders the floor plan with the walkable navmesh (`--spawns`
overlays map 1's spawns and their aggro circles). The spawns themselves live in map 1's data and
are edited in the editor; the one-off script that first placed them was removed once they had been
tuned by hand.

**Portal culling.** The six groups (rooms) carry containment volumes derived from their floors;
without them the engine placed the camera by the groups' bounding boxes, which overlap across the
hall, the yard and the nave, and culled the hall from its own entrance. Portals 6 and 7 were
relinked to join the hall and the south yard (they were linked to the Wake), and portals 10-12
were added for the three yard-side hall windows that had none (through them the yard vanished and
the sky showed). In mmo_edit's world model editor, **World Model Settings > Rooms** has
*Derive Room Volumes*, *Check Portal Links* and *Fix Portal Links* (and each group's properties a
*Derive from Floors* button); redo them after changing rooms, portals or floors.
`mmo_edit --derive-rooms Models/Dungeon/Monastery_001.hwmo` does the same unattended. Portal 8 is
the apse's doorway into the cloister; 13 joins the nave and passage G, 14 passage G and the
cloister, 15 the south-west stair's landing and the crypt.

Portal 16 is the entrance, the only way out: it leads to the exterior group `Forecourt`, which has no geometry. Through it the
entrance view in front of the door is drawn, and all eight rooms are flagged `Enclosed`, so the terrain under the dungeon is
drawn only where the door shows it. `author_interior.py` adds both (`open_entrance`).

**Navigation mesh.** The whole dungeon is one connected navmesh (2026-10-10). Two causes had cut
it into islands: nav_builder rasterized with a span merge threshold of -1, so wherever a vertical
face (a riser, a platform's side) met a floor flush, the later triangle won and the floor edge
turned into an unwalkable seam that erosion widened into a gap - this sealed the Wake off at its
archway and broke the stairs; and the carved steps of `Stair_01` (nave to apse, cloister to
gallery) were too uneven for the climb limit, so its collision now has a ramp instead
(mesh editor, Collision > *Stairs to Ramp*, or `mmo_edit --stairs-to-ramp <mesh>`). Left over are
four tiny islands players cannot reach (ledges outside the Wake's side walls, a niche behind the
apse, the top of an object in the nave). Rebuild with
`bin/Release/nav_builder.exe -d data/client -w Test -o data/editor -p data/editor/data` after
changing geometry. `-p` bakes door spawns into the nav mesh and is required (the builder refuses to run without it;
`--no-doors` is for scratch meshes only). Check the `Baking N door(s)` line in the output. The
console shows progress, warnings and errors; `--log-level debug` also lists every rasterized model.
Creatures whose victim stands where their paths do not lead now evade after five seconds instead
of waiting at the edge of their area (`UnreachableTargetTracker`), in dungeons too; a creature
that cannot walk home is put home.

**Spacing.** Creatures in combat call idle allies within 8 units, so members of two packs stay at
least 12 apart (assist radius plus drift). Pairs a wall separates are exempt. Player aggro is a
different, larger radius (20 at equal level, +1 per level the creature is above the player), and
walking through a room still pulls; that is intended.

**Groups.** A (hall), B (Wake), C, D, E, F (nave), H, I (cloister), J, K (passages beside the apse),
M (sacristy), patrols P1 (nave, round the pews) and P2 (cloister arcades). Trash does not respawn
during a run. G (passage to the cloister) and L (gallery) wait for the geometry.

**Trash.** Gravewarden (92, Warden's Cleave 266), Mourning Cantor (93, Mournful Dirge 267),
Candlebearer (94, leaves Spilled Wax 268 where it dies), Restless Novice (95).

**Clothes.** Models 36 and 37 are the undead body without clothes; no creature uses them directly.
Every undead unit has a model row of its own, a copy of 36 (male) or 37 (female) with the outfit in
`item_displays`, put on in list order. The abbey has one costume of its own: sub meshes `Abbey_*` of
the two human bodies, hidden by default, with pictures and materials in `Items/Abbey/`. An outfit is
the dead skin (item display 442, or 441 under wax), one display with all garments (425-437) and what
it carries: the shield, mace and halberd of the watch (438-440) or a stock weapon. The same rows dress
the undead of the abbey ruin and the Barrowfront. How the costume is built is in
[the design](superpowers/specs/2026-12-23-abbey-habit-design.md);
`tools/tests/test_hollow_choir_clothing.py` keeps them dressed and tells them apart.

| Unit | Model | Look |
|---|---|---|
| 58 Risen Laborer | 107 (108 woman, unused while `random_gender` is off) | patched linen tunic, leather apron, red neckerchief, stone hammer |
| 82 Wax-Sealed Husk | 109 | violet habit under a crust of wax, face and hands of wax |
| 83 Choirbound Acolyte | 110 | charcoal habit, violet hood and tabard |
| 89 Risen Novice | 111 | charcoal tunic with emblem and narrow violet stole, bare head |
| 90 Mourning Chorister | 112 | black habit, black veil over the face |
| 91 Hollow Chorister | 113 | bone-white habit, violet emblem |
| 92 Gravewarden | 114 | blackened iron with brass edges, open helmet, violet skirt, mace, kite shield |
| 93 Mourning Cantor | 115 | tiered collar, split violet skirt, cloth over the mouth, pale head veil |
| 94 Candlebearer | 116 | violet hood, bone-white tabard, burning candles on the shoulders |
| 95 Restless Novice | 117 | the novice's tunic, darker and torn, charcoal hood |
| 223 Abbey Sentinel | 118 | the gravewarden's iron with closed visor, violet cape, halberd |
| 224 Ashen Chorister | 119 | ash-grey habit, hem burnt black, staff |

## Encounters

`tools/hollow_choir/author_triggers.py`, triggers 53-76 and 228-255.

| Boss | AI (creature spells, at the victim) | Triggers |
|---|---|---|
| Oswin | Grave Strike every ~10 s | Guttering Candle under a random player every 14-16 s; Last Vigil at 50 %; death opens G1 |
| Mereth | Lament every 18 s | Silent Place under a random non-tank every 15-19 s; Mourning Voices + Mourning Chorus at 65 % and 30 %; the chorus drops with the last chorister; death opens G2 |
| Veyr | Dirge of the Grave every 25 s | Dissonance under a random player every 12 s (8 s below 30 %); The Choir Rises at 60 % and 30 %; each Hollow Chorister keeps its own Choral Resonance on him |
| Wystan | Reading Aloud every 18-22 s | Written Name under a random player every 13-15 s, every 6.5-7.5 s while a scribe lives; two scribes at 65 % and at 30 %; one ability of the page's author every 18-22 s; he stays at the lectern until the door shuts 5 s into the fight; it opens on death or reset |

Timed ground spells go out through the `ApplyAura` action, which casts as a proc: a normal
trigger cast is refused while the boss is still casting or channeling, and the timer would simply
be lost. Phase changes cancel the boss's current cast before they cast. Adds despawn when their
boss resets or dies (instance variables 2001-2004). Summoned creatures never reward their killers.

The data (abilities, adds, seals, voices, treasure chests) is held by `tools/tests/test_hollow_choir_encounters_data.py`.
The E2E scenarios `hollow_choir_oswin_encounter.lua` (one encounter played through) and `hollow_choir_boss_abilities.lua`
(Mereth's melee ability and her chorus shield) cover what only a running server shows.

## The scriptorium and Prior Wystan

The optional part of the dungeon: the scriptorium south of the entrance hall behind a locked door, and in it
the Prior who keeps the fourth book. Spec: `docs/superpowers/specs/2026-12-22-hollow-choir-quests-and-grounds-design.md`.

| Thing | Ids | What it does |
|---|---|---|
| Door and lock | objects 57, 58; triggers 232-234, 256, 257 | The lock opens when the user has turned in quest 130 **and** Veyr is dead in this instance. One key serves the whole group, and the door stays open. Otherwise the lock says why not, and once open it says that. |
| The page | instance variable 2014; triggers 228-231 | Rolled when the instance is created: 1 Oswin, 2 Mereth, 3 Veyr. |
| The Fourth Book | object 59; triggers 235-238 | Using it names the page in a line, and three seconds later Wystan stands at the lectern. It works once per instance (variable 2016). A failed group finds him waiting there. |
| Key ring | item 281 | A keepsake. The lock asks for the quest, so nobody is locked out by losing or deleting it. |

The page decides one more ability, so the fight differs from run to run: Guttering Candle (253) from Oswin,
Silent Place (258) from Mereth or Dissonance (260) from Veyr.

**The way to the key** (quests 128-132, all from level 10): a key in three pieces from the three bosses (128),
then ten Grave Wax from the abbey's dead and five Barrow Iron from the barrows, to Magister Calloran in Haven
(129). He sends the key to the Old Stone Ring, where it is struck against the middle stone (130, object 56).
Edwin hands back the key ring and asks for Wystan (131), later once a day (132). Wax and iron (loot tables 68
and 69) only drop for a character with 129 (condition 51).

Covered by `hollow_choir_wystan.lua` (book, fight, loot; the full version with lock and resets is in `e2e/playtests/`) and
`hollow_choir_one_key.lua` (one key, two players). `hollow_choir_one_key.lua` and the playtest load the way to the key from
`e2e/shared/fourth_book.lua`. The data is held by `tools/tests/test_hollow_choir_scriptorium.py`.

## Treasure chests

Up to three treasure chests (object 47, unlocked, display 22 `Treasure_Chest_Warden.hmsh`) wait off
the main path. Each one is rolled on its own, at 20 %, when the instance is created, so about half
of all runs have at least one and one run in 125 has all three.

| Spawner | Place | Trigger |
|---|---|---|
| `HollowChoir_Chest_Wake` | north-west corner of the Wake, past Oswin's guards | 219 |
| `HollowChoir_Chest_Cloister` | east end of the cloister's south walk | 220 |
| `HollowChoir_Chest_Crypt` | north-west corner of Mereth's crypt | 221 |

The spawners are inactive and never respawn (`isactive` and `respawn` off). Each trigger listens to
*Instance - On Instance Created*, has a probability of 20 and one action, `SetSpawnState` 1 on its
spawner. Another chest takes a named inactive spawner, a copy of the trigger and an entry in the
map's instance triggers. Loot: see [loot_design.md](loot_design.md).

## Open work

- **Spawns:** group G goes into the passage (world model group `Room_007_PassageG`), group L onto
  the galleries.
- **Cramped rooms:** the apse is small for a 20-unit player aggro radius; anything in it pulls
  Veyr.
- **Gate art:** G1 uses the animated bronze nave gate (object 51, display 24). The recipe in
  `tools/hollow_choir/author_nave_gate.py` retains the Door_01 skeleton and collision mesh.
  The G2 corridor seal still uses Door_01 (object 14). The stair seals
  G2_North/South and the arch seals beside the stair (G2_NorthArch/SouthArch, which players
  otherwise reach by hopping the stair railing) are magic barriers (object 15, display 9:
  `Models/Dungeon/MagicBarrier_01.hmsh`, a single-sided 6 x 7 plane with the two-sided
  `MagicBarrier_01.hmat`). Server line of sight tests door and barrier collision from both
  sides, so a single-sided plane blocks aggro and assist from Veyr's side too. Closed seals also block creature pathfinding: `nav_builder -p` cuts their footprint out as door polys, and each instance blocks them while the seal is closed. Moving a seal means rebuilding the map's nav mesh. Any door whose material has a
  `Dissolve` scalar parameter fades out over 1.6 s on opening instead of playing an Open clip,
  and is hidden once gone (`GameWorldObjectC::ApplyDoorDissolve`); colours, opacity and pulse
  are material parameters, so variants belong in an .hmi. The sketch wants the singing to stop
  audibly and the altar light to change when G2 opens; neither has a hook yet.
- Mourning Cantors log "validation failed" for Dirge of the Hollow Choir (242) when a pillar
  blocks their line of sight; the creature AI does not check line of sight before choosing a spell.
