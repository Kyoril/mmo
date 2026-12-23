# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Author the Hollow Choir encounter triggers (ids 53-76, 228-257) and link them to their creatures,
objects and to the map.

    py -3 tools/hollow_choir/author_triggers.py            # validate only
    py -3 tools/hollow_choir/author_triggers.py --apply    # write triggers, units, objects, maps

Run after author_bosses.py and author_spells.py. Idempotent: triggers are
written by id, and the trigger list of each creature and object is replaced by the one defined here.

What the triggers do and what the creature AI does on its own:

* The AI casts a creature spell at its victim whenever it is off cooldown: Oswin's Grave Strike
  (every ~10 s, at the tank), Mereth's Lament (18 s), Veyr's Dirge of the Grave (25 s). Those
  need no trigger.
* Abilities aimed at someone other than the victim are timers here: Guttering Candle and
  Dissonance under a random player, Silent Place under a random player who is not tanking. They go
  out through ApplyAura, which casts as a proc from the boss: a normal cast is refused while the
  boss is still casting or channeling (Grave Strike, Lament, Dirge), and the timer would be lost.
* Phase changes cancel whatever the boss is casting first, for the same reason. Found by the
  E2E scenario: Veyr's 60 % choir never rose because he was channeling the Dirge.
* Health thresholds raise the adds; the bosses' deaths open the seals (G1, G2).
* Summoned adds despawn when their boss resets or dies. The cleanup flag is an instance
  variable that is 1 outside a fight and 0 during it, so adds summoned by a GM testing the
  spells by hand (variable never written, so 0) are left alone.
* The adds look at the flag every three seconds. A new fight therefore clears it only after a longer
  wait: a group that pulls again at once would otherwise keep the adds of the attempt before.

The scriptorium (lock, book, Prior Wystan and his scribes) follows the same rules, plus these:

* A condition is checked again after every Delay. A trigger that writes a variable its own condition
  reads must therefore not wait: the page triggers hand over to "Wystan - Appears".
* Lock and book are objects that vanish for a moment when used. What they start runs on without them,
  because a trigger remembers its world instance.
* Scribes are held at their desks by the stun in Copying (279). Nothing resets a stunned creature, so
  the cleanup trigger is their only way to leave.
* Wystan is held at the lectern by the root in Last Stroke (280) until the door is shut. A rooted creature
  does not count its victim as out of reach, so he does not give up while he waits.
* The triggers of an object run in the order of its list, each checked right before it runs. The answers of
  the open lock come first: after the opening one they would answer the same use a second time.
