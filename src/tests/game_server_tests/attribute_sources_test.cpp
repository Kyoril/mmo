// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "test_unit_factory.h"

#include "game/object_type_id.h"
#include "shared/proto_data/unit_classes.pb.h"
#include "asio/io_service.hpp"

#include "catch.hpp"

using namespace mmo;
using namespace mmo::test;

// Attribute ratio sources turn attribute points into derived values. A source may name a neutral
// value ("above"): only the points above it count then, and fewer points never cost anything.
// Without one a source adds value / pointsPer, negative values included.

namespace
{
	constexpr uint32 TestAttribute = 6;

	template<typename TSource>
	google::protobuf::RepeatedPtrField<TSource> MakeSources(const uint32 attribute, const float above)
	{
		google::protobuf::RepeatedPtrField<TSource> sources;
		auto* source = sources.Add();
		source->set_attribute(attribute);
		source->set_pointsper(2.0f);
		if (above != 0.0f)
		{
			source->set_above(above);
		}

		return sources;
	}

	/// Gives the unit the same amount of the test attribute in its modifiers and its replicated field.
	void SetTestAttribute(GamePlayerS& unit, const int32 value)
	{
		unit.SetModifierValue(GameUnitS::GetUnitModByStat(TestAttribute), unit_mod_type::TotalValue, static_cast<float>(value));
		unit.Set<uint32>(object_fields::Stat + TestAttribute, static_cast<uint32>(value));
	}
}

TEST_CASE("An attribute source only counts the points above its neutral value", "[attribute_sources]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto unit = MakeUnit(project, timers);
	const auto sources = MakeSources<proto::AttributeRatioSource>(TestAttribute, 20.0f);

	SetTestAttribute(*unit, 26);
	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(3.0f));
	CHECK(unit->SumAttributeFieldRatios(sources) == Approx(3.0f));

	SetTestAttribute(*unit, 20);
	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(0.0f));
	CHECK(unit->SumAttributeFieldRatios(sources) == Approx(0.0f));

	SetTestAttribute(*unit, 12);
	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(0.0f));
	CHECK(unit->SumAttributeFieldRatios(sources) == Approx(0.0f));
}

TEST_CASE("An attribute source without a neutral value counts every point", "[attribute_sources]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto unit = MakeUnit(project, timers);
	const auto sources = MakeSources<proto::AttributeRatioSource>(TestAttribute, 0.0f);

	SetTestAttribute(*unit, 26);
	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(13.0f));
	CHECK(unit->SumAttributeFieldRatios(sources) == Approx(13.0f));

	// A modifier value can be pushed below zero and then lowers the derived value.
	unit->SetModifierValue(GameUnitS::GetUnitModByStat(TestAttribute), unit_mod_type::TotalValue, -10.0f);
	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(-5.0f));
}

TEST_CASE("An attribute source naming an unknown attribute slot is ignored", "[attribute_sources]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto unit = MakeUnit(project, timers);
	const auto sources = MakeSources<proto::AttributeRatioSource>(10, 0.0f);

	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(0.0f));
	CHECK(unit->SumAttributeFieldRatios(sources) == Approx(0.0f));
}

TEST_CASE("Unit class attribute sources support a neutral value too", "[attribute_sources]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto unit = MakeUnit(project, timers);
	const auto sources = MakeSources<proto::UnitClassAttributeRatioSource>(TestAttribute, 20.0f);

	SetTestAttribute(*unit, 26);
	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(3.0f));
	CHECK(unit->SumAttributeFieldRatios(sources) == Approx(3.0f));
}
