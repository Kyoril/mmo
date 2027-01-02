# E2E Test Harness

End-to-end gameplay tests against a real (but isolated) login + realm + world server
stack, driven by a headless Lua-scripted client (`e2e_client`). Designed so that an AI
agent or a developer can verify server-side gameplay changes with one command and
deterministic, machine-readable results.

## One-command run

```powershell
# Prerequisites (once per shell):
$env:MMO_E2E_MYSQL_PASSWORD = "<mysql password>"   # user via MMO_E2E_MYSQL_USER, default root

# Build what the harness needs:
cmake --build build -t e2e_client login_server realm_server world_server --config Debug

# Run the whole suite (brings the stack up, runs every scenario, tears down):
powershell -File tools/e2e/e2e_run.ps1
```

- Exit code `0` = every scenario had its expected result, `1` otherwise.
- Per-scenario JSONL transcripts and a `summary.json` land in `e2e/runtime/logs/`.
- To run the suite in parallel, start `e2e_run.ps1 -Part 1/3`, `-Part 2/3`, ... in separate shells, each
  with its own `MMO_E2E_STACK` (1-9): every stack has its own ports, databases and runtime directory
  (`e2e/runtime/stack<n>`).
- `-Parallel` runs the whole suite on two stacks at once, as the full gate does: the scenarios of the normal
  stack on the usual one, those with an `e2e-stack` header on stack 9 (logs in `e2e/runtime/stack9/logs`).
  `e2e/runtime/logs/summary.json` then has the results of both.
- `-AllOnWorkers` gives every kind of stack a realm of a hub and two workers. No gate does that; run it after a change to how the
  processes of a realm work together.
- `-Scenario <name>` runs a single scenario, `-KeepStack` leaves the servers running
  (then use `-NoStack` on subsequent runs for a fast inner loop, and
  `tools/e2e/e2e_down.ps1` when done).

The test stack uses its own ports (auth 13724, realm 18129, REST 18090/18092) and
throwaway databases (`mmo_login_e2e`, `mmo_realm_e2e`), so it coexists with a running
dev stack. Servers must be built with `-DMMO_WITH_DEV_COMMANDS=ON` (the documented
Windows configure line already does this).

### On-demand playtests

`e2e/playtests/` holds slow scenarios that play content the way a player does, with no GM
commands (e.g. `first_quests_no_gm.lua`, about 5 minutes). The default suite only runs
`e2e/scenarios/`, so the nightly, `/release` and `/gate full` never pick them up. Run one by path:

```powershell
powershell -File tools/e2e/e2e_run.ps1 -Scenario e2e/playtests/first_quests_no_gm.lua
```

## Writing a scenario

**First ask whether it has to be a scenario.** Every one is paid for in each nightly and release
check. Rules (spells, procs, combat, AI, loot) belong in a unit test, authored content (quest chains,
encounters, spawns) in a data test under `tools/tests/`. A scenario is for what needs the real stack:
login, relog and persistence, node and shard changes, the packet exchange. Prefer one more assert in an
existing scenario. A new one stays under 20 seconds, waits for conditions instead of sleeping, and
names in its header what a unit test could not have covered. See "Which Test to Write" in
[CLAUDE.md](../CLAUDE.md).

Scenarios are Lua files in `e2e/scenarios/`. Each runs in a fresh client process with a
fresh character (GM level 3), spawned into map 0. A scenario passes when it reaches the
end of the script; it fails on the first failed `Assert`/`Fail` (exit 1), watchdog
timeout (exit 3), or lost connection (exit 4).

```lua
-- Example: verify a GM-granted item arrives in the inventory.
local BOAR_MEAT = 1

GM.AddItem(BOAR_MEAT, 3)
Assert(WaitUntil(function() return GetItemCount(BOAR_MEAT) >= 3 end, 10000, "items arrive"),
	"item count should reach 3")
```

**Unit guids are strings** (e.g. `"0xf1300000280000d4"`) — they don't fit in a Lua
number. Treat them as opaque handles.

### API reference

