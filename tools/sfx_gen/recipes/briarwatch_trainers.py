# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Greeting lines of the class trainers in Briarwatch, in every client language.

A trainer calls out to players of the own class who walk up (trigger event OnPlayerApproach). The chat
text of the Say action is exactly LINES without the direction tag, so text and voice have to be changed
together: generate the new take with the voice of CAST (model eleven_v4) and download it with

    python tools/sfx_gen/fetch.py <target_path(...)> -4.0 <signed-url>
"""

from __future__ import annotations

MODEL = "eleven_v4"

# Client locale folder -> trainer -> voice id
CAST = {
    "deDE": {"SerahWren": "dCnu06FiOZma2KVNUoPZ", "CorenAshfield": "U2swAVvmpE98PJAkPUMP",
             "AlmiraDeene": "ViKqgJNeCiWZlYgHiAOO", "VeslinMarr": "LdH3BDLqhNcq7kil2o2r",
             "JorenSlate": "AxqgXe9z4gMqt4gvyRfG"},
    "enUS": {"SerahWren": "si0svtk05vPEuvwAW93c", "CorenAshfield": "2ajXGJNYBR0iNHpS4VZb",
             "AlmiraDeene": "RU8huomG1ebFQW6nNko3", "VeslinMarr": "ktrGUw7rURIQyMrQZqCu",
             "JorenSlate": "7rQX8r6PVq3gfJ8rZzyE"},
    "frFR": {"SerahWren": "t8BrjWUT5Z23DLLBzbuY", "CorenAshfield": "4TfTGcPwoefWe878B0rm",
             "AlmiraDeene": "tKaoyJLW05zqV0tIH9FD", "VeslinMarr": "TTtB1x9U8PF0Vgf20IAP",
             "JorenSlate": "F9KUTOne5xOKqAbIU7yg"},
    "ruRU": {"SerahWren": "7G0NvIkWRnU0Dqjgz13p", "CorenAshfield": "pM78bgjPVk0JXtaEnFoj",
             "AlmiraDeene": "IO0VLmDxIb8N5msewtV4", "VeslinMarr": "1kb4Md8n0kMNktygYhDF",
             "JorenSlate": "ouyTiWqmHA5WI5bbX7zj"},
}

# (trainer, line number) -> direction tag
TAGS = {
    ("SerahWren", 1): "[calling out, confident]", ("SerahWren", 2): "[intrigued, confident]",
    ("CorenAshfield", 1): "[shouting, gruff]", ("CorenAshfield", 2): "[gruff, pleased, loud]",
    ("AlmiraDeene", 1): "[warm, welcoming]", ("AlmiraDeene", 2): "[gentle, sincere]",
    ("VeslinMarr", 1): "[hushed, secretive]", ("VeslinMarr", 2): "[quiet, mysterious]",
    ("JorenSlate", 1): "[calling out, amused]", ("JorenSlate", 2): "[friendly, dry humor]",
}

# (trainer, line number) -> client locale folder -> spoken text
LINES = {
    ("SerahWren", 1): {
        "enUS": "You there! Magic without discipline burns its bearer first. Come, let us work on yours.",
        "deDE": "Ihr da! Magie ohne Disziplin verbrennt zuerst den, der sie trägt. Kommt, arbeiten wir an Eurer.",
        "frFR": "Vous, là ! La magie sans discipline brûle d'abord celui qui la porte. Venez, travaillons la vôtre.",
        "ruRU": "Эй, вы! Магия без дисциплины первым сжигает своего носителя. Подойдите, поработаем над вашей.",
    },
    ("SerahWren", 2): {
        "enUS": "Another one with the gift! The arcane stirs when you walk by. Show me what you have learned.",
        "deDE": "Noch jemand mit der Gabe! Das Arkane regt sich, wenn Ihr vorbeigeht. Zeigt mir, was Ihr gelernt habt.",
        "frFR": "Encore une âme douée ! L'arcane frémit à votre passage. Montrez-moi ce que vous avez appris.",
        "ruRU": "Ещё одна душа с даром! Магия оживает, когда вы проходите мимо. Покажите, чему вы научились.",
    },
    ("CorenAshfield", 1): {
        "enUS": "Halt! With a guard like that you will not last an hour out there. Step over here, we will fix it.",
        "deDE": "Halt! Mit so einer Deckung haltet Ihr da draußen keine Stunde durch. Kommt her, das beheben wir.",
        "frFR": "Halte ! Avec une garde pareille, vous ne tiendrez pas une heure là-dehors. Approchez, on va corriger ça.",
        "ruRU": "Стойте! С такой защитой вы там и часа не протянете. Подойдите, сейчас исправим.",
    },
    ("CorenAshfield", 2): {
        "enUS": "Good, another blade! Show me your stance, and I will show you what it lacks.",
        "deDE": "Gut, noch eine Klinge! Zeigt mir Euren Stand, und ich zeige Euch, was ihm fehlt.",
        "frFR": "Bien, une lame de plus ! Montrez-moi votre posture, et je vous montrerai ce qui lui manque.",
        "ruRU": "Хорошо, ещё один клинок! Покажите стойку, а я покажу, чего ей не хватает.",
    },
    ("AlmiraDeene", 1): {
        "enUS": "The Light walks with you, I can see it. Stay a moment, there is more it can teach you.",
        "deDE": "Das Licht geht mit Euch, ich sehe es. Bleibt einen Moment, es kann Euch noch mehr lehren.",
        "frFR": "La Lumière marche à vos côtés, je le vois. Restez un instant, elle a encore à vous apprendre.",
        "ruRU": "Свет идёт рядом с вами, я это вижу. Задержитесь на миг, ему ещё есть чему вас научить.",
    },
    ("AlmiraDeene", 2): {
        "enUS": "Peace be with you. The Light is not merely a gift, it is a responsibility. Let us carry it together.",
        "deDE": "Friede sei mit Euch. Das Licht ist nicht nur eine Gabe, es ist eine Verantwortung. Tragen wir sie gemeinsam.",
        "frFR": "La paix soit avec vous. La Lumière n'est pas qu'un don, c'est une responsabilité. Portons-la ensemble.",
        "ruRU": "Мир вам. Свет — это не просто дар, это ответственность. Понесём её вместе.",
    },
    ("VeslinMarr", 1): {
        "enUS": "Psst. Not so loud. I have some old texts here that may interest you.",
        "deDE": "Pst. Nicht so laut. Ich habe hier ein paar alte Schriften, die Euch interessieren könnten.",
        "frFR": "Psst. Pas si fort. J'ai ici quelques vieux textes qui pourraient vous intéresser.",
        "ruRU": "Тсс. Не так громко. У меня есть старые тексты, которые могут вас заинтересовать.",
    },
    ("VeslinMarr", 2): {
        "enUS": "Ah, another student of quiet matters. Come closer, your shadow already has.",
        "deDE": "Ah, noch jemand, der sich stillen Dingen widmet. Tretet näher, Euer Schatten hat es schon getan.",
        "frFR": "Ah, une autre âme éprise de choses silencieuses. Approchez, votre ombre l'a déjà fait.",
        "ruRU": "А, ещё одна душа, преданная тихим наукам. Подойдите ближе, ваша тень уже это сделала.",
    },
    ("JorenSlate", 1): {
        "enUS": "Eyes open, feet quiet! I heard you coming from the tree line. Come, we can do better.",
        "deDE": "Augen auf, Füße leise! Ich habe Euch schon am Waldrand gehört. Kommt, das geht besser.",
        "frFR": "Les yeux ouverts, le pas léger ! Je vous entends venir depuis la lisière. Approchez, on peut faire mieux.",
        "ruRU": "Глаза открыты, шаг тихий! Я услышал вас ещё с опушки. Подойдите, можно и лучше.",
    },
    ("JorenSlate", 2): {
        "enUS": "Fresh tracks, and they lead right to you. Got a moment? The woods still have a lesson or two.",
        "deDE": "Frische Spuren, und sie führen geradewegs zu Euch. Habt Ihr kurz Zeit? Der Wald hält noch ein paar Lektionen bereit.",
        "frFR": "Des traces fraîches, et elles mènent droit à vous. Vous avez un instant ? La forêt a encore une leçon ou deux.",
        "ruRU": "Свежие следы, и ведут они прямо к вам. Найдётся минутка? У леса есть ещё пара уроков.",
    },
}


def sound_file(trainer: str, line: int) -> str:
    """Path of a line as sounds.data names it, relative to the locale folder."""
    return "Voice/Npc/%s/%s_Greeting_%02d.wav" % (trainer, trainer, line)


def target_path(locale: str, trainer: str, line: int) -> str:
    """Path of a line in the repository."""
    return "data/client/Locales/Locale_%s/%s" % (locale, sound_file(trainer, line))


def prompt(locale: str, trainer: str, line: int) -> str:
    """The text the voice was generated from."""
    return "%s %s" % (TAGS[(trainer, line)], LINES[(trainer, line)][locale])
