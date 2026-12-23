// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game/attribute_stages.h"

#include "shared/proto_data/attributes.pb.h"
#include "shared/proto_data/classes.pb.h"

#include "catch.hpp"

#include <string>

using namespace mmo;

// Attributes have three stages which are reached by assigned attribute points. Stage 1 grants the
// attribute's own spell to every class, stages 2 and 3 a spell of the class. Stage 3 replaces
// stage 2, the stage 1 spell stays beside both.

namespace
{
	constexpr uint32 MightId = 5;
	constexpr uint32 FinesseId = 6;

	constexpr uint32 UniversalSpell = 300;
	constexpr uint32 StageTwoSpell = 200;
	constexpr uint32 StageThreeSpell = 100;

	/// Gives an attribute the thresholds 5, 10 and 15 and its universal spell.
	void SetStages(proto::AttributeEntry& entry, const uint32 spell)
	{
		entry.add_stagethresholds(5);
		entry.add_stagethresholds(10);
		entry.add_stagethresholds(15);
		entry.set_stagespell(spell);
	}

	void AddClassStage(proto::ClassEntry& cls, const uint32 attribute, const uint32 stage, const uint32 spell)
	{
		auto* entry = cls.add_attributestages();
		entry->set_attribute(attribute);
		entry->set_stage(stage);
		entry->set_spell(spell);
	}

	std::vector<uint32> CollectForMight(const proto::Attributes& attributes, const proto::ClassEntry& cls, const uint32 points)
	{
		std::array<uint32, MaxAttributes> assigned{};
		assigned[MightId] = points;
		return CollectAttributeStageSpells(attributes, cls, assigned);
	}
}

TEST_CASE("The attribute stage follows the assigned points", "[attribute_stages]")
{
	proto::AttributeEntry entry;
	SetStages(entry, UniversalSpell);

	CHECK(GetAttributeStage(entry, 0) == 0);
	CHECK(GetAttributeStage(entry, 4) == 0);
	CHECK(GetAttributeStage(entry, 5) == 1);
	CHECK(GetAttributeStage(entry, 9) == 1);
	CHECK(GetAttributeStage(entry, 10) == 2);
	CHECK(GetAttributeStage(entry, 14) == 2);
	CHECK(GetAttributeStage(entry, 15) == 3);
	CHECK(GetAttributeStage(entry, 40) == 3);
}

TEST_CASE("An attribute without thresholds has no stages", "[attribute_stages]")
{
	proto::Attributes attributes;
	auto* entry = attributes.add_entry();
	entry->set_id(MightId);
	entry->set_stagespell(UniversalSpell);

	proto::ClassEntry cls;
	AddClassStage(cls, MightId, 2, StageTwoSpell);

	CHECK(GetAttributeStage(*entry, 100) == 0);
	CHECK(CollectForMight(attributes, cls, 100).empty());
}

TEST_CASE("There are never more than three attribute stages", "[attribute_stages]")
{
	proto::AttributeEntry entry;
	SetStages(entry, UniversalSpell);
	entry.add_stagethresholds(20);

	CHECK(GetAttributeStage(entry, 40) == 3);
}

TEST_CASE("Stage three replaces stage two while the universal spell stays", "[attribute_stages]")
{
	proto::Attributes attributes;
	auto* might = attributes.add_entry();
	might->set_id(MightId);
	SetStages(*might, UniversalSpell);

	proto::ClassEntry cls;
	AddClassStage(cls, MightId, 2, StageTwoSpell);
	AddClassStage(cls, MightId, 3, StageThreeSpell);

	CHECK(CollectForMight(attributes, cls, 4).empty());
	CHECK(CollectForMight(attributes, cls, 5) == std::vector<uint32>{ UniversalSpell });
	CHECK(CollectForMight(attributes, cls, 10) == std::vector<uint32>{ StageTwoSpell, UniversalSpell });
	CHECK(CollectForMight(attributes, cls, 15) == std::vector<uint32>{ StageThreeSpell, UniversalSpell });
}

TEST_CASE("Every attribute stage names its threshold and the spell of the class", "[attribute_stages]")
{
	proto::AttributeEntry might;
	might.set_id(MightId);
	SetStages(might, UniversalSpell);

	proto::ClassEntry cls;
	AddClassStage(cls, FinesseId, 2, 999);
	AddClassStage(cls, MightId, 2, StageTwoSpell);
	AddClassStage(cls, MightId, 3, StageThreeSpell);

	CHECK(GetAttributeStageThreshold(might, 1) == 5);
	CHECK(GetAttributeStageThreshold(might, 3) == 15);
	CHECK(GetAttributeStageSpell(might, cls, 1) == UniversalSpell);
	CHECK(GetAttributeStageSpell(might, cls, 2) == StageTwoSpell);
	CHECK(GetAttributeStageSpell(might, cls, 3) == StageThreeSpell);

	// There is no stage 0 and none beyond the last one, even if the data lists more thresholds
	might.add_stagethresholds(20);
	AddClassStage(cls, MightId, 4, 904);
	for (const uint32 stage : { 0u, 4u, 5u })
	{
		CHECK(GetAttributeStageThreshold(might, stage) == 0);
		CHECK(GetAttributeStageSpell(might, cls, stage) == 0);
	}
}

