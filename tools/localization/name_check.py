# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Checks that translated texts call things by the name they have in that language.

    python tools/localization/name_check.py                     # every problem
    python tools/localization/name_check.py --only quests:137   # one entry (or a whole catalog: quests)
    python tools/localization/name_check.py --names "Ruthless Strike" Haven   # how the game calls it
    python tools/localization/name_check.py --references 77     # texts that mention the entry's name

Run it after every change to a name or a text. tools/tests/test_localized_names.py runs the same
check in the gate. Rules, by the word in square brackets:

[literal]   A spell text that mentions another spell writes "$<id>n" instead of the name; the client
            puts the name in (src/shared/game_client/spell_text_formatter.h). In all languages.
[tokens]    All languages of a spell text mention the same spells.
[same-name] Entries with the same English name have the same translated name.
[mention]   A text that contains the name of a spell, item, creature, object, zone, quest or class in
            English contains its translated name in the translation. Words are compared by their stem,
            so declined forms pass.
[person]    The same for a part of a creature's name ("Stonehammer" for Thalric Stonehammer).
[address]   German texts say Ihr/Euch to the player, never du/dich/dein. A singular command without such a
            word ("Dann halt still") is not found, read for it.

Quests, gossip and the like cannot use a placeholder: the client does not know names of creatures or
items before it has asked the server for them. That is why these are compared.

