# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Translates game data entries into what they mean in the game: {label: value} with names in
place of ids. Only what a player can notice becomes a fact; positions, rotations, flags and
internal links do not (gamedata_diff counts the entries that changed only there)."""

import re

ATTRIBUTE_STAT_START = 64  # item_stat::AttributeStart


class Text(str):
	"""Prose. Reported as reworded, not as old -> new."""


class Look(str):
	"""A value that means nothing in words (a model id). Reported as changed, without the value."""


class Names(tuple):
	"""An unordered list of names. Reported as what was added and removed."""

	def __new__(cls, names):
		return super().__new__(cls, sorted(set(names)))


class Parts(tuple):
	"""The parts of one value, e.g. of a spell effect. Only the parts that differ are reported."""


class Table(dict):
	"""{name: value}, e.g. what drops at which chance. Reported row by row."""


def number(value):
	"""At most three decimals and no trailing zeros: 0.4000000059 -> 0.4."""
	text = "{:.3f}".format(value).rstrip("0").rstrip(".")
	return "0" if text in ("", "-0") else text


def signed(value):
	return number(value) if value < 0 else "+" + number(value)


def seconds(milliseconds):
	return number(milliseconds / 1000.0) + " s"


def money(copper):
	parts = [(copper // 10000, "g"), (copper // 100 % 100, "s"), (copper % 100, "c")]
	return " ".join("{}{}".format(amount, unit) for amount, unit in parts if amount) or "0c"


def span(low, high):
	return number(low) if low == high else "{} to {}".format(number(low), number(high))


class World:
	"""One version of the game data. `load(stem)` returns the decoded file or None."""

	def __init__(self, load, enums):
		self._load = load
		self.enums = enums
		self._files = {}
		self._users = None

	def file(self, stem):
		if stem not in self._files:
			self._files[stem] = self._load(stem)
		return self._files[stem]

	def entries(self, stem):
		"""{id: entry}; entries without an id field are keyed by position."""
		message = self.file(stem)
		rows = getattr(message, "entry", None) if message is not None else None
		if rows is None:
			return {}
		return {getattr(row, "id", index): row for index, row in enumerate(rows)}

	def name(self, stem, entry_id):
		"""The name to call an entry by, "#id" when it is missing."""
		entry = self.entries(stem).get(entry_id)
		if entry is None:
			return "#{}".format(entry_id)
		if stem == "talents":
			return self.name("spells", entry.ranks[0]) if entry.ranks else "#{}".format(entry_id)
		name = getattr(entry, "name", "")
		if isinstance(name, bytes):
			name = name.decode("utf-8", "replace")
		name = name or "#{}".format(entry_id)
		if stem == "spells" and entry.rank > 0:
			name += " (Rank {})".format(entry.rank)
		return name

	def stat(self, stat_type):
		if stat_type >= ATTRIBUTE_STAT_START:
			return self.name("attributes", stat_type - ATTRIBUTE_STAT_START)
		return self.enums.name("item_stat", stat_type)

	def range(self, range_id):
		entry = self.entries("ranges").get(range_id)
		return number(entry.range) + " m" if entry is not None else "#{}".format(range_id)

	def users(self, spell_id):
		"""Who has a spell, so that a change of "Cleave" says whose Cleave it is."""
		if self._users is None:
			self._users = {}
			def add(spell, user):
				if spell and "[OBSOLETE]" not in user:
					found = self._users.setdefault(spell, [])
					if user not in found:
						found.append(user)
			for class_id, entry in self.entries("classes").items():
				for row in entry.spells:
					add(row.spell, entry.name)
				for stage in entry.attributeStages:
					add(stage.spell, entry.name)
			tabs = self.entries("talent_tabs")
			for entry in self.entries("talents").values():
				tab = tabs.get(entry.tab)
				for spell in entry.ranks:
					add(spell, "{} talent".format(self.name("classes", tab.class_id)) if tab is not None else "talent")
			for entry in self.entries("races").values():
				for spell in entry.racialSpells:
					add(spell, entry.name)
			for entry in self.entries("units").values():
				for row in entry.creaturespells:
					add(row.spellid, "creature " + entry.name)
			for entry in self.entries("items").values():
				for row in entry.spells:
					add(row.spell, "item " + entry.name)
		found = self._users.get(spell_id)
		if found is None and spell_id in self.entries("spells"):
			# Higher ranks are found through the first one.
			found = self._users.get(self.entries("spells")[spell_id].baseid)
		return found or []

	def title(self, stem, entry_id):
		"""The name plus whom it belongs to."""
		name = self.name(stem, entry_id)
		owners = []
		if stem == "spells":
			owners = self.users(entry_id)
		elif stem == "talents":
			tab = self.entries("talent_tabs").get(self.entries(stem)[entry_id].tab)
			owners = [self.name("classes", tab.class_id)] if tab is not None else []
		if not owners:
			return name
		return "{} [{}{}]".format(name, ", ".join(owners[:2]), ", ..." if len(owners) > 2 else "")


class _Facts(dict):
	"""Facts of one entry. A label used twice gets a number, an absent value is left out."""

	def add(self, label, value):
		if value is None or len(value) == 0:
			return
		unique = label
		count = 1
		while unique in self:
			count += 1
			unique = "{} ({})".format(label, count)
		self[unique] = value


def _effect(world, effect):
	"""(label, value) of a spell effect."""
	enums = world.enums
	aura = enums.name("aura", effect.aura) if effect.aura else ""
	kind = aura or enums.name("effect", effect.type)
	parts = []
	low = effect.basepoints + effect.basedice
	high = effect.basepoints + max(effect.diesides, effect.basedice)
	if low or high:
		parts.append(span(low, high))
	if effect.pointsperlevel:
		parts.append("{} per level".format(signed(effect.pointsperlevel)))
	if effect.powerbonusfactor:
		parts.append("bonus factor {}".format(number(effect.powerbonusfactor)))
	if effect.multiplevalue:
		parts.append("multiplier {}".format(number(effect.multiplevalue)))
	if effect.dmgmultiplier != 1.0:
		parts.append("damage multiplier {}".format(number(effect.dmgmultiplier)))
	if effect.pointspercombopoint:
		parts.append("{} per combo point".format(effect.pointspercombopoint))
	if effect.amplitude:
		parts.append("every {}".format(seconds(effect.amplitude)))
	if effect.radius:
		parts.append("radius {} m".format(number(effect.radius)))
	if effect.chaintarget:
		parts.append("{} chain targets".format(effect.chaintarget))
	if effect.triggerspell:
		parts.append("triggers " + world.name("spells", effect.triggerspell))
	if effect.summonunit:
		parts.append("summons " + world.name("units", effect.summonunit))
	if effect.itemtype:
		parts.append("creates " + world.name("items", effect.itemtype))
	if aura in ("Mod Stat", "Mod Stat Pct"):
		parts.append(world.name("attributes", effect.miscvaluea))
	elif aura in ("Add Flat Modifier", "Add Pct Modifier"):
		parts.append("on " + enums.name("spell_mod", effect.miscvaluea))
	elif kind in ("Energize", "Energize Pct", "Periodic Energize", "Mod Power Regen Percent"):
		parts.append(enums.name("power", effect.miscvaluea))
	return "Effect " + kind, Parts(parts or ["yes"])


def _named_spells(world, entry):
	"""The description with the names of spells in place of "$77n", like the client shows it."""
	def name(match):
		spell = world.entries("spells").get(int(match.group(1))) if match.group(1) else entry
		return spell.name if spell is not None else match.group(0)
	return re.sub(r"\$(\d*)[nN]", name, entry.description)


def _spell(world, entry, facts):
	facts.add("Cast time", seconds(entry.casttime) if entry.casttime else "instant")
	facts.add("Cooldown", seconds(entry.cooldown) if entry.cooldown else "none")
	facts.add("Shared cooldown", seconds(entry.categorycooldown) if entry.categorycooldown else None)
	power = world.enums.name("power", entry.powertype)
	facts.add("Cost", "{} {}".format(entry.cost, power) if entry.cost else ("{} % {}".format(entry.costpct, power) if entry.costpct else "none"))
	facts.add("Duration", seconds(entry.duration) if entry.duration > 0 else None)
	facts.add("Range", world.range(entry.rangetype) if entry.rangetype in world.entries("ranges") else None)
	facts.add("Maximum targets", str(entry.maxtargets) if entry.maxtargets else None)
	facts.add("Charges", str(entry.proccharges) if entry.proccharges else None)
	facts.add("Proc chance", "{} %".format(entry.procchance) if entry.procchance else None)
	facts.add("Proc cooldown", seconds(entry.proccooldown) if entry.proccooldown else None)
	facts.add("Stacks", str(entry.stackamount) if entry.stackamount else None)
	facts.add("Threat multiplier", number(entry.threat_multiplier) if entry.threat_multiplier != 1.0 else None)
	facts.add("Required profession skill", str(entry.skillrequired) if entry.skillrequired else None)
	facts.add("Reagents", ", ".join("{} x {}".format(row.count, world.name("items", row.item)) for row in entry.reagents))
	for effect in entry.effects:
		facts.add(*_effect(world, effect))
	facts.add("Tooltip", Text(_named_spells(world, entry)))


def _item(world, entry, facts):
	facts.add("Quality", world.enums.name("quality", entry.quality))
	facts.add("Required level", str(entry.requiredlevel) if entry.requiredlevel else None)
	if entry.HasField("damage"):
		facts.add("Damage", span(entry.damage.mindmg, entry.damage.maxdmg))
		facts.add("Attack speed", seconds(entry.delay) if entry.delay else None)
	facts.add("Armor", str(entry.armor) if entry.armor else None)
	facts.add("Block", str(entry.block) if entry.block else None)
	facts.add("Stats", ", ".join("{:+d} {}".format(stat.value, world.stat(stat.type)) for stat in entry.stats if stat.value))
	for school in ("holy", "fire", "nature", "frost", "shadow", "arcane"):
		value = getattr(entry, school + "res")
		facts.add(school.capitalize() + " resistance", "{:+d}".format(value) if value else None)
	facts.add("Spells", Names(world.name("spells", row.spell) for row in entry.spells if row.spell))
	facts.add("Bag slots", str(entry.containerslots) if entry.containerslots else None)
	facts.add("Stack size", str(entry.maxstack) if entry.maxstack > 1 else None)
	facts.add("Vendor buys it for", money(entry.sellprice) if entry.sellprice else None)
	facts.add("Vendor price", money(entry.buyprice) if entry.buyprice else None)
	facts.add("Item set", world.name("item_sets", entry.itemset) if entry.itemset else None)
	facts.add("Appearance", Look(entry.displayid))
	facts.add("Description", Text(entry.description))


def _unit(world, entry, facts):
	facts.add("Level", span(entry.minlevel, entry.maxlevel))
	facts.add("Elite strength", "x{}".format(number(entry.eliteStatMultiplier)) if entry.eliteStatMultiplier != 1.0 else None)
	if not entry.useStatBasedSystem:
		facts.add("Health", span(entry.minlevelhealth, entry.maxlevelhealth))
		facts.add("Melee damage", span(entry.minmeleedmg, entry.maxmeleedmg))
	facts.add("Damage per level", number(entry.damagePerLevel) if entry.damagePerLevel else None)
	facts.add("Armor", number(entry.baseArmor) if entry.baseArmor else None)
	facts.add("Attack speed", seconds(entry.meleeattacktime))
	facts.add("Run speed", number(entry.runspeed))
	facts.add("Casts", Names(world.name("spells", row.spellid) for row in entry.creaturespells))
	facts.add("Time between casts", Table((world.name("spells", row.spellid),
		span(row.mincooldown / 1000.0, max(row.mincooldown, row.maxcooldown) / 1000.0) + " s")
		for row in entry.creaturespells if row.mincooldown >= 0))
	facts.add("Loot tables", Names(world.name("unit_loot", loot) for loot in entry.unitlootentries))
	facts.add("Gold", "{} to {}".format(money(entry.minlootgold), money(entry.maxlootgold)) if entry.maxlootgold else None)
	facts.add("Offers quests", Names(world.name("quests", quest) for quest in entry.quests))
	facts.add("Completes quests", Names(world.name("quests", quest) for quest in entry.end_quests))
	facts.add("Can be tamed", "yes" if entry.tame_pet_entry else None)
	facts.add("Size", number(entry.scale))
	facts.add("Appearance", Look("{}/{}".format(entry.maleModel, entry.femaleModel)))
	facts.add("Title", entry.subname)


def _quest(world, entry, facts):
	facts.add("Minimum level", str(entry.minlevel))
	facts.add("Quest level", str(entry.questlevel) if entry.questlevel else None)
	facts.add("Follows", world.name("quests", abs(entry.prevquestid)) if entry.prevquestid else None)
	for row in entry.requirements:
		if row.itemid:
			facts.add("Collect " + world.name("items", row.itemid), str(row.itemcount))
		if row.creatureid:
			facts.add(("Use on " if row.spellcast else "Defeat ") + world.name("units", row.creatureid), str(row.creaturecount))
		if row.objectid:
			facts.add("Use " + world.name("objects", row.objectid), str(row.objectcount))
		if row.text and not (row.itemid or row.creatureid or row.objectid):
			facts.add("Objective", row.text)
	facts.add("Experience", str(entry.rewardxp) if entry.rewardxp else None)
	facts.add("Class experience", str(entry.rewardclassxp) if entry.rewardclassxp else None)
	facts.add("Money", money(entry.rewardmoney) if entry.rewardmoney else None)
	facts.add("Reward", Names("{}{}".format(world.name("items", row.itemid), " x{}".format(row.count) if row.count > 1 else "") for row in entry.rewarditems))
	facts.add("Reward to choose from", Names(world.name("items", row.itemid) for row in entry.rewarditemschoice))
	facts.add("Teaches", world.name("spells", entry.rewardspell) if entry.rewardspell else None)
	facts.add("Unlocks class", world.name("classes", entry.unlocksclass) if entry.HasField("unlocksclass") else None)
	facts.add("Time limit", "{} s".format(entry.timelimit) if entry.timelimit else None)
	facts.add("Text", Text("\n".join((entry.detailstext, entry.objectivestext, entry.offerrewardtext, entry.requestitemstext, entry.endtext)).strip()))


def _loot(world, entry, facts):
	chances = {}
	for group in entry.groups:
		for row in group.definitions:
			chance = "{} %".format(number(row.dropchance)) if row.dropchance else "equal share"
			if (row.mincount, row.maxcount) != (1, 1):
				chance += " ({} pieces)".format(span(row.mincount, row.maxcount))
			chances.setdefault(world.name("items", row.item), []).append(chance)
	facts.add("Drops", Table((item, " and ".join(sorted(found))) for item, found in chances.items()))
	facts.add("Money", "{} to {}".format(money(entry.minmoney), money(entry.maxmoney)) if entry.maxmoney else None)


def _vendor(world, entry, facts):
	facts.add("Sells", Names(world.name("items", row.item) for row in entry.items))


def _trainer(world, entry, facts):
	facts.add("Teaches", Table((world.name("spells", row.spell), "{} from level {}".format(money(row.spellcost), row.reqlevel))
		for row in entry.spells))


def _talent(world, entry, facts):
	facts.add("Ranks", str(len(entry.ranks)))
	facts.add("Points needed in the tree", str(entry.required_points) if entry.required_points else None)
	facts.add("Requires", Names("{} (rank {})".format(world.name("talents", row.talent_id), row.rank) for row in entry.prerequisites))
	facts.add("Can be learned", "not yet" if entry.placeholder else "yes")


def _class(world, entry, facts):
	facts.add("Playable", "no" if entry.disabled else "yes")
	facts.add("Learns", Table((world.name("spells", row.spell), "level {}".format(row.level)) for row in entry.spells))
	facts.add("Attribute stages", Table(("{} {}".format(world.name("attributes", row.attribute), row.stage), world.name("spells", row.spell))
		for row in entry.attributeStages))
	if entry.levelbasevalues:
		for label, field in (("Base health", "health"), ("Base mana", "mana")):
			first, last = getattr(entry.levelbasevalues[0], field), getattr(entry.levelbasevalues[-1], field)
			facts.add(label, "{} at level 1, {} at level {}".format(first, last, len(entry.levelbasevalues)) if last else None)
	facts.add("Attack power per level", number(entry.attackPowerPerLevel) if entry.attackPowerPerLevel else None)
	# "attackPowerStatSources" -> "Attack power from Finesse"
	for field, rows in entry.ListFields():
		for suffix in ("StatSources", "statsources", "Sources"):
			if field.name.endswith(suffix):
				what = "".join(" " + char.lower() if char.isupper() else char for char in field.name[:-len(suffix)]).capitalize()
				for row in rows:
					if hasattr(row, "statId"):
						facts.add("{} from {}".format(what, world.name("attributes", row.statId)), "{} per point".format(number(row.factor)))
					else:
						facts.add("{} from {}".format(what, world.name("attributes", row.attribute)), "1 per {} points".format(number(row.pointsPer)))
				break


def _race(world, entry, facts):
	facts.add("Playable", "no" if entry.disabled else "yes")
	facts.add("Classes", Names(world.name("classes", class_id) for class_id in entry.allowedClasses))
	facts.add("Racial abilities", Names(world.name("spells", spell) for spell in entry.racialSpells))
	for class_id in sorted(entry.initialItems):
		facts.add("Starting items of the " + world.name("classes", class_id),
			Names(world.name("items", item) for item in entry.initialItems[class_id].items))
	for class_id in sorted(entry.initialSpells):
		facts.add("Starting abilities of the " + world.name("classes", class_id),
			Names(world.name("spells", spell) for spell in entry.initialSpells[class_id].spells))


def _map(world, entry, facts):
	for label, stem, rows, field in (("Creatures", "units", entry.unitspawns, "unitentry"), ("Objects", "objects", entry.objectspawns, "objectentry")):
		counts = {}
		for row in rows:
			name = world.name(stem, getattr(row, field))
			counts[name] = counts.get(name, 0) + row.maxcount
		facts.add(label, Table((name, str(count)) for name, count in counts.items()))
	facts.add("Bosses", Names(row.name for row in entry.encounters))


def _attribute(world, entry, facts):
	facts.add("Points for the stages", ", ".join(str(points) for points in entry.stageThresholds))
	facts.add("Stage 1 ability", world.name("spells", entry.stageSpell) if entry.stageSpell else None)
	facts.add("Tooltip", Text(entry.description))


def _item_set(world, entry, facts):
	for row in entry.spells:
		facts.add("Bonus for {} pieces".format(row.itemcount), world.name("spells", row.spell))


def _pet(world, entry, facts):
	facts.add("Abilities", Names([world.name("spells", spell) for spell in entry.default_spells]
		+ ["{} (level {})".format(world.name("spells", row.spell), row.level) for row in entry.level_spells]))
	for stat in ("health", "mana", "damage", "armor"):
		facts.add(stat.capitalize(), "x" + number(getattr(entry, stat + "_multiplier")))


def _named(world, entry, facts):
	pass


# In the order players care; everything not listed here is internal.
CATALOGS = {
	"spells": ("Spells", _spell),
	"talents": ("Talents", _talent),
	"classes": ("Classes", _class),
	"races": ("Races", _race),
	"attributes": ("Attributes", _attribute),
	"items": ("Items", _item),
	"item_sets": ("Item sets", _item_set),
	"quests": ("Quests", _quest),
	"units": ("Creatures and NPCs", _unit),
	"maps": ("Maps", _map),
	"zones": ("Zones", _named),
	"pets": ("Pets", _pet),
	"unit_loot": ("Creature loot", _loot),
	"object_loot": ("Chest and object loot", _loot),
	"item_loot": ("Container loot", _loot),
	"skinning_loot": ("Skinning loot", _loot),
	"vendors": ("Vendors", _vendor),
	"trainers": ("Trainers", _trainer),
	"emotes": ("Emotes", _named),
}


def facts_of(world, stem, entry):
	facts = _Facts()
	name = getattr(entry, "name", "")
	facts.add("Name", name.decode("utf-8", "replace") if isinstance(name, bytes) else name)
	CATALOGS[stem][1](world, entry, facts)
	return facts
