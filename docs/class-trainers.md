# Class trainers in the camps

The five class trainers of the Briarwatch camp (units 70–74) are the pattern for a trainer who is more
than a training window. The trainers of the Barrowfront camp (75–79) and of Haven (111–115) follow it, only
the greeting is missing there. Data only; `tools/tests/test_briarwatch_trainers_data.py` checks it.

## What a trainer has

| Part | Where | Briarwatch | Barrowfront | Haven |
|---|---|---|---|---|
| Look | `model_data` with `item_displays` | 140–144 | 148–152 | 62–66 |
| Belts and habits | `item_displays` | 443–446 | 447, 451, 452, 455 | 454, 456–458 |
| Class menu: train, reset talents (level 3), advice, a word on the place | `gossip_menus`, condition = own class | 60, 64, 68, 72, 76 | 80, 84, 88, 92, 96 | 100, 104, 108, 112, 116 |
| Menu for every other class | next id, no condition, listed second on the unit | 61, 65, 69, 73, 77 | 81, 85, 89, 93, 97 | 101, 105, 109, 113, 117 |
| Sub pages with a way back | the two ids after that | | | |
| Talent reset | trigger 21, one `OnGossipAction` event `[menu id, option id]` per class menu | | | |
| Greeting | one trigger `OnPlayerApproach` and one per line | 300–314 | – | – |
| Voice | `sounds` 600–609, one file per client language | `Voice/Npc/<Trainer>/` | – | – |

The belts of the armour sets stand 5 to 7 cm off the body so that they fit over any jerkin. The trainers
wear `Slim_Belt` instead, a hidden part of both human bodies that lies close on the clothes; its materials
are in `Models/Character/Items/Trainer/`. Use it for other people who wear fitted clothes.

The habits (446, 448–454, 458) share the cut of the abbey tunics, with cloth, trim and hems of their own,
and hide the bare body, legs and feet. 448, 449, 450 and 453 dress the quartermaster (53) and the
hearthkeeper (68) of Briarwatch and the chaplain (64) and the lanternkeeper (69) of the Barrowfront;
their looks are `model_data` 145–147 and 153–155.

The same clothes dress people who do not teach (`model_data` 156–187 except 160–168, displays 459 and 469–473): the clothier (9),
Clarissa Whiteshield (12), Magister Calloran (25) and Elira Hawke (38), the
Mirewater expedition (63 and 80, violet mantles), the gravespeakers (60 and 121), the poachers (57, 210 and 215)
and the Thorn's people along the river (129, 130, 140, 141, 144–146). The rough leather jerkin (display 80)
has the colour of skin from behind: put a cloak over it.

`customizationProperties` name the options of `HumanFemale.char` and `HumanMale.char`, and the numbers
differ between the two:

| | Hair style | Facial hair | Eyes | Hair colour | Skin |
|---|---|---|---|---|---|
| Woman | 1: 1 long, 2 bald, 6, 8, 11, 12, 13 | – | 2 | 3 | 8 |
| Man | 1: 1 short, 2 bald, 5, 6, 7 | 2 | 3 | 4 | 5 |

A hair style that does not exist leaves the head bald. Skin 5 ("Fair") looks grey in daylight. Hair is
hidden under a hood by the tag `hair_style` (`hidden_by_tag`), not by a name.

The acolyte trainers teach the shadow in the open, so each has a pretext for other classes: Veslin Marr
talks about old land registers, Nerith Vael is the camp's mourner, Edwin Sorrel teaches astronomy.

## Learning a spell

Every spell or rank bought from a trainer, the tailoring trainer (unit 96) included, plays the spell
visualization 198 "Trainer - Spell Learned" for everyone in sight. `BuyTrainerSpell`
(`src/shared/game_server/trainer_purchase.h`) sends `PlaySpellVisual` twice:

| Event | On | Kits |
|---|---|---|
| `CAST_SUCCEEDED` | the trainer | `CastRelease`, a warm light at the right hand |
| `IMPACT`, all kits 0.4 s later | the student | the salute, particles and sound of a learned recipe, a golden light and tint |

The salute is two kits, `EmoteSalute` (male skeleton) and `EmoteSalute01` (female); the client skips the
clip a skeleton lacks. A refused purchase plays nothing, and neither does a spell learned any other way
(quest, talent, recipe, GM command).

## The greeting

`OnPlayerApproach [radius]` fires when a player comes within the radius (default 10, at most 40) of an
idle creature that can see them. It fires once per approach: a player has to go 3 units beyond the
radius before the next one counts, and players who already stand there when a creature calms down after
a fight do not count. A fighting or dead creature never raises it.

The trigger asks `PlayerMeetsCondition [condition id]` for the class, has a chance of 35 % and the flag
*only one instance*. Its actions:

1. `Turn [0]` towards the player, a short `Delay`
2. `PlayEmote [1]` (wave)
3. `RandomTrigger` with the lines; each line trigger is one `Say` with its sound
4. `Delay` longer than the longest voice file in any language, then `Turn [1]` back to the spawn facing
5. `Delay` as a pause until the next greeting, then `Turn [1]` once more. A delay at the very end of a
   trigger has no effect, so the pause needs an action behind it.

`Turn` does nothing while the creature is dead, fighting or moving. If a trainer is attacked in the
middle of a greeting, the way home after the fight restores the facing.

## New lines

Text and voice are the same sentence: `tools/sfx_gen/recipes/briarwatch_trainers.py` holds the lines,
the voices and the direction tags. Change a line there and in the `Say` action, generate the new take
in all four languages and download it to `target_path(...)`; the data test compares text, files and
lengths.
