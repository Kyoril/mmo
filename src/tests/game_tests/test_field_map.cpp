// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "memory_source.h"
#include "vector_sink.h"

#include <limits>
#include <set>
#include <vector>


class AssertException final : std::runtime_error
{
public:
	explicit AssertException(const std::string& _Message)
		: runtime_error(_Message)
	{
	}

	explicit AssertException(const char* _Message)
		: runtime_error(_Message)
	{
	}
};

#include <exception>

#define ASSERT(expr) if (!(expr)) throw AssertException(#expr);

// Include after ASSERT macro definition to prevent setting this macro
#include "game/field_map.h"
#include "game/field_map_takeover.h"
#include "game_server/objects/game_object_s.h"

using namespace mmo;


TEST_CASE("SerializeCompleteIsDeserializable", "[field_map]")
{
	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(3);
	fieldMap.SetFieldValue<uint32>(0, 1);
	fieldMap.SetFieldValue<float>(2, 3.0f);
	
	REQUIRE(fieldMap.GetFieldValue<uint32>(0) == 1);
	REQUIRE(fieldMap.GetFieldValue<uint32>(1) == 0);
	REQUIRE(fieldMap.GetFieldValue<float>(2) == 3.0f);

	std::vector<char> buffer;
	io::VectorSink sink { buffer };
	io::Writer writer { sink };
	fieldMap.SerializeComplete(writer);

	FieldMap<uint32> deserializedMap;
	deserializedMap.Initialize(3);
	
	REQUIRE(deserializedMap.GetFieldValue<uint32>(0) == 0);
	REQUIRE(deserializedMap.GetFieldValue<uint32>(1) == 0);
	REQUIRE(deserializedMap.GetFieldValue<float>(2) == 0.0f);

	io::MemorySource source { buffer };
	io::Reader reader { source };
	deserializedMap.DeserializeComplete(reader);

	CHECK(deserializedMap.GetFieldValue<uint32>(0) == 1);
	CHECK(deserializedMap.GetFieldValue<uint32>(1) == 0);
	CHECK(deserializedMap.GetFieldValue<float>(2) == 3.0f);
}

TEST_CASE("SerializeChangesOnlySerializesChangedFields", "[field_map]")
{
	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(3);
	fieldMap.SetFieldValue<float>(2, 3.0f);
	
	std::vector<char> buffer;
	io::VectorSink sink { buffer };
	io::Writer writer { sink };
	fieldMap.SerializeChanges(writer);
	writer.Sink().Flush();

	// One byte for change set bitmask, 4 bytes for float value
	CHECK(buffer.size() == 5);
	CHECK(buffer[0] == (uint8)(1 << 2));

	const float* changeValue = reinterpret_cast<float*>(&buffer[1]);
	CHECK(*changeValue == 3.0f);
}

TEST_CASE("DeserializeChangesSerializesExpectedFields", "[field_map]")
{
	std::vector<char> buffer;
	io::VectorSink sink { buffer };
	io::Writer writer { sink };
	writer << io::write<uint8>(1 << 2);
	writer << io::write<float>(3.0f);
	
	REQUIRE(buffer.size() == 5);

	io::MemorySource source { buffer };
	io::Reader reader { source };
	
	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(3);
	fieldMap.DeserializeChanges(reader);
	
	CHECK(fieldMap.GetFieldValue<uint32>(0) == 0);
	CHECK(fieldMap.GetFieldValue<uint32>(1) == 0);
	CHECK(fieldMap.GetFieldValue<float>(2) == 3.0f);
}

TEST_CASE("SetAndGet64BitUnsignedFieldValue", "[field_map]")
{
	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(2);

	const uint64 guid = 0xF1000000000012;
	fieldMap.SetFieldValue(0, guid);
	
	CHECK(fieldMap.GetFieldValue<uint64>(0) == guid);
}

TEST_CASE("PreventOverwriteOnSet", "[field_map]")
{
	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(1);

	const uint64 guid = 0xF1000000000012;
	CHECK_THROWS_AS(fieldMap.SetFieldValue(0, guid), AssertException);
}

TEST_CASE("CheckIndexBoundsOnSet", "[field_map]")
{
	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(1);

	const uint64 guid = 0xF1000000000012;
	CHECK_THROWS_AS(fieldMap.SetFieldValue(2, guid), AssertException);
}

