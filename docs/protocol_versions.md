# Protocol versions

Two constants describe what a binary can say on the wire:

| Constant | Defined in | Current |
|---|---|---|
| `mmo::auth::ProtocolVersion` | [auth_protocol.h](../src/shared/auth_protocol/auth_protocol.h) | 28 |
| `mmo::game::ProtocolVersion` | [game_protocol.h](../src/shared/game_protocol/game_protocol.h) | 65 |

When they disagree between two peers, the handshake is refused. When they *agree* but the
formats do not, nothing is refused — the peers authenticate and then misread each other,
which surfaces later as a malformed packet, a wrong field, or a crash with no obvious
connection to the change that caused it. That failure mode is the whole reason the bump
matters, and the reason it is now enforced rather than remembered.

## When to bump

Bump when a peer built against the previous revision would misread anything:

- an opcode added, removed, renumbered, or **reordered** (several enums use implicit
  values, so inserting in the middle silently renumbers everything after it)
- a packet payload changed — a field added, widened, narrowed, reordered, or removed
- packet framing or the game cipher changed
- the meaning of an existing field changed, even with the layout untouched

Do **not** bump for comments, formatting, or server-internal changes that never reach a
socket.

After bumping, re-record the fingerprint:

```bash
python tools/protocol_version_check.py --update
```

## What enforces it

| Layer | Catches | Where |
|---|---|---|
| `tools/protocol_version_check.py` | opcode/enum changes, **field indices**, framing, cipher — **hard failure** | first step of `tools/gate/verify.ps1`, and CI on push to `develop` |
| `tools/tests/test_protocol_version_check.py` | the checker itself silently breaking | second step of the gate |
| `tools/gate/serialization_warning.py` | `io::read`/`io::write` edits on a branch with no version bump — **advisory** | the review step of `/gate` |
| Handshake checks | an actual mismatched peer, at runtime | login, realm and world servers (see below) |

### What the fingerprint does and does not cover

It covers files that define a wire structure **together with its serializer**, or that define
the indices and framing those structures travel in. For the game protocol that deliberately
includes the field layer — `object_type_id.h` (`object_fields`), `field_map.h`,
`movement_info.h` — plus the standalone payload structures `character_view.{h,cpp}`,
`mail.h`, `trade_skill_data.h`, `pet_packets.h` and `game.h`. The field layer matters most: `FieldMap` indices go out in every
`UpdateObject` and `object_fields::UnitFields` is numbered implicitly, so adding a unit stat
in the middle renumbers every field after it. That is ordinary gameplay work that looks
nothing like a protocol edit, and it is the likeliest wire break in this codebase.

What it does **not** cover is a payload assembled inline in a packet handler — an
`io::write<uint32>` added next to the others in a `Player::` or `World::` method, of which
there are hundreds across the three tiers. Fingerprinting that would mean fingerprinting most
of the server code, and the resulting false-positive rate would make the check worthless. That
gap is the advisory's job, and it is why the constants still carry a note telling you to
think. If you add a new *structure* with its own serializer, add its file to `PROTOCOLS`.

If you change the tracked file set or the normalization, bump `FINGERPRINT_FORMAT` in the
checker and re-record with `--update --migrate`. Old fingerprints then compare as
"incomparable" rather than as a wire change, which avoids a spurious version bump — the
migration prints which protocols it re-recorded without one, so the two cannot be confused.

## Where a mismatch is caught at runtime

| Link | Checks | Enforced in |
|---|---|---|
| client → login | auth + game | [player.cpp](../src/login_server/player.cpp) `HandleLogonChallenge` |
| realm → login | auth + game | [realm.cpp](../src/login_server/realm.cpp) `HandleLogonChallenge` |
| world → realm | auth + game | [link_login.cpp](../src/shared/realm_link/link_login.cpp) |
| client → realm | *nothing* | — |

The client never presents a *protocol* version to the realm. Its `AuthSession` packet does
carry the client build number ([player.cpp](../src/realm_server/player.cpp) `OnAuthSession`),
but that check only warns in debug and is compiled out entirely in release, so it enforces
nothing. The link does not need its own version: a client cannot reach a realm without a
session the login server issued, and the login server has already checked both of the
client's versions by then. The realm's own game protocol version is checked when it registers
with the login server, so both ends have been verified by a third party before they ever
speak.

Rejections are reported as `FailVersionUpdate` when the peer is older and
`FailVersionInvalid` when it is newer.