"""

import argparse
import importlib
import shutil
import sys
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-npc-designer/scripts"))
from google.protobuf.json_format import ParseDict  # noqa: E402
from proto_runtime import load_modules  # noqa: E402

EDITOR = ROOT / "data/editor/data"

# trigger_event
ON_SPAWN, ON_AGGRO, ON_KILLED, ON_KILL, ON_RESET, ON_INTERACTION = 0, 2, 3, 4, 8, 10
ON_HEALTH_BELOW, ON_TIMER, ON_SUMMONED_DIED, ON_INSTANCE_CREATED = 11, 22, 23, 29
# trigger_actions
TRIGGER, YELL, SAY, SET_OBJECT_STATE, SET_SPAWN_STATE, CAST_SPELL, DELAY, CANCEL_CAST = 0, 2, 1, 3, 4, 6, 7, 11
DESPAWN, EMOTE, SET_ENCOUNTER, SUMMON, APPLY_AURA, REMOVE_AURA = 21, 23, 24, 25, 29, 30
SET_INSTANCE_VAR, BROADCAST, RANDOM_TRIGGER = 31, 32, 39
# trigger_action_target
OWNER, NAMED_OBJECT, NAMED_CREATURE, TRIGGERING_UNIT, RANDOM_PLAYER, RANDOM_PLAYER_NOT_VICTIM = 1, 4, 5, 6, 7, 11
# trigger_spell_cast_target
AT_CASTER = 0
# trigger_flags
ABORT_ON_DEATH, ONLY_IN_COMBAT = 0x1, 0x2
# encounter_state
NOT_STARTED, IN_PROGRESS, DONE = 0, 1, 2

OSWIN, MERETH, VEYR, WYSTAN = 86, 87, 88, 225
RISEN_NOVICE, MOURNING_CHORISTER, HOLLOW_CHORISTER, CANDLEBEARER, SCRIBE = 89, 90, 91, 94, 226
MIDDLE_STONE, LOCK, BOOK = 56, 58, 59
KEY_ON_STONE = 489
HOLLOW_CHOIR_MAP = 1
ENCOUNTER = {OSWIN: 1, MERETH: 2, VEYR: 3, WYSTAN: 4}

# Instance variables. Cleanup flags: 1 = the boss is out of combat, its adds should leave.
CLEANUP = {OSWIN: 2001, MERETH: 2002, VEYR: 2003, WYSTAN: 2004}
CLEANUP_INTERVAL = 3000  # ms
VEYR_FINALE = 2013
# The page of this instance (1 Oswin, 2 Mereth, 3 Veyr), rolled when it is created; the lock is open; the page is turned.
PAGE, LOCK_OPEN, PAGE_TURNED = 2014, 2015, 2016
WYSTAN_WAITS = 2  # value of PAGE_TURNED once a group has failed: he stands at the lectern
# The quest that hands out the key (The Right Note), and its status once it is turned in.
KEY_QUEST, REWARDED = 130, 0

SEAL_G1 = "HollowChoir_G1"
SEALS_G2 = ["HollowChoir_G2_North", "HollowChoir_G2_South", "HollowChoir_G2_NorthArch",
            "HollowChoir_G2_SouthArch", "HollowChoir_G2_Corridor"]
SCRIPTORIUM_DOOR = "HollowChoir_Scriptorium_Door"
WYSTAN_SPAWN = "HollowChoir_Wystan"

# (locale index, language) of a line: English, German, French, Russian
LOCALES = (2, 1, 3, 4)

# The lines of the scriptorium: (English, German, French, Russian).
LINES = {
    "stone_answers": (
        "strikes the key against the stone. The iron takes up the note and holds it.",
        "schlägt den Schlüssel am Stein an. Das Eisen nimmt den Ton auf und hält ihn.",
        "frappe la clé contre la pierre. Le fer prend la note et la garde.",
        "ударяет ключом о камень. Железо подхватывает ноту и держит её.",
    ),
    "lock_opens": (
        "The key sings. The lock answers, and the door swings open.",
        "Der Schlüssel singt. Das Schloss antwortet, und die Tür geht auf.",
        "La clé chante. La serrure répond, et la porte s’ouvre.",
        "Ключ поёт. Замок отвечает, и дверь открывается.",
    ),
    "lock_mute": (
        "The lock is out of tune.",
        "Das Schloss ist verstimmt.",
        "La serrure est désaccordée.",
        "Замок расстроен.",
    ),
    "lock_veyr": (
        "Someone is still singing below. The lock will not give.",
        "Unten singt noch jemand. Das Schloss gibt nicht nach.",
        "Quelqu’un chante encore en bas. La serrure ne cède pas.",
        "Внизу ещё кто-то поёт. Замок не поддаётся.",
    ),
    "lock_inside": (
        "Inside, someone is still writing. The lock stays silent.",
        "Drinnen schreibt noch jemand. Das Schloss schweigt.",
        "À l’intérieur, quelqu’un écrit encore. La serrure se tait.",
        "Внутри ещё кто-то пишет. Замок молчит.",
    ),
    "lock_open": (
        "The lock has already given way. The door stands open.",
        "Das Schloss hat schon nachgegeben. Die Tür steht offen.",
        "La serrure a déjà cédé. La porte est ouverte.",
        "Замок уже поддался. Дверь открыта.",
    ),
    "page_1": (
        "The open page is in Oswin's hand. The wax on it is still soft.",
        "Die aufgeschlagene Seite trägt Oswins Handschrift. Das Wachs darauf ist noch weich.",
        "La page ouverte est de la main d’Oswin. La cire y est encore molle.",
        "Раскрытая страница написана рукой Освина. Воск на ней ещё мягкий.",
    ),
    "page_2": (
        "The ink on this page has run, as if from tears. Around it, everything goes quiet.",
        "Auf dieser Seite ist die Tinte verlaufen, wie von Tränen. Ringsum wird es still.",
        "Sur cette page, l’encre a coulé, comme sous des larmes. Tout autour, le silence se fait.",
        "Чернила на этой странице расплылись, словно от слёз. Вокруг всё стихает.",
    ),
    "page_3": (
        "Between the names on this page stand notes, and no two of them agree.",
        "Zwischen den Namen auf dieser Seite stehen Noten, und keine passt zur anderen.",
        "Entre les noms de cette page, il y a des notes, et aucune ne s’accorde avec une autre.",
        "Между именами на этой странице стоят ноты, и ни одна не ладит с другой.",
    ),
    "appears": (
        "You turned the page. Then let us see who is on it.",
        "Ihr habt umgeblättert. Dann wollen wir sehen, wer darauf steht.",
        "Vous avez tourné la page. Voyons donc qui y figure.",
        "Вы перевернули страницу. Что ж, посмотрим, кто на ней.",
    ),
    "aggro": (
        "You are already in here. You are merely early.",
        "Ihr steht hier schon. Ihr seid nur früh dran.",
        "Vous y êtes déjà inscrits. Vous êtes seulement en avance.",
        "Вы здесь уже записаны. Просто пришли рановато.",
    ),
    "door_shuts": (
        "Behind you, the door falls shut.",
        "Hinter Euch fällt die Tür ins Schloss.",
        "Derrière vous, la porte claque.",
        "Дверь за вами захлопывается.",
    ),
    "copyists": (
        "Copy it out! Word for word!",
        "Schreibt es ab! Wort für Wort!",
        "Recopiez ! Mot pour mot !",
        "Переписывайте! Слово в слово!",
    ),
    "copyists_hint": (
        "Scribes bend over the desks. The quill moves faster.",
        "Schreiber beugen sich über die Pulte. Die Feder wird schneller.",
        "Des scribes se penchent sur les pupitres. La plume s’accélère.",
        "Писцы склоняются над столами. Перо бежит быстрее.",
    ),
    "slain": (
        "Exactly as it is written.",
        "Genau wie es dasteht.",
        "Exactement comme c’est écrit.",
        "В точности как написано.",
    ),
    "dies": (
        "The last page... that is not my hand...",
        "Die letzte Seite ... das ist nicht meine Handschrift ...",
        "La dernière page... ce n’est pas mon écriture...",
        "Последняя страница... это не мой почерк...",
    ),
    "dies_hint": (
        "Prior Wystan lays down his quill. The scriptorium door swings open.",
        "Prior Wystan legt die Feder nieder. Die Tür zum Skriptorium geht auf.",
        "Le prieur Wystan pose sa plume. La porte du scriptorium s’ouvre.",
        "Приор Уистан откладывает перо. Дверь скриптория открывается.",
    ),
}


def act(action, target=None, data=None, texts=None, name=None):
    entry = {"action": action}
    if target is not None:
        entry["target"] = target
    if name:
        entry["targetname"] = name
    if data:
        entry["data"] = data
    if isinstance(texts, tuple):
        entry["texts"] = [texts[0]]
        entry["texts_loc"] = [{"locale": locale, "value": value} for locale, value in zip(LOCALES, texts)]
    elif texts:
        entry["texts"] = [texts]
    return entry


# Voice lines for the yells (SoundEntry ids, category Voice, 3D). The audio lives in the enUS locale
# folder under Voice/Npc/<Boss>/; the cast and the prompts are in tools/sfx_gen/recipes/hollow_choir.py.
VOICE = {
    "Oswin_Aggro": 157, "Oswin_LastVigil": 158, "Oswin_Death": 159,
    "Mereth_Aggro": 160, "Mereth_Voices1": 161, "Mereth_Voices2": 162, "Mereth_Death": 163,
    "Veyr_MerethFalls": 164, "Veyr_Aggro": 165, "Veyr_ChoirRises": 166, "Veyr_Finale": 167,
    "Veyr_Death": 168,
}


def yell(text, voice=None, target=OWNER, name=None):
    """A yell; data[0] of a Yell action is the SoundEntry the clients play from the speaker."""
    return act(YELL, target, data=[VOICE[voice]] if voice else None, texts=text, name=name)


def broadcast(text):
    return act(BROADCAST, texts=text)


def var_equals(key, value):
    return {"operator": "Equal", "leftfunction": "InstanceVariable", "leftfunctiondata": [str(key)],
            "rightlong": str(value)}


def living(entry, operator, value):
    return {"operator": operator, "leftfunction": "LivingCreatureCount", "leftfunctiondata": [str(entry)],
            "rightlong": str(value)}


def key_quest(operator):
    """Compares the status of the key quest of whoever used the lock with "turned in"."""
    return {"operator": operator, "leftfunction": "QuestStatus", "leftfunctiondata": [str(KEY_QUEST)], "rightlong": str(REWARDED)}


def encounter(boss, operator, state):
    return {"operator": operator, "leftfunction": "EncounterState", "leftfunctiondata": [str(ENCOUNTER[boss])],
            "rightlong": str(state)}


def both(first, *others):
    """All of the given conditions."""
    for other in others:
        first = {"type": "AndCondition", "operator": "Equal", "leftcondition": first, "rightcondition": other}
    return first


def scriptorium_door(state):
    return act(SET_OBJECT_STATE, NAMED_OBJECT, data=[state], name=SCRIPTORIUM_DOOR)


def page_turned(id_, page):
    return trigger(id_, f"Hollow Choir - Page {page} Turned", [ev(ON_INTERACTION)],
                   [broadcast(LINES[f"page_{page}"]), act(SET_INSTANCE_VAR, data=[PAGE_TURNED, 1]), act(TRIGGER, data=[238])],
                   condition=both(var_equals(PAGE_TURNED, 0), var_equals(PAGE, page)))


def copyists(id_, health, *desks):
    """Two scribes at two desks. The benches stand west of the desks and a summoned creature looks east, at its desk."""
    return trigger(id_, f"Wystan - Copyists ({health}%)", [ev(ON_HEALTH_BELOW, health)],
                   [broadcast(LINES["copyists_hint"]), yell(LINES["copyists"]),
                    *[act(SUMMON, data=[SCRIBE, *desk, 0, 0]) for desk in desks]], flags=ABORT_ON_DEATH)


def trigger(id_, name, events, actions, flags=0, condition=None):
    entry = {"id": id_, "name": name, "actions": actions, "newevents": events}
    if flags:
        entry["flags"] = flags
    if condition:
        entry["condition"] = condition
    return entry


def ev(type_, *data):
    entry = {"type": type_}
    if data:
        entry["data"] = list(data)
    return entry


def fight_start(id_, name, boss, *actions):
    """The trigger's flags drop its last step if the fight ends first, so the adds still see that it is over."""
    return trigger(id_, name, [ev(ON_AGGRO)],
                   [*actions, act(SET_ENCOUNTER, data=[ENCOUNTER[boss], IN_PROGRESS]),
                    act(DELAY, data=[CLEANUP_INTERVAL + 500]), act(SET_INSTANCE_VAR, data=[CLEANUP[boss], 0])],
                   flags=ABORT_ON_DEATH | ONLY_IN_COMBAT)