Control:
| Function | Notes |
|---|---|
| `Log(msg)` | Into console output and transcript |
| `Sleep(ms)` | Keeps the connection pumping |
| `GetTimeMs() -> ms` | Real time for measuring durations. `os.clock` is blocked: on Linux it counts CPU time |
| `Assert(cond [, msg])` | Fails the scenario if `cond` is falsy |
| `Fail(msg)` | Fails immediately |
| `WaitUntil(fn [, timeoutMs [, desc]]) -> bool` | Polls `fn` while pumping; default 10s |

Session (for scenarios that deliberately provoke a disconnect):
| Function | Notes |
|---|---|
| `ExpectDisconnect()` | Losing the realm connection stops being a failure. Arm it **before** the disconnect can happen |
| `IsDisconnected() -> bool` | True once the realm connection has been lost |
| `LastKickReason() -> string` | `"none"` \| `"logged_in_elsewhere"` \| `"banned"` \| `"account_deleted"` \| `"character_changed"` |
| `AcceptQuestFrom(g, questId)` | Accepts a quest at the quest giver `g` like a player: it must offer the quest and stand within reach |
| `AbandonQuest(questId)` | Abandons a quest from the quest log like a player |
| `TurnInQuestAt(g, questId [, rewardChoice])` | Turns a completed quest in at the quest ender `g` like a player, so its `OnQuestReward` triggers run |
| `AddAttributePoint(attributeId)` | Spends one attribute point on that attribute (the server rejects unaffordable points and undefined attributes) |
| `LoginElsewhere([timeoutMs]) -> bool` | Opens a second login-server session on the same account and waits for it to authenticate; default 15s |
| `Reconnect([timeoutMs]) -> bool` | Logs back in and returns to the world over the **same** connectors; default 30s |

