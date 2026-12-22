// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game/attribute_effect.h"
#include "shared/client_data/proto_client/classes.pb.h"

#include "catch.hpp"

using namespace mmo;

// The character window explains attributes from the client copy of the class data. The numbers must be
// those the server calculates, see attribute_sources_test.cpp of the game server tests.

namespace
{
	constexpr uint32 Might = 5;
	constexpr uint32 Finesse = 6;
	constexpr uint32 Fortitude = 7;
	constexpr uint32 Fervor = 8;
	constexpr uint32 Instinct = 9;

	const char* const g_effects[] = {
		"attackPower", "spellDamage", "healing", "crit", "critDamage", "health", "armor", "blockValue",
		"healthRegen", "mana", "manaRegen", "rage", "energy", "dodge", "critTaken"
	};

	void AddRatio(proto_client::AttributeRatioSource* source, const uint32 attribute, const float pointsPer)
	{
		source->set_attribute(attribute);
		source->set_pointsper(pointsPer);
		source->set_above(20.0f);
	}

	template<typename TSource>
	TSource* AddFactor(TSource* source, const uint32 attribute, const float factor)
	{
		source->set_statid(attribute);
		source->set_factor(factor);
		return source;
	}

	/// A class with every attribute source of the design.
	proto_client::ClassEntry MakeClass()
	{
		proto_client::ClassEntry entry;
		AddFactor(entry.add_attackpowerstatsources(), Might, 2.0f);
		AddFactor(entry.add_armorstatsources(), Fortitude, 2.0f);
		AddFactor(entry.add_healthstatsources(), Fortitude, 15.0f);
		AddFactor(entry.add_manastatsources(), Fervor, 11.0f);
		AddFactor(entry.add_blockvaluestatsources(), Fortitude, 0.5f)->set_above(20.0f);
		AddRatio(entry.add_healthregensources(), Fortitude, 2.0f);
		AddRatio(entry.add_manaregensources(), Fervor, 6.0f);
		AddRatio(entry.add_meleecritsources(), Finesse, 1.5f);
		AddRatio(entry.add_spellcritsources(), Finesse, 1.5f);
		AddRatio(entry.add_critdamagesources(), Finesse, 1.0f);
		AddRatio(entry.add_dodgesources(), Instinct, 2.5f);
		AddRatio(entry.add_spelldamagesources(), Might, 1.25f);
		AddRatio(entry.add_healingsources(), Might, 1.25f);
		AddRatio(entry.add_ragegenerationsources(), Fervor, 2.0f / 3.0f);
		AddRatio(entry.add_energyregensources(), Fervor, 2.0f / 3.0f);
		AddRatio(entry.add_crittakensources(), Instinct, 3.0f);
		return entry;
	}
}

TEST_CASE("Attribute effects count the points above the neutral value", "[attribute_ui]")
{
	const auto entry = MakeClass();

	CHECK(GetAttributeEffect(entry, Might, 35.0f, "spellDamage") == Approx(12.0f));
	CHECK(GetAttributeEffect(entry, Might, 35.0f, "healing") == Approx(12.0f));
	CHECK(GetAttributeEffect(entry, Finesse, 35.0f, "crit") == Approx(10.0f));
	CHECK(GetAttributeEffect(entry, Finesse, 35.0f, "critDamage") == Approx(15.0f));
	CHECK(GetAttributeEffect(entry, Fervor, 35.0f, "rage") == Approx(22.5f));
	CHECK(GetAttributeEffect(entry, Fervor, 35.0f, "energy") == Approx(22.5f));
	CHECK(GetAttributeEffect(entry, Instinct, 35.0f, "critTaken") == Approx(5.0f));
	CHECK(GetAttributeEffect(entry, Instinct, 35.0f, "dodge") == Approx(6.0f));
	CHECK(GetAttributeEffect(entry, Fortitude, 28.0f, "blockValue") == Approx(4.0f));
	CHECK(GetAttributeEffect(entry, Fortitude, 28.0f, "health") == Approx(120.0f));
	CHECK(GetAttributeEffect(entry, Fervor, 28.0f, "mana") == Approx(88.0f));

	for (const char* effect : { "spellDamage", "healing", "crit", "critDamage", "health", "blockValue", "healthRegen",
		"mana", "manaRegen", "rage", "energy", "dodge", "critTaken" })
	{
		for (uint32 attribute = Might; attribute <= Instinct; ++attribute)
		{
			INFO(effect << " of attribute " << attribute);
			CHECK(GetAttributeEffect(entry, attribute, 20.0f, effect) == Approx(0.0f));
			CHECK(GetAttributeEffect(entry, attribute, 12.0f, effect) == Approx(0.0f));
		}
	}
}

TEST_CASE("An attribute source with 0 points per point has no effect", "[attribute_ui]")
{
	auto entry = MakeClass();
	entry.mutable_spelldamagesources(0)->set_pointsper(0.0f);
	CHECK(GetAttributeEffect(entry, Might, 35.0f, "spellDamage") == 0.0f);
}

TEST_CASE("Attack power and armor count every attribute point", "[attribute_ui]")
{
	const auto entry = MakeClass();
	CHECK(GetAttributeEffect(entry, Might, 28.0f, "attackPower") == Approx(56.0f));
	CHECK(GetAttributeEffect(entry, Fortitude, 28.0f, "armor") == Approx(56.0f));
}

TEST_CASE("Regeneration from attributes is shown per five seconds", "[attribute_ui]")
{
	// The server regenerates in ticks of two seconds: 4 health and 3 mana per tick.
	const auto entry = MakeClass();
	CHECK(GetAttributeEffect(entry, Fortitude, 28.0f, "healthRegen") == Approx(10.0f));
	CHECK(GetAttributeEffect(entry, Fervor, 38.0f, "manaRegen") == Approx(7.5f));
}

TEST_CASE("An attribute has no effect the class does not define", "[attribute_ui]")
{
	const proto_client::ClassEntry empty;
	const auto entry = MakeClass();
	for (const char* effect : g_effects)
	{
		INFO(effect);
		CHECK(GetAttributeEffect(empty, Might, 40.0f, effect) == 0.0f);
		// No source names slot 0
		CHECK(GetAttributeEffect(entry, 0, 40.0f, effect) == 0.0f);
	}
	CHECK(GetAttributeEffect(entry, Might, 40.0f, "crit") == 0.0f);
	CHECK(GetAttributeEffect(entry, Might, 40.0f, "unknown") == 0.0f);

	proto_client::ClassEntry broken;
	AddRatio(broken.add_dodgesources(), Instinct, 0.0f);
	CHECK(GetAttributeEffect(broken, Instinct, 40.0f, "dodge") == 0.0f);
}