TEST_CASE("CheckIndexBoundsOnGet", "[field_map]")
{
	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(1);

	uint64 guid = 0xF1000000000012;
	CHECK_THROWS_AS(fieldMap.GetFieldValue<uint32>(2), AssertException);
}

TEST_CASE("SetAndGet64BitSignedFieldValue", "[field_map]")
{
	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(2);

	const int64 guid = -5;
	fieldMap.SetFieldValue(0, guid);

	CHECK(fieldMap.GetFieldValue<int64>(0) == guid);
}

TEST_CASE("SetAndGet32BitUnsignedFieldValue", "[field_map]")
{
	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(1);

	const uint32 guid = 0x12345678;
	fieldMap.SetFieldValue(0, guid);

	CHECK(fieldMap.GetFieldValue<uint32>(0) == guid);
}

TEST_CASE("SetAndGet32BitSignedFieldValue", "[field_map]")
{
	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(1);

	const int32 guid = -5;
	fieldMap.SetFieldValue(0, guid);

	CHECK(fieldMap.GetFieldValue<int32>(0) == guid);
}

TEST_CASE("SetFieldsMarkFieldsAsChanged", "[field_map]")
{
	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(2);

	REQUIRE_FALSE(fieldMap.IsFieldMarkedAsChanged(0));
	REQUIRE_FALSE(fieldMap.IsFieldMarkedAsChanged(1));

	const uint64 guid = 0xF1000000000012;
	fieldMap.SetFieldValue(0, guid);

	CHECK(fieldMap.IsFieldMarkedAsChanged(0));
	CHECK(fieldMap.IsFieldMarkedAsChanged(1));
}

TEST_CASE("Taking over complete values marks exactly the fields that differ", "[field_map]")
{
	FieldMap<uint32> old;
	old.Initialize(4);
	old.SetFieldValue<uint32>(0, 1);
	old.SetFieldValue<uint32>(1, 2);
	old.SetFieldValue<uint32>(3, 4);

	FieldMap<uint32> values;
	values.Initialize(4);
	values.SetFieldValue<uint32>(0, 1);
	values.SetFieldValue<uint32>(1, 7);
	values.SetFieldValue<uint32>(2, 8);

	std::vector<char> buffer;
	io::VectorSink sink { buffer };
	io::Writer writer { sink };
	values.SerializeComplete(writer);

	SECTION("all values")
	{
		io::MemorySource source { buffer };
		io::Reader reader { source };
		REQUIRE(DeserializeCompleteAsChanges(old, reader));

		CHECK_FALSE(old.IsFieldMarkedAsChanged(0));
		CHECK(old.IsFieldMarkedAsChanged(1));
		CHECK(old.IsFieldMarkedAsChanged(2));
		CHECK(old.IsFieldMarkedAsChanged(3));
		CHECK(old.GetFieldValue<uint32>(0) == 1);
		CHECK(old.GetFieldValue<uint32>(1) == 7);
		CHECK(old.GetFieldValue<uint32>(2) == 8);
		CHECK(old.GetFieldValue<uint32>(3) == 0);
	}

	SECTION("too few values change nothing")
	{
		buffer.resize(6);
		io::MemorySource source { buffer };
		io::Reader reader { source };
		CHECK_FALSE(DeserializeCompleteAsChanges(old, reader));
		CHECK_FALSE(old.HasChanges());
		CHECK(old.GetFieldValue<uint32>(1) == 2);
	}
}

namespace
{
	std::vector<char> WriteChanges(const FieldMap<uint32>& fieldMap)
	{
		std::vector<char> buffer;
		io::VectorSink sink{ buffer };
		io::Writer writer{ sink };
		fieldMap.SerializeChanges(writer);
		writer.Sink().Flush();
		return buffer;
	}

	/// What SerializeChanges has to write: one bit per field, padded to whole bytes, then the changed values.
	std::vector<char> ExpectedChanges(const size_t fieldCount, const std::set<size_t>& changedFields, const uint32 value)
	{
		std::vector<char> bytes((fieldCount + 7) / 8, 0);
		for (const size_t field : changedFields)
		{
			bytes[field / 8] = static_cast<char>(bytes[field / 8] | (1 << (field % 8)));
		}

		for (size_t i = 0; i < changedFields.size(); ++i)
		{
			const char* raw = reinterpret_cast<const char*>(&value);
			bytes.insert(bytes.end(), raw, raw + sizeof(value));
		}
		return bytes;
	}
}