def cleanup(id_, name, boss):
    return trigger(id_, name, [ev(ON_TIMER, CLEANUP_INTERVAL)], [act(DESPAWN, OWNER)], condition=var_equals(CLEANUP[boss], 1))


def fight_end(boss, state):
    return [act(SET_ENCOUNTER, data=[ENCOUNTER[boss], state]),
            act(SET_INSTANCE_VAR, data=[CLEANUP[boss], 1])]


TRIGGERS = {
    # --- Brother Oswin -------------------------------------------------------------------------
    OSWIN: [
        fight_start(53, "Oswin - On Aggro", OSWIN,
                    yell("Who disturbs the vigil? The dead are resting. You will rest with them.", "Oswin_Aggro")),
        trigger(54, "Oswin - Guttering Candle", [ev(ON_TIMER, 14000, 16000)],
                [act(APPLY_AURA, RANDOM_PLAYER, data=[253])],
                flags=ABORT_ON_DEATH | ONLY_IN_COMBAT),
        trigger(55, "Oswin - Last Vigil (50%)", [ev(ON_HEALTH_BELOW, 50)],
                [broadcast("Brother Oswin calls the dead from their biers!"),
                 yell("Rise, brothers. Keep the vigil with me.", "Oswin_LastVigil"),
                 act(CANCEL_CAST, OWNER),
                 act(CAST_SPELL, OWNER, data=[252, AT_CASTER])],
                flags=ABORT_ON_DEATH),
        trigger(56, "Oswin - On Killed", [ev(ON_KILLED)],
                [yell("The candles... are going out...", "Oswin_Death"),
                 act(SET_OBJECT_STATE, NAMED_OBJECT, data=[1], name=SEAL_G1),
                 broadcast("The seal to the nave breaks.")]
                + fight_end(OSWIN, DONE)),
        trigger(57, "Oswin - On Reset", [ev(ON_RESET)], fight_end(OSWIN, NOT_STARTED)),
    ],

    # --- Sister Mereth -------------------------------------------------------------------------
    MERETH: [
        fight_start(61, "Mereth - On Aggro", MERETH, yell("Hush. Can you not hear them weeping?", "Mereth_Aggro")),
        trigger(62, "Mereth - Silent Place", [ev(ON_TIMER, 15000, 19000)],
                [act(APPLY_AURA, RANDOM_PLAYER_NOT_VICTIM, data=[258])],
                flags=ABORT_ON_DEATH | ONLY_IN_COMBAT),
        trigger(63, "Mereth - Mourning Voices (65%)", [ev(ON_HEALTH_BELOW, 65)],
                [broadcast("Sister Mereth calls the mourning voices!"),
                 yell("Sing with me, sisters. Sing them down.", "Mereth_Voices1"),
                 act(CANCEL_CAST, OWNER),
                 act(CAST_SPELL, OWNER, data=[256, AT_CASTER]),
                 act(DELAY, data=[2000]),
                 act(APPLY_AURA, OWNER, data=[257])],
                flags=ABORT_ON_DEATH),
        trigger(64, "Mereth - Mourning Voices (30%)", [ev(ON_HEALTH_BELOW, 30)],
                [broadcast("Sister Mereth calls the mourning voices!"),
                 yell("Louder! Let the whole abbey grieve!", "Mereth_Voices2"),
                 act(CANCEL_CAST, OWNER),
                 act(CAST_SPELL, OWNER, data=[256, AT_CASTER]),
                 act(DELAY, data=[2000]),
                 act(APPLY_AURA, OWNER, data=[257])],
                flags=ABORT_ON_DEATH),
        # The chorus protects her only while a chorister lives.
        trigger(65, "Mereth - Chorus Broken", [ev(ON_SUMMONED_DIED)],
                [act(REMOVE_AURA, OWNER, data=[257]),
                 act(EMOTE, OWNER, texts="falters as the last voice beside her breaks.")],
                condition=living(MOURNING_CHORISTER, "Equal", 0)),
        trigger(66, "Mereth - On Killed", [ev(ON_KILLED)],
                [yell("Silence... at last...", "Mereth_Death"),
                 *[act(SET_OBJECT_STATE, NAMED_OBJECT, data=[1], name=seal) for seal in SEALS_G2],
                 broadcast("The Mourning Voice falls silent. The way to the apse lies open."),
                 yell("A voice is missing from my choir. Come, then. Take her place.", "Veyr_MerethFalls",
                      target=NAMED_CREATURE, name="HollowChoir_Veyr")]
                + fight_end(MERETH, DONE)),
        trigger(67, "Mereth - On Reset", [ev(ON_RESET)],
                [act(REMOVE_AURA, OWNER, data=[257])] + fight_end(MERETH, NOT_STARTED)),
    ],

    # --- Cantor Veyr ---------------------------------------------------------------------------
    VEYR: [
        fight_start(68, "Veyr - On Aggro", VEYR,
                    yell("You are late for the service. The hymn has already begun.", "Veyr_Aggro"),
                    act(SET_INSTANCE_VAR, data=[VEYR_FINALE, 0])),
        trigger(69, "Veyr - Dissonance", [ev(ON_TIMER, 12000)],
                [act(APPLY_AURA, RANDOM_PLAYER, data=[260])],
                flags=ABORT_ON_DEATH | ONLY_IN_COMBAT, condition=var_equals(VEYR_FINALE, 0)),
        # Below 30 % Dissonance comes faster: no new mechanic, the old ones at once.
        trigger(70, "Veyr - Dissonance (Finale)", [ev(ON_TIMER, 8000)],
                [act(APPLY_AURA, RANDOM_PLAYER, data=[260])],
                flags=ABORT_ON_DEATH | ONLY_IN_COMBAT, condition=var_equals(VEYR_FINALE, 1)),
        trigger(71, "Veyr - The Choir Rises (60%)", [ev(ON_HEALTH_BELOW, 60)],
                [broadcast("The Hollow Choir rises!"),
                 yell("Voices! Lift me up!", "Veyr_ChoirRises"),
                 act(CANCEL_CAST, OWNER),
                 act(CAST_SPELL, OWNER, data=[264, AT_CASTER])],
                flags=ABORT_ON_DEATH),
        trigger(72, "Veyr - Finale (30%)", [ev(ON_HEALTH_BELOW, 30)],
                [broadcast("Cantor Veyr begins the final verse!"),
                 yell("The final verse! All of you, SING!", "Veyr_Finale"),
                 act(SET_INSTANCE_VAR, data=[VEYR_FINALE, 1]),
                 act(CANCEL_CAST, OWNER),
                 act(CAST_SPELL, OWNER, data=[264, AT_CASTER])],
                flags=ABORT_ON_DEATH),
        trigger(73, "Veyr - On Killed", [ev(ON_KILLED)],
                [yell("The choir... is... hollow...", "Veyr_Death"),
                 broadcast("Cantor Veyr is silenced. The Hollow Choir falls quiet.")]
                + fight_end(VEYR, DONE)),
        trigger(74, "Veyr - On Reset", [ev(ON_RESET)],
                [act(SET_INSTANCE_VAR, data=[VEYR_FINALE, 0])] + fight_end(VEYR, NOT_STARTED)),
    ],

    # --- Prior Wystan --------------------------------------------------------------------------
    WYSTAN: [
        fight_start(239, "Wystan - On Aggro", WYSTAN, act(APPLY_AURA, OWNER, data=[280])),
        # The first fight follows a few seconds after he appears, so it opens with the line about the page,
        # and only a group that failed and comes back hears the other one.
        trigger(253, "Wystan - First Line", [ev(ON_SPAWN)], [act(DELAY, data=[500]), yell(LINES["appears"])], flags=ABORT_ON_DEATH),
        trigger(254, "Wystan - Greets a Returning Group", [ev(ON_AGGRO)], [yell(LINES["aggro"])],
                condition=var_equals(PAGE_TURNED, WYSTAN_WAITS)),
        # On its own: the wait must not hold up the fight's start, and the flags drop it when the fight ends first.
        trigger(240, "Wystan - Door Shuts", [ev(ON_AGGRO)],
                [act(DELAY, data=[5000]), scriptorium_door(0), broadcast(LINES["door_shuts"])],
                flags=ABORT_ON_DEATH | ONLY_IN_COMBAT),
        trigger(241, "Wystan - Written Name", [ev(ON_TIMER, 13000, 15000)],
                [act(APPLY_AURA, RANDOM_PLAYER, data=[276])],
                flags=ABORT_ON_DEATH | ONLY_IN_COMBAT, condition=living(SCRIBE, "Equal", 0)),
        trigger(242, "Wystan - Written Name (Copyists)", [ev(ON_TIMER, 6500, 7500)],
                [act(APPLY_AURA, RANDOM_PLAYER, data=[276])],
                flags=ABORT_ON_DEATH | ONLY_IN_COMBAT, condition=living(SCRIBE, "Greater", 0)),
        copyists(243, 65, (-20, 1, 12), (4, 1, 24)),
        copyists(244, 30, (4, 1, 12), (-20, 1, 24)),
        # The page of the day adds one ability of the boss who wrote it.
        *[trigger(244 + page, f"Wystan - Page {page} ({name})", [ev(ON_TIMER, 18000, 22000)],
                  [act(APPLY_AURA, target, data=[spell])],
                  flags=ABORT_ON_DEATH | ONLY_IN_COMBAT, condition=var_equals(PAGE, page))
          for page, name, target, spell in ((1, "Guttering Candle", RANDOM_PLAYER, 253),
                                            (2, "Silent Place", RANDOM_PLAYER_NOT_VICTIM, 258),
                                            (3, "Dissonance", RANDOM_PLAYER, 260))],
        trigger(248, "Wystan - On Killed", [ev(ON_KILLED)],
                [yell(LINES["dies"]), scriptorium_door(1), broadcast(LINES["dies_hint"])] + fight_end(WYSTAN, DONE)),
        # The root goes first: held on his way back to the lectern, he would never arrive and never fight again.
        trigger(249, "Wystan - On Reset", [ev(ON_RESET)], [act(REMOVE_AURA, OWNER, data=[280]), scriptorium_door(1), act(SET_INSTANCE_VAR, data=[PAGE_TURNED, WYSTAN_WAITS])] + fight_end(WYSTAN, NOT_STARTED)),
        trigger(252, "Wystan - Player Slain", [ev(ON_KILL)], [yell(LINES["slain"])], flags=ABORT_ON_DEATH),
    ],
    SCRIBE: [
        # Wystan calls them into a running fight, where they are in combat before the spawn event would be raised.
        trigger(250, "Hollow Choir - Scribe Writes", [ev(ON_SPAWN), ev(ON_AGGRO)], [act(APPLY_AURA, OWNER, data=[279])]),
        cleanup(251, "Hollow Choir - Scribe Cleanup", WYSTAN),
    ],

    # --- Adds and trash ------------------------------------------------------------------------
    RISEN_NOVICE: [
        cleanup(58, "Hollow Choir - Novice Cleanup", OSWIN),
    ],
    MOURNING_CHORISTER: [
        cleanup(59, "Hollow Choir - Mourning Chorister Cleanup", MERETH),
    ],
    HOLLOW_CHORISTER: [
        cleanup(60, "Hollow Choir - Hollow Chorister Cleanup", VEYR),
        # Each chorister keeps its own 6 s copy of Choral Resonance on Veyr fresh; when it dies
        # its copy runs out.
        trigger(75, "Hollow Chorister - Resonance", [ev(ON_SPAWN), ev(ON_TIMER, 4000)],
                [act(APPLY_AURA, NAMED_CREATURE, data=[265], name="HollowChoir_Veyr")],
                flags=ABORT_ON_DEATH),
    ],
    CANDLEBEARER: [
        # Cast by the corpse: Spilled Wax is castable while dead and aimed at the caster itself.
        trigger(76, "Candlebearer - Spilled Wax", [ev(ON_KILLED)],
                [act(CAST_SPELL, OWNER, data=[268, AT_CASTER])]),
    ],
}