An intended deviation goes into name_check_exceptions.json with its reason. One that no longer
matches anything is reported too.
"""

import argparse
import json
import re
import sys
import unicodedata
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "data_diff"))
import gamedata_schema  # noqa: E402

EXCEPTIONS = Path(__file__).with_name("name_check_exceptions.json")
# LocaleIndex (src/shared/base/localization.h)
LOCALES = {1: "deDE", 2: "enGB", 3: "frFR", 4: "ruRU"}
TRANSLATED = ("deDE", "frFR", "ruRU")
CATALOGS = ("spells", "items", "units", "objects", "quests", "gossip_menus", "zones", "loading_tips", "cutscenes",
	"emotes", "skills", "attributes", "triggers", "pets")
NAMED = ("spells", "items", "units", "objects", "quests", "zones")
NAME_TOKEN = re.compile(r"\$(\d*)[nN]")
# Words that only fit somebody one is on first-name terms with
INFORMAL = re.compile(r"\b(?:du|dich|dir|dein(?:e[mnrs]?)?)\b", re.IGNORECASE)
# Articles and prepositions: a name keeps its identity without them
SMALL_WORDS = set("der die das des dem den und of the von vom zum zur im in am le la les de du des d l et a au aux un une mit pour".split())


class Text:
	"""One string of the game: the English one and its translations."""

	def __init__(self, kind, entry_id, field, english, translations):
		self.kind, self.id, self.field = kind, entry_id, field
		self.english, self.translations = english, translations

	def __str__(self):
		return "{}:{} {}".format(self.kind, self.id, self.field)


def _walk(kind, entry_id, message, path):
	fields = message.DESCRIPTOR.fields_by_name
	for field in message.DESCRIPTOR.fields:
		value = getattr(message, field.name)
		if field.name.endswith("_loc") and field.name[:-4] in fields:
			base = getattr(message, field.name[:-4])
			english = base if isinstance(base, str) else (base[0] if len(base) else "")
			yield Text(kind, entry_id, path + field.name[:-4], english,
				{LOCALES[row.locale]: row.value for row in value if row.locale in LOCALES and row.value})
		elif field.message_type and hasattr(value, "__len__"):
			for index, child in enumerate(value):
				yield from _walk(kind, entry_id, child, "{}{}[{}].".format(path, field.name, index))


def _interface_strings(root):
	"""Localization.txt of the client, keyed like the game data."""
	tables = {}
	for locale in ("enUS",) + TRANSLATED:
		source = (root / "data/client/Locales" / ("Locale_" + locale) / "Localization.txt").read_text(encoding="utf-8")
		tables[locale] = dict(re.findall(r'key\s*=\s*"([^"]+)"\s*,\s*string\s*=\s*"((?:[^"\\]|\\.)*)"', source))
	for key, english in tables["enUS"].items():
		yield Text("ui", key, "string", english, {locale: tables[locale][key] for locale in TRANSLATED if tables[locale].get(key)})


def load_texts(root=ROOT):
	"""Every localized string. Raises gamedata_schema.DecoderUnavailable without a protobuf compiler."""
	decoder = gamedata_schema.open_decoder(str(root))
	texts = []
	for stem in CATALOGS:
		for entry in decoder.decode(stem, (root / "data/editor/data" / (stem + ".data")).read_bytes()).entry:
			texts.extend(_walk(stem, entry.id, entry, ""))
	texts.extend(_interface_strings(root))
	return texts


def fold(text):
	"""Lower case without accents: "Hügelgräber" and "Hügelgrab" share a stem."""
	text = unicodedata.normalize("NFD", text.lower().replace("ß", "ss").replace("œ", "oe").replace("’", "'"))
	return "".join(char for char in text if not unicodedata.combining(char))


def words(text):
	return re.findall(r"[^\W\d_]+", fold(text))


def _stem(word, locale):
	if locale == "ruRU":
		return word[:max(3, len(word) - 3)] if len(word) > 4 else word[:max(2, len(word) - 1)]
	return word[:max(4, len(word) - 2)] if len(word) > 4 else word


def mentions(text_words, name, locale):
	"""True when all words of `name` are in the text, declined or not. German compounds
	("Banditenlager") may also be written with a hyphen or as two words."""
	parts = [word for word in words(name) if word not in SMALL_WORDS] or words(name)
	joined = "".join(text_words) if locale == "deDE" and len(parts) > 1 else ""
	return (all(any(word.startswith(_stem(part, locale)) for word in text_words) for part in parts)
		or bool(joined) and "".join(parts[:-1]) + _stem(parts[-1], locale) in joined)


def _pattern(names, plural=True):
	alternatives = "|".join(re.escape(name) for name in sorted(names, key=len, reverse=True))
	return re.compile(r"(?<![\w$])(?:" + alternatives + r")(?=" + ("s?" if plural else "") + r"(?!\w))(?!-)") if names else re.compile(r"(?!)")


def _is_class_name(text):
	"""CLASS_MAGE, but not CLASS_HINT_0 or CLASS_STATUS_ACTIVE."""
	return text.kind == "ui" and re.fullmatch("CLASS_[A-Z]+", text.id) is not None


class Checker:
	def __init__(self, texts, exceptions):
		self.texts = texts
		self.ordinary = set(exceptions["ordinary_words"])
		self.exceptions = {(row["text"], row["name"], row.get("locale")): row["reason"] for row in exceptions["mentions"]}
		self.used = set()
		self.names = defaultdict(list)
		classes = {text.english for text in texts if _is_class_name(text)}
		self.spell_names = {}
		for text in texts:
			is_class = _is_class_name(text)
			if text.kind == "spells" and text.field == "name":
				self.spell_names[text.id] = text.english
			if is_class or (text.kind in NAMED and text.field == "name" and text.english[:1].isupper()):
				# The spells that change the class are called like it
				if text.kind != "spells" or text.english not in classes:
					self.names[text.english].append(text)
		self.classes = classes

	def _excepted(self, text, name, locale):
		for key in ((str(text), name, locale), (str(text), name, None)):
			if key in self.exceptions:
				self.used.add(key)
				return True
		return False

	def _name_in(self, entry, locale):
		return entry.translations.get(locale) or entry.english

	def spell_texts(self):
		spells = set(self.spell_names.values()) - self.classes - self.ordinary
		pattern = _pattern(spells, plural=False)
		for text in self.texts:
			if text.kind != "spells" or text.field == "name" or not text.english:
				continue
			own = self.spell_names[text.id]
			for name in sorted(set(pattern.findall(text.english))):
				# "Smite an enemy" at the start of a sentence is the verb
				if name == own and not re.search(r"[\w,;:] " + re.escape(name) + r"(?!\w)", text.english):
					continue
				if not self._excepted(text, name, None):
					ids = sorted(spell for spell, other in self.spell_names.items() if other == name)
					yield "[literal] {}: \"{}\" is written out, use ${}n".format(text, name, "" if name == own else ids[0])
			expected = set(NAME_TOKEN.findall(text.english))
			for locale, value in sorted(text.translations.items()):
				found = set(NAME_TOKEN.findall(value))
				if found != expected:
					yield "[tokens] {} {}: mentions spells {}, English {}".format(text, locale, sorted(found), sorted(expected))

	def same_names(self):
		for name, entries in self.names.items():
			for locale in TRANSLATED:
				found = defaultdict(list)
				for entry in entries:
					if entry.translations.get(locale):
						found[entry.translations[locale].lower()].append(str(entry).rsplit(" ", 1)[0])
				if len(found) > 1 and not any(self._excepted(entry, name, locale) for entry in entries):
					yield "[same-name] \"{}\" {}: {}".format(name, locale, "; ".join(
						"\"{}\" ({})".format(translated, ", ".join(where[:4])) for translated, where in sorted(found.items())))

	def name_mentions(self):
		everything = _pattern(set(self.names) - self.ordinary)
		# Spells in spell texts are the business of the placeholders
		no_spells = _pattern({name for name, entries in self.names.items() if any(entry.kind != "spells" for entry in entries)} - self.ordinary)
		for text in self.texts:
			pattern = no_spells if text.kind == "spells" else everything
			if text.field == "name" or _is_class_name(text):
				continue
			for name in sorted(set(pattern.findall(text.english))):
				for locale in TRANSLATED:
					value = text.translations.get(locale)
					if not value or value == text.english:
						continue  # not translated at all
					options = sorted({self._name_in(entry, locale) for entry in self.names[name]})
					text_words = words(value)
					if not any(mentions(text_words, option, locale) for option in options) and not self._excepted(text, name, locale):
						yield "[mention] {} {}: \"{}\" is called {}, not so in: {}".format(
							text, locale, name, " or ".join('"' + option + '"' for option in options), _excerpt(value))

	def person_mentions(self):
		"""Parts of creature names that are no ordinary word, i.e. never written in lower case."""
		ordinary = set()
		for text in self.texts:
			ordinary.update(re.findall(r"\b[a-z]{3,}\b", text.english))
		persons = defaultdict(list)
		for text in self.texts:
			if text.kind == "units" and text.field == "name":
				for part in re.findall(r"[A-Z][a-z]{3,}", text.english):
					if part.lower() not in ordinary and part not in self.names and part not in self.ordinary:
						persons[part].append(text)
		pattern = _pattern(persons)
		full = _pattern(set(self.names) - self.ordinary)
		for text in self.texts:
			if text.field == "name":
				continue
			for part in sorted(set(pattern.findall(full.sub(" ", text.english)))):
				for locale in TRANSLATED:
					value = text.translations.get(locale)
					if not value or value == text.english:
						continue
					text_words = words(value)
					options = sorted({self._name_in(unit, locale) for unit in persons[part]})
					named = any(word.startswith(_stem(other, locale)) for option in options for other in words(option)
						if len(other) > 2 and other not in SMALL_WORDS for word in text_words)
					left_english = fold(part) in text_words and not any(fold(part) in words(option) for option in options)
					if (not named or left_english) and not self._excepted(text, part, locale):
						yield "[person] {} {}: \"{}\" is part of {}, not so in: {}".format(
							text, locale, part, " or ".join('"' + option + '"' for option in options), _excerpt(value))

	def informal_address(self):
		for text in self.texts:
			value = text.translations.get("deDE", "")
			for word in sorted({word.lower() for word in INFORMAL.findall(value)}):
				if not self._excepted(text, word, "deDE"):
					yield "[address] {} deDE: \"{}\" instead of Ihr/Euch: {}".format(text, word, _excerpt(value))

	def problems(self):
		"""Every problem as one line."""
		found = [*self.spell_texts(), *self.same_names(), *self.name_mentions(), *self.person_mentions(), *self.informal_address()]
		for key in self.exceptions:
			if key not in self.used:
				found.append("[exception] {} \"{}\" {}: no longer needed, remove it from {}".format(key[0], key[1], key[2] or "", EXCEPTIONS.name))
		return found


def _excerpt(text, limit=220):
	text = " ".join(text.split())
	return text if len(text) <= limit else text[:limit - 3] + "..."


def load_exceptions(path=EXCEPTIONS):
	return json.loads(path.read_text(encoding="utf-8"))


def main():
	parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
	parser.add_argument("--only", metavar="CATALOG[:ID]", help="report only problems in these texts")
	parser.add_argument("--names", nargs="+", metavar="NAME", help="print the translations of English names")
	parser.add_argument("--references", type=int, metavar="SPELL", help="print the spell texts that mention a spell with $<id>n")
	arguments = parser.parse_args()
	sys.stdout.reconfigure(encoding="utf-8")

	try:
		checker = Checker(load_texts(), load_exceptions())
	except gamedata_schema.DecoderUnavailable as error:
		sys.exit(str(error))

	if arguments.names:
		for name in arguments.names:
			hits = [entry for known, entries in checker.names.items() if name.lower() in known.lower() for entry in entries]
			for entry in hits or ():
				print("{} \"{}\": {}".format(str(entry).rsplit(" ", 1)[0], entry.english,
					", ".join("{} \"{}\"".format(locale, checker._name_in(entry, locale)) for locale in TRANSLATED)))
			if not hits:
				print("\"{}\": no such name".format(name))
		return 0
	if arguments.references is not None:
		for text in checker.texts:
			if str(arguments.references) in NAME_TOKEN.findall(text.english):
				print("{} ({}): {}".format(text, checker.spell_names.get(text.id), _excerpt(text.english)))
		return 0

	problems = checker.problems()
	if arguments.only:
		catalog, _, entry = arguments.only.partition(":")
		wanted = re.compile(r"\b" + re.escape(catalog) + ":" + (re.escape(entry) + r"\b" if entry else ""))
		problems = [problem for problem in problems if wanted.search(problem)]
	print("\n".join(problems) or "All names are consistent.")
	return 1 if problems else 0


if __name__ == "__main__":
	sys.exit(main())