TEST_CASE("A field map costs no more memory than its fields need", "[field_map]")
{
	// Every item, creature and player has one. Change marks for all 65,536 possible fields took 8 KB each.
	CHECK(sizeof(FieldMap<uint32>) <= 64);
}

TEST_CASE("Changes are written the same for every field count", "[field_map]")
{
	const size_t fieldCount = GENERATE(1, 8, 63, 64, 65, 130);
	CAPTURE(fieldCount);

	const std::set<size_t> changed{ 0, fieldCount / 2, fieldCount - 1 };

	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(fieldCount);
	CHECK_FALSE(fieldMap.HasChanges());

	for (const size_t field : changed)
	{
		fieldMap.SetFieldValue<uint32>(static_cast<uint16>(field), 0xA1B2C3D4);
	}

	CHECK(fieldMap.HasChanges());
	CHECK(fieldMap.GetFirstChangedField() == 0);
	CHECK(fieldMap.GetLastChangedField() == static_cast<int32>(fieldCount - 1));

	std::vector<char> buffer = WriteChanges(fieldMap);
	CHECK(buffer == ExpectedChanges(fieldCount, changed, 0xA1B2C3D4));

	FieldMap<uint32> received;
	received.Initialize(fieldCount);
	io::MemorySource source{ buffer };
	io::Reader reader{ source };
	received.DeserializeChanges(reader);
	CHECK(reader);

	for (size_t i = 0; i < fieldCount; ++i)
	{
		CAPTURE(i);
		CHECK(received.IsFieldMarkedAsChanged(static_cast<uint16>(i)) == (changed.count(i) != 0));
		CHECK(received.GetFieldValue<uint32>(static_cast<uint16>(i)) == (changed.count(i) != 0 ? 0xA1B2C3D4 : 0u));
	}
}

TEST_CASE("Marking all fields writes all fields and nothing else", "[field_map]")
{
	const size_t fieldCount = GENERATE(1, 63, 64, 65);
	CAPTURE(fieldCount);

	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(fieldCount);
	fieldMap.MarkAllAsChanged();
	CHECK(fieldMap.HasChanges());

	std::set<size_t> all;
	for (size_t i = 0; i < fieldCount; ++i)
	{
		all.insert(i);
	}
	CHECK(WriteChanges(fieldMap) == ExpectedChanges(fieldCount, all, 0));

	fieldMap.MarkAllAsUnchanged();
	CHECK_FALSE(fieldMap.HasChanges());
	CHECK(fieldMap.GetFirstChangedField() == -1);
	CHECK(fieldMap.GetLastChangedField() == -1);
}

TEST_CASE("Marks beyond the last field are ignored", "[field_map]")
{
	const size_t fieldCount = GENERATE(3, 63, 64);
	CAPTURE(fieldCount);

	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(fieldCount);
	fieldMap.MarkAsChanged(static_cast<uint16>(fieldCount));
	fieldMap.MarkAsChanged(std::numeric_limits<uint16>::max());
	CHECK_FALSE(fieldMap.HasChanges());
	CHECK_FALSE(fieldMap.IsFieldMarkedAsChanged(static_cast<uint16>(fieldCount)));
	CHECK_FALSE(fieldMap.IsFieldMarkedAsChanged(std::numeric_limits<uint16>::max()));

	fieldMap.MarkAllAsChanged();
	CHECK_FALSE(fieldMap.IsFieldMarkedAsChanged(static_cast<uint16>(fieldCount)));
}

TEST_CASE("Padding bits of a received change mask change nothing", "[field_map]")
{
	// Three fields: bits 3 to 7 of the mask belong to no field and no value follows for them.
	std::vector<char> buffer{ static_cast<char>(0xF8) };

	FieldMap<uint32> fieldMap;
	fieldMap.Initialize(3);
	io::MemorySource source{ buffer };
	io::Reader reader{ source };
	fieldMap.DeserializeChanges(reader);

	CHECK(reader);
	CHECK_FALSE(fieldMap.HasChanges());
	CHECK(fieldMap.GetFirstChangedField() == -1);
}