# --- Lock and book of the scriptorium (object id: triggers) ----------------------------------------
OBJECT_TRIGGERS = {
    MIDDLE_STONE: [
        trigger(255, "Hollow Choir - Key on the Middle Stone", [ev(ON_INTERACTION)],
                [act(EMOTE, TRIGGERING_UNIT, data=[KEY_ON_STONE], texts=LINES["stone_answers"])]),
    ],
    LOCK: [
        trigger(256, "Hollow Choir - Lock During the Fight", [ev(ON_INTERACTION)], [broadcast(LINES["lock_inside"])],
                condition=both(var_equals(LOCK_OPEN, 1), encounter(WYSTAN, "Equal", IN_PROGRESS))),
        trigger(257, "Hollow Choir - Lock Already Open", [ev(ON_INTERACTION)], [broadcast(LINES["lock_open"])],
                condition=both(var_equals(LOCK_OPEN, 1), encounter(WYSTAN, "NotEqual", IN_PROGRESS))),
        trigger(232, "Hollow Choir - Scriptorium Opens", [ev(ON_INTERACTION)],
                [broadcast(LINES["lock_opens"]), scriptorium_door(1), act(SET_INSTANCE_VAR, data=[LOCK_OPEN, 1])],
                condition=both(var_equals(LOCK_OPEN, 0), key_quest("Equal"), encounter(VEYR, "Equal", DONE))),
        trigger(233, "Hollow Choir - Lock Without Key", [ev(ON_INTERACTION)], [broadcast(LINES["lock_mute"])],
                condition=both(var_equals(LOCK_OPEN, 0), key_quest("NotEqual"))),
        trigger(234, "Hollow Choir - Lock While Veyr Sings", [ev(ON_INTERACTION)], [broadcast(LINES["lock_veyr"])],
                condition=both(var_equals(LOCK_OPEN, 0), key_quest("Equal"), encounter(VEYR, "NotEqual", DONE))),
    ],
    BOOK: [page_turned(234 + page, page) for page in (1, 2, 3)],
}