### Deployment consequence

Because the login server validates `game::ProtocolVersion` — for clients and for realms —
**bumping either constant means rebuilding and redeploying all three tiers together.** A
login server left on an older build will reject every realm and every client. There is no
staged-upgrade path, which suits `compose.yml` deploying the three as a unit. `game` moves
more often than `auth`, so this is the constant that will usually force the redeploy.

## Version history

`auth::ProtocolVersion` covers all three links that use the auth protocol — client↔login,
login↔realm and realm↔world — so a change confined to one of them still bumps the version
for the others. That is coarse on purpose: one constant that is always right beats three
that are individually forgettable.

### auth

| Version | Date | Change |
|---|---|---|
| 28 | 2026-12-31 | Loot into realm bags: `CharacterData` has a uint8 behind the number of realm bag slots, 1 if looted items go into the realm bags first |
| 27 | 2026-12-30 | Bag slots: `CharacterData` has uint8 number of additional bag slots and uint8 number of realm bag slots behind the number of bank bag slots |
| 26 | 2026-12-30 | The character transit state between two world nodes ends with a float, the filled share of the breath |
| 25 | 2026-12-30 | The client payload inside the realm->world `BugReport` starts with a uint8 `bug_report_kind` (game 61) |
| 24 | 2026-12-26 | A new hub takes over workers and world nodes: `realm_link_packet::Resume` of who logs in has uint64 number behind the hub token. New `world_realm_packet::NodeReport` (node to hub, in parts): uint8 isLast, then four lists with a uint32 count: links (uint16 worker, uint64 link, 32 bytes secret), instances (16 bytes id, uint32 map), characters (uint64 character, uint16 worker, stay), kept stays (uint64 character, stay); a stay is as in `KeptStay`. `realm_world_packet::KeptSavesDone` has uint64 session number behind the `KeptStay` |
| 23 | 2026-12-25 | A map change asks for its place first: world->realm `TeleportRequest` has uint32 number behind the character id and only asks; realm->world `TeleportAnswer` (uint64 character, uint32 number, uint8 isGranted) appended; a mail is a kept save: world->realm `MailDraft` starts with uint64 save, uint64 character, and the draft has uint64 id in place of the sender, realm->world `MailDraftResult` has uint64 save behind the character |
| 22 | 2026-12-25 | Confirmed saves: `CharacterData`, `QuestData`, `SaveInventoryItems`, `DeleteInventoryItems` and `PetData` (world->realm) start with uint64 save, the inventory packets lose their operation id; realm->world `SaveDone` instead of `InventoryOperationResult`; `PlayerCharacterJoin` has uint64 session and uint32 stay behind the character data; `WorkerLinkLost` lists what the node keeps; new realm->world `WriteKept`, `ForgetKept`, `KeptSavesDone` and world->realm `KeptSaves`, `KeptWritten` |
| 21 | 2026-12-25 | realm->login `Workers` (0x05): address, port, players and limit of every worker of a realm that consists of several processes, from which the login server chooses the address in the realm list |
| 20 | 2026-12-25 | World nodes use `realm_link_packet` as well: login at the hub with kind, public address and port, and build version, list of workers, links to every worker. `realm_world_packet` and `world_realm_packet` are the content of its messages now and lose `LogonChallenge` and `LogonProof`; `PropagateMapList` loses address and port; world->realm `WorkerLinkLost` (uint16 worker, uint64 link) appended |
| 19 | 2026-12-25 | Deleted accounts: login->realm `AccountDeletionsAvailable` (empty) and `AccountDeletions` (uint64 id and token of the position asked for, uint8 isKnown, uint16 count, per entry uint64 id, token and account id); realm->login `AccountDeletionsRequest` (uint64 id and token of the last finished entry, 0 for the beginning). `session_kick_reason::AccountDeleted` (3) and `CharacterChanged` (4) |
| 18 | 2026-12-25 | Links between the processes of a distributed realm: `realm_link_packet` (login, resume, numbered messages of the message bus, confirmations; op codes for the links between workers). Nothing changes on the links that existed before |
| 17 | 2026-12-22 | Merging shards: realm->world `EndShard` (instance id, uint8 hasEnded: 0 if the shard stays open after all); `ResetInstance` ends with uint8 isForced; `MoveToShard` modes `Forced` and `ForcedLoadingScreen`; `PlayerCharacterJoin` has uint8 landsSafely before the join mode; world->realm `TeleportRequest` ends with uint8 landsSafely |
| 16 | 2026-12-22 | Seamless shard change: realm->world `ReserveCharacter`, `CancelReservation`, `HandOverCharacter`; world->realm `ShardMoveReady`, `ShardMoveRefused`, `ReservationStatus`, `HandOverGivenUp`, `CharacterTransit`; `world_left_reason::ShardChange` (before `Unknown`); `MoveToShard` ends with uint8 `shard_move_mode`; the ticket flag of `PlayerCharacterJoin` is a `join_mode`, and `Adopt` is followed by uint64 ticketId and a `CharacterTransit`. Subsystem id 4 `SEAMLESS_SHARDS` (realm-owned) |
| 15 | 2026-12-22 | Direct node connection: world->realm `PropagateMapList` ends with the public address (uint8-counted) and uint16 port of the node's player server, empty if players reach it through the realm. realm->world `PlayerCharacterJoin` ends with uint8 GM level and uint8 has-ticket, followed by uint64 ticket id and 32 bytes of key. realm->world `SetGmFlags` (uint64 character guid, uint8 flags) and world->realm `PlayerCharacterPrepared` (packed guid, instance id) appended; `world_left_reason::ConnectionLost` inserted before `Unknown` |
| 14 | 2026-12-21 | World shards: realm->world `CreateShard` (instance id, uint32 map id), `MoveToShard` (uint64 character guid, instance id) and `CancelMoveToShard` (uint64 character guid), and world->realm `ShardCreateFailed` (instance id) appended; world->realm `PropagateMapList` ends with a uint32 player capacity. A character only joins a persistent map in an instance the realm ordered before |
| 13 | 2026-11-01 | Persistent pets: realm->world `PlayerPetData` (uint64 character guid + uint8-counted `PersistentPetData` list, sent right after `PlayerCharacterJoin`) and `PetCreated` (character guid + the created pet), world->realm `PetData` (the same list, sent with every character save and on every stored pet change) and `CreatePet` (character guid + the pet to create, id 0). `PersistentPetData` is written by `src/shared/game_server/pets/persistent_pet.cpp` |
| 12 | 2026-10-29 | Data-driven attributes: `CharacterClassData` (inside CharacterData and the world->realm character updates) carries `MaxAttributes` (10) spent-point counts instead of 5, followed by a uint32 `attributeLayout` |
| 11 | 2026-10-20 | Realm selection redesign: every `RealmList` entry carries a trailing uint8 `realm_population` band and a uint32 player count, which is exact only for GM accounts and `HiddenRealmPlayerCount` (0xFFFFFFFF) for everyone else |
| 10 | 2026-10-19 | GM observation: CharacterData carries uint8 gmFlags after isGameMaster; realm→world TeleportRequest carries the target InstanceId |
| 9 | 2026-10-13 | Instance reset: realm→world `ResetInstance` request |
| 8 | 2026-10-04 | Scheduled realm shutdown: realm→world `Shutdown` opcode; `session_kick_reason::RealmShutdown` |
| 7 | 2026-10-03 | In-game bug reports and subsystem status: realm→world `BugReport` (identity + client payload) and `SetSubsystemEnabled`, world→realm `BugReportResult` and `SubsystemStatus` |
| 6 | 2026-09-21 | Realm-wide time of day: `TimeOfDay` realm→world opcode (absolute time of day + client transition length) |
| 5 | 2026-08-11 | The world→realm handshake carries both protocol versions, and the realm validates them (`1c87e67d`'s link was the last one negotiating nothing) |
| 4 | 2026-08-11 | Duplicate login prevention: `AccountKicked` and `KickAccount` opcodes, `session_kick_reason` on the wire (`1c87e67d`) |
| 3 | 2026-06-16 | Account and realm feature management: `AccountFeatures` opcode, feature list on `ClientAuthSessionResponse` (`cb0c54d0`) |
| 2 | 2025-03-14 | Linux clock fixes and overflow handling (`c885abc7`) |
| 1 | — | Initial |

### game

| Version | Date | Change |
|---|---|---|
| 65 | 2027-01-02 | Performance display: client `Ping` (answered by the server the connection ends at) and `PingNode` (passed on by the realm to a node without a direct connection), both with a uint32 sequence; server `Pong` with the same sequence |
| 64 | 2026-12-31 | Loot into realm bags: player field `LootToRealmBags` (owner only) at the end of the player fields, `client_realm_packet::SetLootToRealmBags` (uint8 enabled; node opcode) appended |
| 63 | 2026-12-30 | Bag slots: the player fields `ExtraBagSlot_1` and `RealmBagSlot_1` (4 guids each), `ExtraBagSlotCount` and `RealmBagSlotCount` (all owner only) at the end of the player fields. Slots 87 to 90 of bag 255 are the additional bag slots, 91 to 94 the realm bag slots. `player_login_response::CharacterBeingSaved` (4) appended: the character, or the last one of the account, is still being saved. `client_realm_packet::BuyBagSlot` (kind, expected number of slots; node opcode) and `realm_client_packet::BuyBagSlotResult` (kind, result, number of slots) appended |
| 62 | 2026-12-30 | Breath: player fields `Breath`, `MaxBreath` and `BreathRate` (floats, owner only) at the end of the player fields; GM opcode `CheatSwimSpeed` (float) |
| 61 | 2026-12-30 | Feedback hub: the client `BugReport` payload starts with a uint8 `bug_report_kind` (0 problem, 1 wish), what the player chose in the window |
| 60 | 2026-12-25 | `world_notice::ServicesUnavailable` (2) and `NoPlace` (3): what the player asked for is not possible now, or there is no place on the map they wanted to go to. No packet changes |
| 59 | 2026-12-24 | Field visibility: object updates and creation blocks of units and players carry only the fields their receiver may see (see [field-visibility.md](field-visibility.md)), creation blocks 0 for the others. Clients redraw another player's equipment on changes of its `VisibleItem` fields instead of its inventory slots, which they are no longer sent. `VisibleItem1_CREATOR` no longer shares its index with `TalentPoints`, which moves it and every later player field up by one |
| 58 | 2026-12-24 | No change on the wire: `FieldMap` keeps its change marks in as many words as the object has fields. The bump is only there because `field_map.h` belongs to the fingerprinted files; the tests in `test_field_map.cpp` compare the bytes with ones built by hand |
| 57 | 2026-12-23 | Game master commands for the pool: client->realm `GmShardDrain` (uint8-counted shard id), `GmNodeList` (empty), `GmNodeRetire` (uint8-counted node name, uint32 seconds) and `GmNodeRetireCancel` (uint8-counted node name), realm->client `GmNodeListResult` (see `game/shard_list.h`) |
| 56 | 2026-12-22 | Merging shards: realm->client `WorldClosing` (uint8 world_closing_notice, uint32 seconds, uint8-counted name), client->realm `SwitchWorldNow` (empty) and `GmShardClose` (uint8-counted shard id, uint32 seconds) |
| 55 | 2026-12-22 | Attribute stages: new player field block `AttributePointsAssigned` (assigned points, one byte per attribute id, capped at 255) after `AttributePointCost`, which shifts `TalentPoints` and every later player field by 3 |
| 54 | 2026-12-22 | Critical ticks: `PeriodicAuraLog` carries a uint8 crit flag right after the uint32 aura type, for damage, heal and energize ticks (always 0 for energize) |
| 53 | 2026-12-22 | Seamless shard change: realm->client `PrepareNode` (EnterNodeData) and `CancelNode` (uint64 ticketId), node->client `SwitchNode` (uint64 ticketId) and `ShardArrived`, client->node `ShardArrival` (MovementInfo); subsystem id 5 `SEAMLESS_SHARDS` joins `SubsystemStatus` |
| 52 | 2026-12-22 | Tutorial progress per account: realm->client `TutorialState` (uint8 enabled, uint8 introQuestRewarded, container<uint16> uint16 lesson ids), client->realm `TutorialLessonCompleted` (uint16), `TutorialSetEnabled` (uint8) and `TutorialReset` (empty), all appended at the end; new subsystem `Tutorial` (4) |
| 51 | 2026-12-22 | Name check on the character creation screen: client `CheckCharacterName` (container<uint8> name) and server `CharacterNameChecked` (name, uint8 `character_name_result`), both answered by the realm and appended at the end |
| 50 | 2026-12-22 | Direct node connection: realm->client `EnterNode`, node->client `NodeChallenge`, `NodeProof` and `NodeFarewell`, client->realm `NodeConnectionLost`, client->node `NodeProof`, client->both `KeepAlive`; `player_login_response::ConnectionLost`; every shard of `GmShardListResult` ends with a uint8 for whether its node is reached directly. Client and node speak the game protocol on a connection of their own, see [world-shards.md](world-shards.md) |
| 49 | 2026-12-21 | World shards: `PartyMemberStats` status flag `OtherShard`, `WorldNotice`, `GmShardList`, `GmShardGoto`, `GmShardListResult`, `LoginQueueStatus`, `LoginQueueReady`, `LeaveLoginQueue`; `game::unit_flags::Elite = 128` appended to the unit flags: clients show an elite badge on nameplates |
| 48 | 2026-12-18 | `spell_cast_result::FailedNoPath` appended after `FailedEquippedItemRequirement` (server `SpellFailure` / cast result payloads): a charge has no path to its target, or only one more than 50% longer than the spell range |
| 47 | 2026-12-18 | Client `SortInventory` (no payload) appended, proxied to the world node: stacks up and sorts backpack and bags. The existing client `SplitItem` (uint8 source bag, source slot, target bag, target slot, count) is now handled by the world node |
| 46 | 2026-12-10 | Unit field `AttackSpeedMultiplier` (float) appended after `PowerRegen`; every player field moves up by one. Clients play attack swing animations at this speed |
| 45 | 2026-12-08 | `spell_cast_result::FailedEquippedItemRequirement` appended after `FailedTargetTooHighLevel` (server `SpellFailure` / cast result payloads): the caster lacks the weapon, shield or off-hand weapon a spell requires |
| 44 | 2026-11-25 | Glider equipment: player fields `GliderSlot` (item guid) and `VisibleGlider_CREATOR`/`_0`/`_PROPERTIES` (one visible item block) appended after `MaxVigor`, for the new glider slot (bag 255 subslot 86, after buyback) and `inventory_type::Glider` |
| 43 | 2026-11-22 | Traversal: movement flag `Gliding` (bit 22, added to `PositionChanging`; only valid together with `Falling`), client `MoveStartGlide`/`MoveStopGlide` (movement info, proxied to the world node) and their server observer broadcasts, server `ForceStopGlide` (uint64 guid), and player float fields `Vigor` and `MaxVigor` appended after `BankBagSlotCount`. The glide opcodes follow the cutscene opcodes of version 42 |
| 42 | 2026-11-21 | Cutscenes: server `CutsceneStart` (uint32 cutscene id) and `CutsceneEnd` (uint32 cutscene id, uint8 cutscene_end_reason); client `CutsceneBegin` (uint32 cutscene id), `CutsceneEnd` (uint32 cutscene id, uint8 skipped) and GM `CheatPlayCutscene` (uint32 cutscene id), all proxied to the world node. New `unit_flags::InCutscene` (0x40) in the replicated unit `Flags` field. See [cutscenes.md](cutscenes.md). |
| 41 | 2026-11-18 | Quest objective areas: `QuestQueryResult`'s `QuestInfo` payload gains a uint8 flag after the quest flags and, when set, the objective area (uint32 map id, float X, float Z, float radius in metres) from the quest's pointmapid/pointx/pointy/pointopt. Clients draw it on the minimap and the world map |
| 40 | 2026-11-13 | Quest objective text: every objective in `QuestQueryResult`'s `QuestInfo` payload gains a uint8-length string after its entry id and count, carrying the author's own wording for that objective (`QuestRequirement::text`, localized by the realm). Clients show it instead of the generated "<name> slain" / "<name>" wording in the quest log, the tracker and the progress message |
| 39 | 2026-11-08 | World map member positions: `group_update_flags::Zone` (bit 7) becomes `Map` and carries the member's uint32 map id instead of an always-zero uint16 zone, so `PartyMemberStats` lets clients place far-away party members on their own map. Client `GuildMemberPositions` (no payload, handled by the realm, at most one per second) is answered by server `GuildMemberPositions` (uint16 count, then per member uint64 guid, uint8-length name, float x, float z) listing the online guild mates in the sender's world instance |
| 38 | 2026-11-03 | Creation blocks gain `object_update_flags::Spawned` (0x2) for objects just added to the world (summoned, respawned, entered the instance) rather than come into sight; clients play a unit's spawn effect (`ModelDataEntry.spawn_effect`) only then |
| 37 | 2026-11-03 | `DestroyObjects` gains a uint8 `despawn_reason` right after the object count: 0 `OutOfSight` (the objects left the client's view and still exist), 1 `Destroyed` (removed from the world instance). Clients play a unit's despawn effect (`ModelDataEntry.despawn_effect`) only for `Destroyed` |
| 36 | 2026-11-02 | Pet damage numbers: `damage_flags` gains `Pet` (0x10). A unit without its own connection (a pet) forwards its `SpellDamageLog` to its owner with that bit set, so the owner's client shows it in the pet colour and credits it to the pet |
| 35 | 2026-11-01 | Pets: client `PetCommand` (uint8 pet_command, uint64 target, uint32 param), `PetCastSpell` (uint32 spellId + SpellTargetMap), `PetRename` (uint8-length name), `PetNameQuery` (uint64 guid), all proxied to the world node, and GM `CheatPetAdd`/`CheatPetRemove` (uint32 petEntry), `CheatPetTame`/`CheatPetMake` (no payload; selected creature), proxied with GM level 2; server `PetSpells` (uint64 petGuid, 0 = none, uint32 petEntry, uint8-length name, uint8 levelMode, uint8 strategy, uint8 canRename, uint8 count + uint32 spell ids), `PetLearnedSpell` (uint32), `PetXp` (uint32 xp, uint32 nextLevelXp), `PetNameQueryResult` (uint64 guid, uint8 found, uint8-length name) and `PetResult` (uint8 pet_result). Payloads live in `src/shared/game/pet_packets.h`, now on the fingerprint watch list. `spell_cast_result` gains `FailedTooManyPets` (23) and the pre-cast pet failures `FailedNoPet`, `FailedPetDead`, `FailedPetWrongClass`, `FailedAlreadyHavePet`, `FailedNoFreePetSlot`, `FailedNotTamable`, `FailedTargetTooHighLevel` (24-30). Subsystem id 3 `PETS` (world-owned) joins `SubsystemStatus` |
| 34 | 2026-11-01 | Guilds become a switchable subsystem: subsystem id 2 `GUILD` (realm-owned) joins `SubsystemStatus`, and `GuildCommandResult` gains result 7 `Disabled`, sent for any guild request and for guild chat while the subsystem is off |
| 33 | 2026-10-30 | Real-time regeneration: unit fields `HealthRegen` and `PowerRegen` (3 floats: mana, rage, energy; current rates per five seconds) are appended after `ManaRegenCasting`, renumbering every player field after them. The owning client extrapolates health and power with them |
| 32 | 2026-10-30 | Friends become a switchable subsystem: subsystem id 1 `FRIENDS` (realm-owned) joins `SubsystemStatus`, and `FriendCommandResult` gains result 8 `Disabled`, sent for any friend request while the subsystem is off |
| 31 | 2026-10-29 | Data-driven attributes: the unit fields `Stat`, `PosStat` and `NegStat` hold `MaxAttributes` (10) values each instead of five named ones, and the player field `AttributePointCost` spans `AttributePointCostFieldCount` (3) uint32 fields instead of a uint64, renumbering every field after them. `LevelUp` carries health, mana, talent and attribute points, then a uint8 count of (uint8 attribute id, int32 gain) pairs instead of five fixed attribute gains |
| 30 | 2026-10-23 | Vendor buyback: client `BuyBackItem` (vendor guid + buyback slot index, proxied to the world node) and server `BuyBackList` (vendor guid, then per entry the buyback slot index, item, display, stack count, price and durability), sent with `ListInventory` and whenever the buyback list changes |
| 29 | 2026-10-20 | Second action bar: `MaxActionButtons` grows from 12 to 24, so the server `ActionButtons` payload carries 24 button records instead of 12 and the client `SetActionBarButton` slot range widens to 0..23 |
| 28 | 2026-10-21 | Character order: `SetCharacterOrder` client opcode, `CharEnum` gains trailing uint64 realm time of day |
| 27 | 2026-10-19 | GM observation: client `CheatInvisible` (uint8 enable), handled by the realm (persisted) and forwarded to the world node; client `CheatGhost` (uint8-length target name, empty = stop), handled by the realm |
| 26 | 2026-10-19 | Casting mana regeneration: unit field `ManaRegenCasting` (mana per five seconds within five seconds after spending mana) is appended to `object_fields::UnitFields` after `ManaRegen`, renumbering every player field after it |
| 25 | 2026-10-17 | Master loot hand-out: client `MasterLootItem` (loot slot + target guid, proxied to the world node) and server `MasterLootResult` (`loot_error` byte). Master loot items are now sent with slot type `Master` to the loot master too, and `LootMoneyNotify` goes to every party member sharing a corpse's gold, looter included |
| 24 | 2026-10-16 | `ClassXpUpdate` gains a trailing uint32 `talentPointsGained`, so the talent point notice is printed on the class rank up that grants the points instead of on the character level up that does not |
| 23 | 2026-10-13 | Instance reset: client `ResetInstances`, server `InstanceResetResult` (result byte + map name) and the realm->world `ResetInstance` request (auth 9) |
| 22 | 2026-10-13 | Character sheet caster stats: unit fields `SpellDamage`, `SpellHealing`, `SpellCritChance`, `MeleeCritChance` and `ManaRegen` are appended to `object_fields::UnitFields`, renumbering every player field after them |
| 21 | 2026-10-12 | Professions: `TradeSkills`/`TradeSkillUpdate` server packets, spell cast results `FailedSkillTooLow`/`FailedInventoryFull`, trainer result `FailedSkillTooLow`, `CharacterData`/`GamePlayerS` trade skill list |
| 20 | 2026-10-11 | `PlaySoundById`'s position flag becomes a source byte: 0 = 2D, 1 = position, 2 = unit (packed guid + fallback position), so trigger Say/Yell voice lines play as 3D sound that follows the speaking creature |
| 19 | 2026-10-08 | Spell zones on the ground (`PersistentAreaAura`): server `SpellZoneStart` (zone id, caster, spell, position, radius, remaining ms) and `SpellZoneEnd` (zone id, expired flag) |
| 18 | 2026-10-04 | Scheduled realm shutdown: operator `GmShutdown` (start/cancel + delay, handled by the realm in all builds) and server `ShutdownCountdown` (remaining seconds, 0xFFFFFFFF = cancelled) |
| 17 | 2026-10-03 | In-game bug reports: client `BugReport` (subject + comment + zlib compressed client JSON) and GM `CheatSetSubsystem`; server `BugReportResult` and `SubsystemStatus` (generic subsystem availability, full list on world enter, deltas afterwards) |
| 16 | 2026-10-03 | GM `CheatResetCooldowns`, `CheatHeal` and `CheatRestorePower` opcodes (target, or self); `SpellCooldown` entries with 0 ms remaining now clear that cooldown on the client, and an entry for spell 0 with 0 ms clears every cooldown including the global cooldown |
| 14 | 2026-09-21 | Realm-wide time of day: `CheatSetTimeOfDay` GM opcode (handled by the realm), `GameTimeInfo` gains a trailing uint32 `transitionMs` so clients blend smoothly to a changed time |
| 13 | 2026-09-09 | `AttackSwingError` now also carries `attack_swing_event::Success`, telling the client a swing landed again so it stops repeating the previous error message and voice line |
| 12 | 2026-09-07 | `PlaySpellVisual` server opcode: plays a SpellVisualization on a unit by id for every client in sight, so non-spell events (level up) can drive spell-quality visuals |
| 11 | 2026-08-14 | GM damage cheat opcode: walks a boss across its health-gated phase thresholds without depending on the test character's damage output |
| 10 | 2026-08-14 | Widen the set-instance-variable cheat's value to int64, matching `WorldInstance`'s storage |
| 9 | 2026-08-14 | GM set-instance-variable cheat opcode for the E2E harness |
| 8 | 2026-08-12 | GM godmode cheat opcode for the E2E harness |
| 7 | 2026-08-11 | Duplicate login prevention (`1c87e67d`) |
| 6 | 2026-07-13 | Emote support (`e2b85c29`) |
| 5 | 2026-05-28 | Disabled races and classes (`b797e170`) |
| 4 | 2026-01-19 | Client-side spell cooldowns (`b2cbe1c5`) |
| 3 | 2025-11-04 | Item function cleanup, gold overflow check (`6a1f4f7e`) |
| 2 | 2025-03-14 | Linux clock fixes and overflow handling (`c885abc7`) |
| 1 | — | Initial |

Entries before version 5 (auth) and 7 (game) were reconstructed from `git log -S` on the
constant, so they name the commit that introduced each value rather than a hand-written
account of what changed. Add a row here as part of any future bump.

### Game protocol 15

Guild roster rank records now include the server-defined rank name after permissions.
Clients use these names for member ranks and retain the actual rank count. Rebuild
and restart the client and all three server tiers together.