TEST_CASE("Attribute stage spells are collected per attribute, ascending and only once", "[attribute_stages]")
{
	proto::Attributes attributes;
	auto* might = attributes.add_entry();
	might->set_id(MightId);
	SetStages(*might, UniversalSpell);
	auto* finesse = attributes.add_entry();
	finesse->set_id(FinesseId);
	SetStages(*finesse, UniversalSpell);

	proto::ClassEntry cls;
	AddClassStage(cls, MightId, 2, StageTwoSpell);
	AddClassStage(cls, FinesseId, 2, StageThreeSpell);

	std::array<uint32, MaxAttributes> assigned{};
	assigned[MightId] = 10;
	assigned[FinesseId] = 10;

	CHECK(CollectAttributeStageSpells(attributes, cls, assigned) == std::vector<uint32>{ StageThreeSpell, StageTwoSpell, UniversalSpell });

	// Only the points of the attribute itself reach its stages
	assigned[FinesseId] = 0;
	CHECK(CollectAttributeStageSpells(attributes, cls, assigned) == std::vector<uint32>{ StageTwoSpell, UniversalSpell });
}

TEST_CASE("Invalid attribute stage data is ignored", "[attribute_stages]")
{
	proto::Attributes attributes;
	auto* might = attributes.add_entry();
	might->set_id(MightId);
	SetStages(*might, UniversalSpell);

	// An id beyond the attribute slots has no assigned points
	auto* broken = attributes.add_entry();
	broken->set_id(MaxAttributes);
	SetStages(*broken, 999);

	proto::ClassEntry cls;
	AddClassStage(cls, MightId, 0, 900);
	AddClassStage(cls, MightId, 1, 901);
	AddClassStage(cls, MightId, 4, 904);
	AddClassStage(cls, MaxAttributes, 2, 998);

	CHECK(CollectForMight(attributes, cls, 40) == std::vector<uint32>{ UniversalSpell });
}

TEST_CASE("Mistakes in the attribute stage data are found", "[attribute_stages]")
{
	proto::Attributes attributes;
	auto* might = attributes.add_entry();
	might->set_id(MightId);
	SetStages(*might, UniversalSpell);

	proto::Classes classes;
	auto* cls = classes.add_entry();
	cls->set_id(1);
	AddClassStage(*cls, MightId, 2, StageTwoSpell);
	AddClassStage(*cls, MightId, 3, StageThreeSpell);

	const auto findErrors = [&]
	{
		return FindAttributeStageErrors(attributes, classes, [](const uint32 spell)
			{
				return spell == UniversalSpell || spell == StageTwoSpell || spell == StageThreeSpell;
			});
	};
	REQUIRE(findErrors().empty());

	std::string expected;
	SECTION("Unknown spell of an attribute")
	{
		might->set_stagespell(999);
		expected = "Attribute 5 has unknown stage spell 999";
	}

	SECTION("Unknown spell of a class")
	{
		cls->mutable_attributestages(0)->set_spell(999);
		expected = "Class 1 has unknown spell 999 for stage 2 of attribute 5";
	}

	SECTION("Unknown attribute")
	{
		AddClassStage(*cls, FinesseId, 2, StageTwoSpell);
		expected = "Class 1 has a spell for stage 2 of unknown attribute 6";
	}

	SECTION("Invalid stage")
	{
		// Stage 1 belongs to the attribute itself
		const uint32 stage = GENERATE(0u, 1u, 4u);
		AddClassStage(*cls, MightId, stage, StageTwoSpell);
		expected = "Class 1 has a spell for invalid stage " + std::to_string(stage) + " of attribute 5";
	}

	SECTION("Duplicate row")
	{
		AddClassStage(*cls, MightId, 3, StageTwoSpell);
		expected = "Class 1 has more than one spell for stage 3 of attribute 5";
	}

	SECTION("Equal thresholds")
	{
		might->set_stagethresholds(1, 5);
		expected = "Attribute 5 has stage thresholds that do not ascend";
	}

	SECTION("Falling thresholds")
	{
		might->set_stagethresholds(2, 7);
		expected = "Attribute 5 has stage thresholds that do not ascend";
	}

	SECTION("A stage reached without points")
	{
		might->set_stagethresholds(0, 0);
		expected = "Attribute 5 has stage thresholds that do not ascend";
	}

	CHECK(findErrors() == std::vector<std::string>{ expected });
}

TEST_CASE("The same stage of another attribute or class is no duplicate", "[attribute_stages]")
{
	proto::Attributes attributes;
	proto::Classes classes;
	for (const uint32 id : { MightId, FinesseId })
	{
		auto* attribute = attributes.add_entry();
		attribute->set_id(id);
		SetStages(*attribute, UniversalSpell);
	}
	for (const uint32 id : { 1u, 2u })
	{
		auto* cls = classes.add_entry();
		cls->set_id(id);
		AddClassStage(*cls, MightId, 2, StageTwoSpell);
		AddClassStage(*cls, FinesseId, 2, StageTwoSpell);
	}

	CHECK(FindAttributeStageErrors(attributes, classes, [](uint32) { return true; }).empty());
}