# --- Rolled once per instance ----------------------------------------------------------------------
INSTANCE_TRIGGERS = [
    trigger(228, "Hollow Choir - Page Roll", [ev(ON_INSTANCE_CREATED)], [act(RANDOM_TRIGGER, data=[229, 230, 231])]),
]

# --- Started by other triggers ---------------------------------------------------------------------
STARTED_TRIGGERS = [
    *[trigger(228 + page, f"Hollow Choir - Page {page}", [], [act(SET_INSTANCE_VAR, data=[PAGE, page])]) for page in (1, 2, 3)],
    trigger(238, "Wystan - Appears", [],
            [act(DELAY, data=[3000]), act(SET_SPAWN_STATE, NAMED_CREATURE, data=[1], name=WYSTAN_SPAWN)]),
]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--apply", action="store_true")
    args = parser.parse_args()

    mods = load_modules(ROOT)
    triggers = mods["triggers"].Triggers()
    triggers.ParseFromString((EDITOR / "triggers.data").read_bytes())
    units = mods["units"].Units()
    units.ParseFromString((EDITOR / "units.data").read_bytes())
    objects = importlib.import_module("objects_pb2").Objects()
    objects.ParseFromString((EDITOR / "objects.data").read_bytes())
    maps = importlib.import_module("maps_pb2").Maps()
    maps.ParseFromString((EDITOR / "maps.data").read_bytes())
    spells = mods["spells"].Spells()
    spells.ParseFromString((EDITOR / "spells.data").read_bytes())
    spell_ids = {s.id for s in spells.entry}
    sounds = importlib.import_module("sounds_pb2").Sounds()  # compiled by load_modules, not in its map
    sounds.ParseFromString((EDITOR / "sounds.data").read_bytes())
    sound_ids = {s.id for s in sounds.entry}
    by_id = {t.id: t for t in triggers.entry}

    ours = set()
    for group in (*TRIGGERS.values(), *OBJECT_TRIGGERS.values(), INSTANCE_TRIGGERS, STARTED_TRIGGERS):
        for data in group:
            entry = mods["triggers"].TriggerEntry()
            ParseDict(data, entry)
            for action in entry.actions:
                if action.action in (CAST_SPELL, APPLY_AURA, REMOVE_AURA) and action.data[0] not in spell_ids:
                    sys.exit(f"trigger {entry.id}: unknown spell {action.data[0]}")
                if action.action == YELL and action.data and action.data[0] not in sound_ids:
                    sys.exit(f"trigger {entry.id}: unknown sound {action.data[0]} (run the voice wiring first)")
            if entry.id in by_id:
                if not by_id[entry.id].name.startswith(("Oswin", "Mereth", "Veyr", "Wystan", "Hollow Ch", "Candlebearer")):
                    sys.exit(f"trigger id {entry.id} is taken by {by_id[entry.id].name!r}")
                by_id[entry.id].CopyFrom(entry)
            else:
                triggers.entry.append(entry)
                by_id[entry.id] = triggers.entry[-1]
            ours.add(entry.id)

    for unit in units.entry:
        if unit.id in TRIGGERS:
            del unit.triggers[:]
            unit.triggers.extend(t["id"] for t in TRIGGERS[unit.id])
            print(f"unit {unit.id} {unit.name}: triggers {list(unit.triggers)}")
    for entry in objects.entry:
        if entry.id in OBJECT_TRIGGERS:
            del entry.triggers[:]
            entry.triggers.extend(t["id"] for t in OBJECT_TRIGGERS[entry.id])
            print(f"object {entry.id} {entry.name}: triggers {list(entry.triggers)}")
    missing = (set(TRIGGERS) - {u.id for u in units.entry}) | (set(OBJECT_TRIGGERS) - {o.id for o in objects.entry})
    if missing:
        sys.exit(f"units or objects missing: {sorted(missing)}")
    choir = next(m for m in maps.entry if m.id == HOLLOW_CHOIR_MAP)
    choir.instance_triggers.extend(t["id"] for t in INSTANCE_TRIGGERS if t["id"] not in choir.instance_triggers)
    print(f"{len(ours)} triggers")

    if not args.apply:
        print("validated; pass --apply to write")
        return

    backup = ROOT / "generated/hollow_choir/backup" / datetime.now().strftime("%Y%m%d%H%M%S")
    backup.mkdir(parents=True, exist_ok=True)
    for path, message in ((EDITOR / "triggers.data", triggers), (EDITOR / "units.data", units),
                          (EDITOR / "objects.data", objects), (EDITOR / "maps.data", maps)):
        shutil.copy2(path, backup / f"{path.parent.name}_{path.name}")
        path.write_bytes(message.SerializeToString())
        print(f"wrote {path.relative_to(ROOT)}")
        client = ROOT / "data/client/ClientDB" / path.name
        if client.is_file():
            shutil.copy2(path, client)
            print(f"wrote {client.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