Queries (`g` is a guid string; numeric queries return `-1` for unknown units):
`Me()`, `UnitExists(g)`, `GetHealth(g)`, `GetMaxHealth(g)`, `GetLevel(g)`, `GetPower(g)`,
`GetMaxPower(g)`, `IsAlive(g)`, `GetName(g)`, `GetPosX/Y/Z(g)`, `GetDistance(a, b)`,
`HasAura(g, spellId)`, `HasSpell(spellId)`, `GetItemCount(itemId)`, `GetMoney()`,
`GetTradeSkill(skillId)` / `GetTradeSkillMax(skillId)` (own profession skill value / cap, `-1`
when the skill is not known),
`GetXp()`, `GetNextLevelXp()` (own character only),
`GetAttribute(g, attributeId)` (total value of an attribute, ids from `attributes.data`), `GetAttackPower(g)` (melee attack power of a player), `GetAvailableAttributePoints()` and `GetAssignedAttributePoints(attributeId)` (points spent on it, which decide its stages; own character only),
`LastCastResult()` (`"none" | "pending" | "started" | "ok" | "failed:<reason>"`; crafting
failures report the numeric reason, e.g. `failed:21` = skill too low, `failed:22` = inventory full),
`LastSwingError()` (`"none" | "out_of_range" | "wrong_facing" | "target_dead" | ...`),
`SwingErrorCount()`, `SwingRecoveryCount()` (swing outcomes are reported by the server as
*transitions*, so these count changes, not swings: an attack that stays out of range reports
one error, and the swing that lands again reports one recovery),
`FindUnitByEntry(entry) -> g|nil`, `FindUnitByName(name) -> g|nil` (the first call that
meets an unknown player only asks the realm for the name, so poll it with `WaitUntil`),
`FindNearestUnitByEntry(entry, x, y, z, ignored) -> g|nil` (the living creature of that entry closest to a
position, for places with several of one entry — `FindUnitByEntry` yields whichever the client met
first; the optional `ignored` is a table with guids to look past as keys, e.g. `{ [guid] = true }`),
`FindObjectByEntry(entry) -> g|nil` (world objects: chests, doors, ...),
`FindNearestObjectByEntry(entry, x, y, z) -> g|nil` (the one closest to a position, for maps with
several objects of one entry, e.g. the Hollow Choir's seals),
`GetObjectState(g)` (the object's State field; doors: 0 = closed, 1 = open),
`GetObjectDynamicFlags(g)` (what this player may do with it: 1 = interactable, 2 = direct use, see `dynamic_world_object_flags`),
`GetUnitFlags(g)` (the unit's replicated Flags field),
`DespawnReason(g)` (why the server last removed `g` from this client: `"destroyed"` = removed from
the world, `"out_of_sight"` = left our view, `"none"` = never removed),
`SpawnReason(g)` (how unit `g` last appeared: `"spawned"` = just added to the world,
`"came_into_sight"`, `"none"`),
`MeleeSwingCount(g)` (auto-attack swings the server resolved against `g`, hit or miss),
`OffhandSwingCount(g)` (the off-hand swings among them, flagged `LeftSwing` by the server),
`IsAutoAttacking()` (own character; set by the broadcast `AttackStart`/`AttackStop`
packets rather than by the requests we send, so it reports what the server acknowledged),
`SpellGoCount(g, spellId)` (casts of `spellId` by `g` that went off, counted from SpellGo),
`SoundSource(soundId)` (guid of the unit a `PlaySoundById` came from, `"0x0"` for a sound without a
unit, `""` if not heard since `ClearHeardSounds()` or the session started; trigger voice lines
come from their speaker),
`SoundCount(soundId)` (how many `PlaySoundById` packets for `soundId` arrived since
`ClearHeardSounds()` — counts repetitions such as the strikes of the hourly town bells),
`CutsceneStartCount()` / `CutsceneEndCount()` (CutsceneStart / CutsceneEnd packets since the
connection was established), `LastCutsceneId()`, `LastCutsceneEndReason()` (0 finished, 1 skipped,
2 cancelled by the server, -1 before the first CutsceneEnd),
`IsChanneling(g)` (the server sent `g` a ChannelStart and no ChannelUpdate(0) since — what a
real client believes), `ChannelStartCount(g)` (ChannelStart packets received for `g`),
`IsSpellOnCooldown(spellId)` (own character, as the server's cooldown packets left it; the global
cooldown is not tracked), `GetSpellCooldownRemaining(spellId)` (milliseconds left on that cooldown,
0 when there is none),
`CastStartCount(g)` / `LastCastTime(g)` (casts with a cast time another unit started — SpellStart
packets — and the cast time in ms the server announced for the latest one, `-1` if none: shows
cast-time modifiers on creatures),
`PeriodicTickCount(g, spellId)` / `LastPeriodicAmount(g, spellId)` (ticks of `spellId`'s periodic
aura on `g` the server logged — PeriodicAuraLog — and the amount the latest one dealt or healed,
`-1` if none: exact tick values, which a health bar blurs with regeneration),
`GetPeriodicCrits(g, spellId)` (how many of those ticks were critical),
`GetStandState(g)` (0 = Stand, 1 = Sit, 2 = Sleep, 3 = Dead, 4 = Kneel),
`GetSitPoseEmote(g)`, `GetIdlePoseEmote(g)`, `GetSleepPoseEmote(g)`, `GetMoodEmote(g)`,
`GetRunSpeed(g)` (run speed in yards per second as the server last set it: creation or a forced
speed change such as Dash, a slow or `GM.SetSpeed`; `-1` for an unknown unit),
`GetVigor()` / `GetMaxVigor()` (own character's traversal resource as the server last replicated
it; the server writes Vigor only on transitions, so a running drain shows once it ends — see
`traversal_dash.lua`)

Pets (see [docs/pets.md](../docs/pets.md)):
`GetOwner(g)` (the unit's Owner field: `"0x0"` for none, `""` for an unknown unit),
`GetTarget(g)` (the unit's TargetUnit field, same conventions; a creature targets what it attacks),
`CountUnitsOwnedBy(owner [, entry])` / `GetOwnedUnits(owner [, entry]) -> { g, ... }` (living
creatures the client knows that `owner` owns, optionally of one entry: pets, summons),
`GetPet() -> g|nil`, `GetPetName()`, `GetPetEntry()`, `PetKnowsSpell(spellId)` (the summoned
persistent pet as the last `PetSpells` described it; temporary pets have no such state),
`PetSpellsCount()` (`PetSpells` packets received this session), `LastPetResult()` /
`ClearLastPetResult()` (the last `PetResult`, a `pet_result` value, -1 for none),
`PetAttack(g)`, `PetFollow()`, `PetStay()`, `PetSetStrategy(strategy)` (0 Assist, 1 Passive),
`PetDismiss()` (commands to all own pets), `PetRename(name)`

Actions:
`TargetUnit(g)`, `FaceUnit(g)`, `CastSpell(spellId [, g]) -> bool` (faces the target
automatically), `CastSpellOnObject(spellId, g) -> bool` (world-object target, e.g.
the Open spell on a door; chests and quest objects are used the same way, with the generic
Open spell 39 and its 5 s cast — a chest then has its loot window open, a quest object grants
its use credit and runs its `OnInteraction` triggers), `UseObject(g)` (uses a world object without a spell:
mailboxes, and every object while in godmode), `CancelCast()`, `StartAttack(g)`, `StopAttack()`,
`MoveTo(x, y, z [, timeoutMs]) -> bool` (nav-mesh pathing),
`SendChat(msg [, channel [, target]])` (channel `"say"` (default), `"party"`, `"yell"`, `"emote"`, `"guild"`, `"general"` or `"whisper"`, which needs the target name), `GetWhisperCount()` and `GetLastWhisper()` for whispers received,
`GetLastSystemMessage()` for the last line without a speaker (e.g. from a trigger's BroadcastMessage action, `""` if none came yet),
`GetPartyChatCount()` and `GetLastPartyChat()` for party chat received (the own messages too),
`GetWorldNoticeCount()` and `GetLastWorldNotice()` for the notices of the realm (game::world_notice, -1 for none),
`GetGuildChatCount()` and `GetLastGuildChat()` for guild chat received, `GetSayCount(g)` and `GetLastSay(g)`
for what a creature said within earshot (its say lines, e.g. from a trigger's Say action), `GuildInvite(name)`,
`HasGuildInvitation()`, `GuildAccept()`, `GuildLeave()`, `LastGuildCommandResult()` / `ClearLastGuildCommandResult()` (game::guild_command_result, -1 for none),
`CompleteTutorialLesson(id)`, `SetTutorialEnabled(on)`, `ResetTutorial()` (sent to the realm only: the
state below changes with the next login, so it shows what was stored), `TutorialStateCount()` /
`IsTutorialStateKnown()` (states received since the connection was established), `IsTutorialEnabled()`,
`IsTutorialLessonDone(id)`, `IsTutorialIntroQuestRewarded()`,
`InviteToParty(name)`, `AcceptPartyInvitation()` (once `HasPendingPartyInvitation()` is true; without an
invitation the realm only answers that there is none), `LeaveParty()`,
`IsInParty()`, `GetPartyMemberCount()`, `IsPartyMemberOnline(name)` (as the group list has it), `EquipFromBackpack()` (asks the server to equip every
backpack item; empty slots and unwearable items are rejected harmlessly),
`SortInventory()` (stacks up and sorts backpack and bags; the server drops requests closer together than
half a second), `SplitBackpackItem(packIndex, destPackIndex, count)` (splits a stack into an empty
backpack slot, sent unchecked), `GetBackpackItem(packIndex)` / `GetBackpackItemCount(packIndex)` (item id /
stack count in a backpack slot, `0` if empty; all indices 0-based),
`EquipBackpackItemTo(packIndex, equipSlot)` (moves backpack slot `packIndex`, 0-based, into an
equipment slot, e.g. 16 = off hand, which auto-equip never picks for a one-handed weapon, or 86 =
the glider slot),
`SetLandingHeight(y)` (ground height the next `Jump` lands at; default: where the jump starts — the
bot has no ground query, so a jump from a height needs it), `Jump() -> bool` (MoveJump; the bot then
falls with the server's fall gravity), `OpenGlider() -> bool` / `CloseGlider() -> bool`
(MoveStartGlide / MoveStopGlide while in the air; a glide the server refuses comes back as
ForceStopGlide, which the bot answers by closing the glider), `SetGlideDirection(x, z)` (horizontal
steering, 0/0 for none), `IsGliding()`, `IsFalling()` (in the air after a jump),
`WaitUntilLanded(timeoutSeconds) -> bool` (blocks until the bot is down at its landing height;
updraft area triggers lift a gliding bot like the client),
`LootUnit(g)` (opens the loot window on a corpse or world object; the character must
be within loot range), `TakeLootItem(slot)` (takes the item in a slot of the open loot window,
slots count from 0), `ReleaseLoot(g)` (closes it),
`SelectGossipOption(npc, menuId, optionId)` (picks an option of an npc's gossip menu; the server
accepts it only on a page the npc offers this character — the root menu or a page reachable from it
through `GossipMenu` options — and only if the option's condition is met, so a refused option simply
has no effect),
`BuyBankBagSlot(g)` (opens the bank at the banker `g` and buys the next bag slot) and `GetBankBagSlotCount()`,
`BuyBagSlot(kind, expectedCount)` (buys a bag slot, kind `"character"` or `"realm"`; `expectedCount` is how many of them are bought
already), `LastBuyBagSlotResult()` (`buy_bag_slot_result`: 0 = bought, 2 = not enough gold, 3 = another count; -1 until the answer comes)
`GetBagSlotCount(kind)`, `SetLootToRealmBags(enabled)` and `IsLootToRealmBags()`, see [docs/bag-slots.md](../docs/bag-slots.md),
`GetItemAt(bag, slot)` (item id, 0 if empty, -1 if the item is not known yet, right after entering the world) and `MoveItem(srcBag, srcSlot, dstBag, dstSlot)` (sent unchecked): bag 255 with the slot
in it, e.g. 23 for the first backpack slot, or the slot of a bag (19-22, 87-90, realm bags 91-94) with the slot in that bag,
`UseItem(itemId [, g]) -> bool` (uses an item from the backpack, optionally on a unit, e.g. a quest
item whose spell targets a creature; false if the backpack holds no such item),
`DoEmote(emoteId)` (emote 4 = Sit, a pose emote that toggles: performing it again
stands the character up), `CyclePose()`,
`SendAreaTrigger(areaTriggerId)` (reports area-trigger entry — the real client
detects the overlap locally, the headless client reports it explicitly; the
server validates the player's position, so walk inside the area first),
`SendAreaTriggerLeft(areaTriggerId)` (reports that the character left it; the server fires a trigger
once per visit, so report this before entering the same one again)

GM commands (server must run with dev commands; the test account has GM level 3):
`GM.AddItem(itemId, count)`, `GM.LearnSpell(spellId)`, `GM.LearnEmote(emoteId)`, `GM.LevelUp(levels)`,
`GM.ClassLevelUp(levels)` (levels the active class, not the character),
`GM.PetAdd(petEntry)` / `GM.PetRemove(petEntry)` (grant / delete a stored pet of the selected
player, else the test character), `GM.PetTame()` (tames the selected creature, ignoring the
level check) and `GM.PetMake()` (the selected creature becomes a temporary pet without a
duration), the latter two act on the current selection (`SetTarget`),
`GM.GiveMoney(copper)`, `GM.CreateMonster(entry) -> g` (waits for the spawn),
`GM.DestroyMonster(g)`, `GM.CreateObject(entry [, state]) -> g` (spawns a temporary
world object at the player's position facing the player's direction; waits for the
spawn; doors: state 0 = closed), `GM.DestroyObject(g)`,
`GM.CheckLoS(g) -> bool` (server-side line of sight check from the player to the
object/unit with that guid; waits for the result — check against a unit on the far
side of a door, never the door itself, since its own geometry occludes its center),
`GM.KillTarget()` (tags an untagged creature to the GM
character first, so the kill grants real kill xp and quest kill credit),
`GM.Worldport(map, x, y, z, facing)` (waits for the teleport, or until the realm refuses it),
`GM.PlayCutscene(cutsceneId)` (plays a cutscene for this character, see "Cutscenes" below),
`GM.Summon(playerName)` (teleports that player to this character, across maps and into instances),
`GM.GotoPlayer(playerName)` (the other way round), `GM.Follow(playerName)` (follows that player into every instance until
one of the two logs out; `GM.Follow("")` stops it),
`GM.Revive()` (revives the current target, or the character itself without one),
`GM.SetSpeed(yardsPerSecond)` (7 is normal), `GM.AcceptQuest(questId)` (no questgiver needed),
`GM.SetTimeOfDay("HH:MM[:SS]" [, transitionSeconds]) -> "HH:MM:SS"` and
`GM.ResetTimeOfDay([transitionSeconds]) -> "HH:MM:SS"` (change the realm-wide time of day,
default transition 8s; wait for the resulting GameTimeInfo and return the time it carries —
realm state that outlives the scenario, so always reset it before the scenario ends),
`GM.ScheduleShutdown(seconds) -> seconds` and `GM.CancelShutdown() -> true` (schedule or
cancel the realm's scheduled shutdown, needs gm_level 3; wait for the realm's
ShutdownCountdown announcement and return its seconds, `GM.CancelShutdown` returns whether it
announced the cancellation — a shutdown that runs out stops the shared test stack, so always
cancel it within the scenario, and never pass 0 seconds),
`GM.GetNodes() -> { { name, retiring, players, capacity, shards, dungeons = { { id, map, players } } } }`,
`GM.RetireNode(name [, seconds])`, `GM.KeepNode(name)` and `GM.DrainShard(id)` (the pool of world nodes, see docs/world-shards.md),
`GM.CreateGuild(name)` (founds a guild led by the character; it persists, so leave it again
with `GuildLeave()`, which disbands a guild the character leads),
`GM.TurnInQuest(questId [, rewardChoice])` (quest must be objective-complete; no
quest ender needed, so the ender's `OnQuestReward` triggers do not run), `GM.ClearInventory()` (destroys all backpack items, keeps
equipment), `GM.DamageTarget(amount)` (deals raw damage to the current target through the
normal damage path, so `OnHealthDroppedBelow` triggers, threat and death handling
all run — use it to walk a boss across its phase thresholds instead of depending
on the test character's damage output, which cannot chew through an elite's
health pool quickly or reliably; also tags the creature like `GM.KillTarget`),
`GM.SetInstanceVariable(key, value)`,
`GM.ResetCooldowns()` / `GM.Heal()` / `GM.RestorePower()` (clear every spell, category and
global cooldown, a creature's combat AI spells too, and the client's whole cooldown display; heal
to full; or fill mana/rage/energy - of the current target, or of the GM when nothing is targeted; `TargetUnit("0x0")` clears the
target, and you need to: with an enemy selected, `GM.ResetCooldowns()` resets *its* cooldowns, not
yours. Ordered with the requests that follow, so a cast right after a reset is not refused),
`GM.Godmode(enable)` (toggles damage immunity on the GM character;
school-agnostic, covers auto-attacks, periodic auras and spell effects alike —
use to survive content the level-10 test character otherwise cannot, and disable
it again before asserting anything about the fight's actual outcome),
`GM.Invisible(enable)` (hides the GM character from players and creatures; persisted per
character, like godmode)

### Gotchas

- `Reconnect` deliberately reuses the existing connector objects rather than building fresh
  ones, because that is what the game client does — it keeps one connector for the whole
  process. Session state left installed on a connector (the packet cipher, above all) is
  invisible to any test that reconnects with a new object. A stale cipher surfaces as
  "Received a malformed packet" the instant the realm answers, never as a decryption error.
- `Reconnect` clears any `ExpectDisconnect()` the scenario armed: the new session is a fresh
  one, so a drop after it fails the run again unless you arm it a second time. It also ends the
  session opened by `LoginElsewhere`, so the pair can be used repeatedly to relog.
- `LoginElsewhere` stops at the login server on purpose: the duplicate-login displacement
  fires as soon as `LogonProof` succeeds, so picking a realm and a character would only make
  the scenario slower. It also means the second session never enters the world — don't reach
  for it as a way to get a second character in play.
- `GM.Godmode` and `GM.Invisible` are persisted per character by the realm: they survive ports and
  relogs, so turn them off at the end of a scenario that uses its own character.
- `GM.CreateMonster` spawns the monster **at the player's position**. Spells with an
  in-front requirement can never validate at zero distance — step aside first with
  `GM.Worldport` (see `spell_cast_smoke.lua`).
- Character names are 3–12 letters, no digits (realm-side validation).
- The default test character is a Mage (mana), so it can cast most spells after
  `GM.LearnSpell`. Useful ids on the current dev data: Fireball = spell 4,
  Frost Armor (instant self-buff with aura) = spell 6, Training Dummy = creature 40,
  Chunk of Boar Meat = item 1.
- The server never echoes your own movement back, so `GetPosX/Y/Z(Me())` and
  `GetDistance` resolve the self position from the client's simulated movement state
  (kept honest by server-side movement validation).
- Scenarios expected to fail (negative controls) are registered in `$expectedFailures`
  inside `tools/e2e/e2e_run.ps1`.
- Header directives (first comment lines of a scenario): `-- e2e-class: <id>` picks the
  character class (each class gets its own character), `-- e2e-timeout: <seconds>`
  extends the 120s default for long scenarios, and `-- e2e-own-character: <letters>`
  gives the scenario a dedicated character so it does not share progression state with
  other scenarios of the same class (see `escort_cut_short.lua`, whose quest chain state
  must be clean).
- `-- e2e-companions: <count> <script>` gives the scenario extra players: `<count>` clients that run
  `e2e/companions/<script>.lua` while it runs, each with its own GM account. Their characters
  belong to this scenario alone, because characters keep their position: they are named `Crowd`, then the
  letters of `e2e-own-character` (required here, at most 6), then `a`, `b`, ..., e.g. `Crowdcrga`. Wait
  for them with `FindUnitByName` (see `crash_in_group_dungeon.lua`). The runner stops them afterwards; their output is in `e2e/runtime/logs/companion_<n>.*`.
- `-- e2e-companions-gm: 0` gives the companions ordinary accounts. Game masters skip the login queue.
- `-- e2e-stack: shards` runs the scenario on a stack with two world nodes (`e2e_up.ps1 -Shards`): two
  shards per map, the second one opened for the second player, and a world that is full with four
  players per map. Players connect to the first node themselves and reach the second one through the realm.
  The runner runs these after all others and brings up the other stack in between.
- `-- e2e-stack: direct` is the same with players connecting to both nodes themselves, which a change of the
  shard without a loading screen needs, and a limit of five players. `-- e2e-stack: onenode` runs both shards on one node.
- `-- e2e-stack: merging` is `direct` with up to three players per shard, so that a shard can be closed with `GM.CloseShard(id, seconds)`;
  see `e2e/shared/merging.lua`. `mixedmerging` has one node that players reach through the realm.
- `-- e2e-stack: retiring` has two nodes and one shard per map, as production has, to retire a node; see `e2e/shared/retiring.lua`.
- `-- e2e-kills-server: 1` brings the stack up again after the scenario, which kills one of the servers (`e2e/shared/kill_node.lua`: a world node, a realm worker or the hub, which `RestartHub()` starts again).
- `-- e2e-stack: workers` is `direct` on a realm of a hub and two workers (`e2e_up.ps1 -Shards -AllDirect -Workers`), see `e2e/shared/workers.lua`.
  `GetRealmPort()` tells the worker a client is on, `SetRealmPort(port)` makes the next login go to that one (0 = the one the login server names).
- `-- e2e-stack: proxied` runs the scenario on a stack whose node has no public address, so that all packets go
  through the realm. On the normal stack the client connects to the world node itself.
- `SetMeasuring(enabled)`, `GetRealmLatency()` and `GetNodeLatency()` (ms, -1 while unknown),
- `IsDirect()`, `IsNodeConnected()`, `CutNodeConnection()`, `CutNodeOnTransfer()` and `AcceptPartyOnTransfer()` (at the next map change),
  `SetNodePort(port)` (0 = the real one), `Relogin([whileEntering])`, `TryReconnect()` (false if the login is
  refused) and `LastEnterWorldFailure()` test the connection to the world node, see the `node_*` scenarios.
- `PlayCharacter(name [, timeoutMs]) -> bool` changes to another character of the account, over the same connection, and creates it if it
  does not exist. A known character enters in the moment of the logout, while the last one is still being saved. As long as the realm
  answers that a character is being saved, it tries again; default 60 s. `play_character` in the transcript has the number of refusals.
  Any other refusal fails the scenario and names the code. All scenarios of a stack share the account, so leave nothing in its realm bags.
- Every run of `realm_bags` that gets as far as the purchase uses up one of the four realm slots of the account. On a stack that is kept (`-KeepStack`, `-NoStack`)
  it therefore runs four times at most.
- `GetShardChanges()`, `GetLoadingScreens()` and `LastShardChangeMs()` (from the word of the old node to the own
  character of the new one) tell how the player got to another shard. `IsWaitingNodeConnected()`,
  `CutWaitingNode()` and `SetWaitingNodeUnreachable(bool)` deal with the second connection, on which the client waits
  at the new node. `OnNextSwitch("logout" | "disconnect" | "leave_group" | "fall")` does something at the moment of the
  switch, `ArrivalMaxVigor()`, `ArrivalHealth()` and `ArrivalMaxHealth()` tell how complete the character was at first sight, and `SetConnectionDelay(realmMs, nodeMs)` stretches such moments. `e2e/shared/seamless.lua` has what the
  `seamless_*` scenarios share; set `COMPANION` to the name of the companion and load it with `dofile("e2e/shared/seamless.lua")`.
- `GetKnownName(guid)` is the name the realm last gave this client for a player. `e2e/shared/rest.lua` calls the REST APIs: `Rest(path [, form])` of the realm, `LoginRest(path [, form])` of the login server.
- `ReleaseSpirit()` revives the dead character at its bind point, as a player does it.
- `SendMail(recipient, money)`, `RequestMails()`, `GetMailCount()` and `TakeMailMoney(index)`.
- `e2e_run.ps1 -RealmDelay <ms>` / `-NodeDelay <ms>` hold back what the clients receive on one of the two
  connections. The suite has to be green either way: nothing may rely on an order between them.
- Where a scenario leaves the character is shared state too: the next scenario of the
  same class starts there, and most scenarios port only relative to where they stand
  (`GM.Worldport(0, GetPosX(me) + 3, ...)`). A scenario that travels to another
  settlement or into a dungeon must therefore take its own character, or every later
  scenario of that class runs from there (see `haven_road_mechanics.lua`, `hollow_choir_*`).
- The runner retries a scenario **once** on infrastructure failures (exit 2/3/4 —
  connect, timeout, disconnect) because a reconnect within ~1s of the previous
  session can race server-side session cleanup. Assertion failures (exit 1) are
  never retried. Retries show up in the console output and as `attempts` in
  `summary.json`.

## Reading results (for agents)

- `e2e/runtime/logs/summary.json` — suite outcome, per-scenario exit codes and durations.
- `e2e/runtime/logs/<scenario>.jsonl` — one JSON event per line: actions, assertion
  results, `wait_until` outcomes, errors, final `scenario_end` with exit code. Flushed
  per line, so it's complete even after a crash.
- `e2e/runtime/logs/<scenario>.out.log` — full client console output.
- Server logs: `e2e/runtime/{login,realm,world}/logs/*.log` — the world log is where
  movement-validation and spell-validation errors show up.

## Layout

```
tools/e2e/           e2e_up.ps1 / e2e_down.ps1 / e2e_run.ps1 / e2e_common.psm1
src/e2e_client/      headless client (ported mmo_bot core) + Lua scenario engine
e2e/scenarios/       committed test scenarios (*.lua)
e2e/companions/      scripts of the extra players some scenarios ask for (*.lua)
e2e/shared/          Lua helpers several scenarios load with dofile (the way to a key, for example)
e2e/runtime/         generated: configs, pids, logs, transcripts (gitignored)
```

## Cutscenes

This client has no screen, so it does not play a cutscene: when the server starts one, it answers
that it plays and skips it in the same breath. That matters because a brand-new human character is
shown its intro on the first world entry, and a character in a cutscene can neither cast nor attack.

A scenario that tests cutscenes takes over with `SetCutsceneAutoSkip(false)` and sends the answers
itself: `CutsceneBegin(id)` (the server starts moving the point of view along the camera path) and
`CutsceneEnd(id, skipped)`. While the cutscene runs, the client is sent what is around the camera,
so `FindUnitByEntry` finds creatures far from the character; the character itself carries unit flag
`0x40`. See `cutscene_camera_view.lua` and [docs/cutscenes.md](../docs/cutscenes.md). Switch the
auto skip back on at the end of the scenario.
