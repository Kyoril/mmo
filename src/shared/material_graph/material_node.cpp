// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "material_graph/material_node.h"

#include <unordered_set>

#include "material_graph/material_function_manager.h"
#include "material_graph/material_graph.h"
#include "binary_io/reader.h"
#include "binary_io/writer.h"
#include "assets/asset_registry.h"
#include "base/chunk_reader.h"
#include "base/chunk_writer.h"
#include "log/default_log_levels.h"

namespace mmo
{
	const uint32 ConstFloatNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 ScalarParameterNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 IfNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 ConstVectorNode::Color = PackNodeColor(0.88f, 0.88f, 0.29f, 0.25f);
	const uint32 VectorParameterNode::Color = PackNodeColor(0.88f, 0.88f, 0.29f, 0.25f);
	const uint32 GlobalScalarParameterNode::Color = PackNodeColor(0.29f, 0.66f, 0.88f, 0.25f);
	const uint32 GlobalVectorParameterNode::Color = PackNodeColor(0.29f, 0.66f, 0.88f, 0.25f);
	const uint32 MaterialNode::Color = PackNodeColor(114.0f / 255.0f, 92.0f / 255.0f, 71.0f / 255.0f, 0.50f);
	const uint32 TextureNode::Color = PackNodeColor(0.29f, 0.29f, 0.88f, 0.25f);
	const uint32 TextureParameterNode::Color = PackNodeColor(0.29f, 0.29f, 0.88f, 0.25f);
	const uint32 TextureCoordNode::Color = PackNodeColor(0.88f, 0.0f, 0.0f, 0.25f);
	const uint32 MaterialFunctionOutputNode::Color = PackNodeColor(0.29f, 0.29f, 0.88f, 0.25f);
	const uint32 MaterialFunctionNode::Color = PackNodeColor(0.29f, 0.29f, 0.88f, 0.25f);
	const uint32 MaterialFunctionInputNode::Color = PackNodeColor(0.88f, 0.0f, 0.0f, 0.25f);
	const uint32 SineNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 CosineNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 TangentNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 ArcTangent2Node::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 FracNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 LengthNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 ArcCosineNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 ArcSineNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 ArcTangentNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 TimeNode::Color = PackNodeColor(0.88f, 0.0f, 0.0f, 0.25f);
	const uint32 RotatorNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 FresnelNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);

	Pin::Pin(GraphNode* node, const PinType type, const std::string_view name)
		: m_id(node ? node->GetMaterial()->MakePinId(this) : 0)
        , m_node(node)
        , m_type(type)
        , m_name(name)
	{
	}

	Pin::~Pin()
	{
		if (m_node)
		{
			m_node->GetMaterial()->ForgetPin(this);
		}
	}

	io::Writer& Pin::Serialize(io::Writer& writer)
	{
		writer
			<< io::write<uint32>(m_id)
			// An output only remembers the last input linked to it, so for hashing only the inputs describe connectivity
			<< io::write<uint32>(m_link && !(!IsInput() && m_node && m_node->GetMaterial()->IsLayoutFreeSerialization()) ? m_link->GetId() : 0);

		return writer;
	}

	io::Reader& Pin::Deserialize(io::Reader& reader, IMaterialGraphLoadContext& context)
	{
		uint32 id, link;
		if (!(reader
			>> io::read<uint32>(id)
			>> io::read<uint32>(link)))
		{
			ELOG("Unable to deserialize pin");
			return reader;
		}

		m_id = id;
		if (link != 0)
		{
			context.AddPostLoadAction([this, link]()
			{
				// Only re-establish links from the input side. Each input pin stores its single
				// source, so the input pins fully describe the graph's connectivity - including an
				// output that fans out to several inputs. Restoring links from output pins as well is
				// not just redundant: an output only remembers the *last* input it was linked to, so
				// LinkTo()'s unlink-on-relink would tear down the other inputs sharing that output
				// while post-load actions run, intermittently dropping connections depending on the
				// order in which the nodes happened to be saved.
				if (!IsInput())
				{
					return true;
				}

				const auto pin = m_node->GetMaterial()->FindPin(link);
				if (!pin)
				{
					WLOG("Unable to find target pin for pin " << m_id);
				}
				else
				{
					if (!LinkTo(*pin))
					{
						WLOG("Unable to link pin " << m_id << " to target pin " << link);
					}
				}

				return true;
			});
		}

		return reader;
	}

	LinkQueryResult Pin::CanLinkTo(const Pin& pin) const
	{
        auto result = m_node->AcceptLink(*this, pin);
	    if (!result)
	    {
	    	return result;
        }

	    auto result2 = pin.m_node->AcceptLink(*this, pin);
	    if (!result2)
	    {
	    	return result2;
        }

	    if (result.GetReason().empty())
        {
	    	return result2;
        }

	    return result;
	}

	bool Pin::LinkTo(const Pin& pin)
	{
        if (!CanLinkTo(pin))
        {
        	return false;
        }

	    if (m_link)
	    {
		    Unlink();
	    }

	    m_link = &pin;
		pin.m_link = this;

	    m_node->WasLinked(*this, pin);
	    pin.m_node->WasLinked(*this, pin);

	    return true;
    }

	void Pin::Unlink()
	{
        if (!m_link)
        {
	        return;   
        }

	    const auto link = m_link;
	    m_link = nullptr;
		link->m_link = nullptr;

	    m_node->WasUnlinked(*this, *link);
	    link->m_node->WasUnlinked(*this, *link);
	}

	bool Pin::IsInput() const
	{
        for (const auto pin : m_node->GetInputPins())
        {
	        if (pin->m_id == m_id)
	            return true;
        }

	    return false;
	}

	bool Pin::IsOutput() const
	{
        for (const auto pin : m_node->GetOutputPins())
        {
	        if (pin->m_id == m_id)
	            return true;
        }

	    return false;
	}
	
	io::Writer& BoolProperty::Serialize(io::Writer& writer)
	{
		return writer << io::write<uint8>(*GetValueAs<bool>());
	}

	io::Reader& BoolProperty::Deserialize(io::Reader& reader)
	{
		bool value;
		if (!(reader >> io::read<uint8>(value)))
		{
			ELOG("Unable to read value of bool property " << m_name);
			return reader;
		}

		SetValue(value);
		return reader;
	}

	io::Writer& FloatProperty::Serialize(io::Writer& writer)
	{
		return writer << io::write<float>(*GetValueAs<float>());
	}

	io::Reader& FloatProperty::Deserialize(io::Reader& reader)
	{
		float value;
		if (!(reader >> io::read<float>(value)))
		{
			ELOG("Unable to read value of float property " << m_name);
			return reader;
		}

		SetValue(value);
		return reader;
	}

	io::Writer& ColorProperty::Serialize(io::Writer& writer)
	{
		const Color* value = GetValueAs<Color>();

		return writer
			<< io::write<float>(value->GetRed())
			<< io::write<float>(value->GetGreen())
			<< io::write<float>(value->GetBlue())
			<< io::write<float>(value->GetAlpha());
	}

	io::Reader& ColorProperty::Deserialize(io::Reader& reader)
	{
		float r, g, b, a;
		if (!(reader 
			>> io::read<float>(r)
			>> io::read<float>(g)
			>> io::read<float>(b)
			>> io::read<float>(a)))
		{
			ELOG("Unable to read value of color property " << m_name);
			return reader;
		}

		SetValue(Color(r, g, b, a));
		return reader;
	}

	io::Writer& IntProperty::Serialize(io::Writer& writer)
	{
		return writer << io::write<int32>(*GetValueAs<int32>());
	}

	io::Reader& IntProperty::Deserialize(io::Reader& reader)
	{
		int32 value;
		if (!(reader >> io::read<int32>(value)))
		{
			ELOG("Unable to read value of int property " << m_name);
			return reader;
		}

		SetValue(value);
		return reader;
	}

	io::Writer& StringProperty::Serialize(io::Writer& writer)
	{
		return writer << io::write_dynamic_range<uint32>(*GetValueAs<String>());
	}

	io::Reader& StringProperty::Deserialize(io::Reader& reader)
	{
		String value;
		if (!(reader >> io::read_container<uint32>(value)))
		{
			ELOG("Unable to read value of string property " << m_name);
			return reader;
		}

		SetValue(value);
		return reader;
	}

	io::Writer& AssetPathProperty::Serialize(io::Writer& writer)
	{
		return writer << io::write_dynamic_range<uint16>(
			String(GetValueAs<AssetPathValue>()->GetPath()));
	}

	io::Reader& AssetPathProperty::Deserialize(io::Reader& reader)
	{
		String path;
		if (!(reader >> io::read_container<uint16>(path)))
		{
			ELOG("Unable to read value of string property " << m_name);
			return reader;
		}

		const auto* value = GetValueAs<AssetPathValue>();
		SetValue(AssetPathValue(path, value->GetFilter()));

		return reader;
	}

	GraphNode::GraphNode(MaterialGraph& graph)
		: m_id(graph.MakeNodeId(this))
		, m_material(&graph)
	{
	}

	io::Writer& GraphNode::Serialize(io::Writer& writer)
	{
		writer
			<< io::write<uint32>(m_id);

		// Layout-free serialization (content hashing) leaves the bounds out entirely.
		if (!(m_material && m_material->IsLayoutFreeSerialization()))
		{
			// The node bounds are read live from the layout store (the node editor) rather than from any saved
			// snapshot: a snapshot is not updated when the user drags a node around or when a node is created at
			// runtime, which made nodes jump to strange positions after reloading a material.
			float posX = 0.0f, posY = 0.0f, sizeX = 0.0f, sizeY = 0.0f;
			if (const INodeLayoutStore* layoutStore = m_material ? m_material->GetLayoutStore() : nullptr)
			{
				// The store reports no bounds when the node was never displayed. We keep (0, 0) then.
				if (!layoutStore->GetNodeBounds(m_id, posX, posY, sizeX, sizeY))
				{
					posX = posY = sizeX = sizeY = 0.0f;
					DLOG("Node " << m_id << " has no editor position yet, empty state will be saved");
				}
			}
			else
			{
				DLOG("No layout store given, node state won't be saved");
			}

			writer
				<< io::write<float>(posX)
				<< io::write<float>(posY)
				<< io::write<float>(sizeX)
				<< io::write<float>(sizeY);
		}

		writer
			<< io::write<uint8>(GetInputPins().size());
		for(const auto& pin : GetInputPins())
		{
			pin->Serialize(writer);
		}

		writer
			<< io::write<uint8>(GetOutputPins().size());
		for(const auto& pin : GetOutputPins())
		{
			pin->Serialize(writer);
		}
		
		const auto serializedProperties = GetSerializedProperties();
		writer
			<< io::write<uint8>(serializedProperties.size());
		for(const auto& prop : serializedProperties)
		{
			prop->Serialize(writer);
		}

		return writer;
	}

	io::Reader& GraphNode::Deserialize(io::Reader& reader, IMaterialGraphLoadContext& context)
	{
		uint8 numInputPins, numOutputPins, numProperties;
		float positionX, positionY, sizeX, sizeY;
		if (!(reader 
			>> io::read<uint32>(m_id)
			>> io::read<float>(positionX)
			>> io::read<float>(positionY)
			>> io::read<float>(sizeX)
			>> io::read<float>(sizeY)
			>> io::read<uint8>(numInputPins)))
		{
			ELOG("Unable to deserialize " << GetTypeInfo().displayName << " node");
			return reader;
		}

		if (INodeLayoutStore* layoutStore = m_material ? m_material->GetLayoutStore() : nullptr)
		{
			layoutStore->SetNodeBounds(m_id, positionX, positionY, sizeX, sizeY);
		}
		else
		{
			DLOG("No layout store given, node state won't be restored");
		}

		const uint32 actualInputCount = static_cast<uint32>(GetInputPins().size());
		for (uint32 i = 0; i < actualInputCount && i < numInputPins; ++i)
		{
			if (!(GetInputPins()[i]->Deserialize(reader, context)))
			{
				return reader;
			}
		}

		// Skip saved pins that no longer exist (numSaved > numActual)
		for (uint32 i = actualInputCount; i < numInputPins; ++i)
		{
			uint32 dummy;
			if (!(reader >> io::read<uint32>(dummy) >> io::read<uint32>(dummy)))
			{
				return reader;
			}
		}

		if (!(reader >> io::read<uint8>(numOutputPins)))
		{
			return reader;
		}

		const uint32 actualOutputCount = static_cast<uint32>(GetOutputPins().size());
		for (uint32 i = 0; i < actualOutputCount && i < numOutputPins; ++i)
		{
			if (!(GetOutputPins()[i]->Deserialize(reader, context)))
			{
				return reader;
			}
		}

		// Skip saved pins that no longer exist (numSaved > numActual)
		for (uint32 i = actualOutputCount; i < numOutputPins; ++i)
		{
			uint32 dummy;
			if (!(reader >> io::read<uint32>(dummy) >> io::read<uint32>(dummy)))
			{
				return reader;
			}
		}

		// Collect all saved pin IDs so we can detect temp-ID conflicts on extra actual pins.
		// This happens when a function gains new pins after a file was saved: the new pins get
		// temp IDs that can collide with saved IDs of other pins on the same node.
		{
			std::unordered_set<uint32> savedIds;
			for (uint32 i = 0; i < actualInputCount && i < numInputPins; ++i)
			{
				savedIds.insert(GetInputPins()[i]->GetId());
			}
			for (uint32 i = 0; i < actualOutputCount && i < numOutputPins; ++i)
			{
				savedIds.insert(GetOutputPins()[i]->GetId());
			}

			for (uint32 i = numInputPins; i < actualInputCount; ++i)
			{
				auto* pin = GetInputPins()[i];
				if (savedIds.count(pin->GetId()))
				{
					pin->SetId(m_material->GenerateId());
				}
			}

			for (uint32 i = numOutputPins; i < actualOutputCount; ++i)
			{
				auto* pin = GetOutputPins()[i];
				if (savedIds.count(pin->GetId()))
				{
					pin->SetId(m_material->GenerateId());
				}
			}
		}

		if (!(reader >> io::read<uint8>(numProperties)))
		{
			return reader;
		}

		const auto serializedProperties = GetSerializedProperties();
		for (uint32 i = 0; i < serializedProperties.size() && i < numProperties; ++i)
		{
			if (!(serializedProperties[i]->Deserialize(reader)))
			{
				return reader;
			}
		}

		return reader;
	}

	std::unique_ptr<Pin> GraphNode::CreatePin(const PinType pinType, std::string_view name)
	{
        switch (pinType)
	    {
	        case PinType::Material: return make_unique<MaterialPin>(this, name);
	    }

	    return nullptr;
	}

	std::string_view GraphNode::GetName() const
	{
		return GetTypeInfo().displayName;
	}

	LinkQueryResult GraphNode::AcceptLink(const Pin& receiver, const Pin& provider) const
	{
        if (receiver.GetNode() == provider.GetNode())
	        return { false, "Pins of same node cannot be connected"};
        
	    if (receiver.IsInput() && provider.IsInput())
	        return { false, "Input pins cannot be linked together"};

	    if (receiver.IsOutput() && provider.IsOutput())
	        return { false, "Output pins cannot be linked together"};
        
	    if (provider.GetValueType() != receiver.GetValueType())
	        return { false, "Incompatible types"};

	    return {true};
	}

	std::optional<uint32> GraphNode::GetPinIndex(const Pin& pin)
	{
		uint32 index = 0;

		for (const auto& inputPin : GetInputPins())
		{
			if (inputPin == &pin)
			{
				return index;
			}
		}

		index = 0;

		for (const auto& outputPin : GetOutputPins())
		{
			if (outputPin == &pin)
			{
				return index;
			}
		}

		return {};
	}

	std::span<Pin*> MaterialNode::GetInputPins()
	{
		return m_surfaceInputPins;
	}

	ExpressionIndex MaterialNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		compiler.SetLit(m_lit);
		compiler.SetTranslucent(m_translucent);
		compiler.SetMasked(m_masked);
		compiler.SetDepthWriteEnabled(m_depthWrite);
		compiler.SetDepthTestEnabled(m_depthTest);
		compiler.SetTwoSided(m_isTwoSided);
		compiler.SetIsUserInterface(m_userInterface);
		compiler.SetVertexWaves(m_vertexWaves, VertexWaveSettings{ m_waveHeight, m_waveLength, m_waveSpeed, m_waveDirection });

		if (m_baseColor.IsLinked())
		{
			const ExpressionIndex baseColorExpression = m_baseColor.GetLink()->GetNode()->Compile(compiler, m_baseColor.GetLink());
			compiler.SetBaseColorExpression(baseColorExpression);
		}

		if (m_emissive.IsLinked())
		{
			const ExpressionIndex emissiveExpression = m_emissive.GetLink()->GetNode()->Compile(compiler, m_emissive.GetLink());
			compiler.SetEmissiveExpression(emissiveExpression);
		}

		if (m_normal.IsLinked())
		{
			const ExpressionIndex normalExpression = m_normal.GetLink()->GetNode()->Compile(compiler, m_normal.GetLink());
			compiler.SetNormalExpression(normalExpression);
		}

		if (m_specular.IsLinked())
		{
			const ExpressionIndex specularExpression = m_specular.GetLink()->GetNode()->Compile(compiler, m_specular.GetLink());
			compiler.SetSpecularExpression(specularExpression);
		}

		if (m_roughness.IsLinked())
		{
			const ExpressionIndex roughnessExpression = m_roughness.GetLink()->GetNode()->Compile(compiler, m_roughness.GetLink());
			compiler.SetRoughnessExpression(roughnessExpression);
		}

		if (m_metallic.IsLinked())
		{
			const ExpressionIndex metallicExpression = m_metallic.GetLink()->GetNode()->Compile(compiler, m_metallic.GetLink());
			compiler.SetMetallicExpression(metallicExpression);
		}

		if (m_opacity.IsLinked())
		{
			const ExpressionIndex opacityExpression = m_opacity.GetLink()->GetNode()->Compile(compiler, m_opacity.GetLink());
			compiler.SetOpacityExpression(opacityExpression);
		}

		return IndexNone;
	}

	std::span<PropertyBase*> MaterialNode::GetProperties()
	{
		if (m_userInterface)
		{
			return m_userInterfaceProperties;
		}

		return m_surfaceProperties;
	}

	ExpressionIndex ConstFloatNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddExpression(std::to_string(m_value), ExpressionType::Float_1);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex SineNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			const ExpressionIndex inputExpression = m_inputPin.GetLink()->GetNode()->Compile(compiler, m_inputPin.GetLink());
			if (inputExpression == IndexNone)
			{
				ELOG("Missing input for sine node!");
				return IndexNone;
			}

			m_compiledExpressionId = compiler.AddExpression("sin(expr_" + std::to_string(inputExpression) + ")", compiler.GetExpressionType(inputExpression));
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex CosineNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			const ExpressionIndex inputExpression = m_inputPin.GetLink()->GetNode()->Compile(compiler, m_inputPin.GetLink());
			if (inputExpression == IndexNone)
			{
				ELOG("Missing input for cosine node!");
				return IndexNone;
			}

			m_compiledExpressionId = compiler.AddExpression("cos(expr_" + std::to_string(inputExpression) + ")", compiler.GetExpressionType(inputExpression));
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex ArcCosineNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			const ExpressionIndex inputExpression = m_inputPin.GetLink()->GetNode()->Compile(compiler, m_inputPin.GetLink());
			if (inputExpression == IndexNone)
			{
				ELOG("Missing input for arc cosine node!");
				return IndexNone;
			}

			m_compiledExpressionId = compiler.AddExpression("acos(expr_" + std::to_string(inputExpression) + ")", compiler.GetExpressionType(inputExpression));
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex ArcSineNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			const ExpressionIndex inputExpression = m_inputPin.GetLink()->GetNode()->Compile(compiler, m_inputPin.GetLink());
			if (inputExpression == IndexNone)
			{
				ELOG("Missing input for arc sine node!");
				return IndexNone;
			}

			m_compiledExpressionId = compiler.AddExpression("asin(expr_" + std::to_string(inputExpression) + ")", compiler.GetExpressionType(inputExpression));
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex ArcTangentNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			const ExpressionIndex inputExpression = m_inputPin.GetLink()->GetNode()->Compile(compiler, m_inputPin.GetLink());
			if (inputExpression == IndexNone)
			{
				ELOG("Missing input for arc tangent node!");
				return IndexNone;
			}

			m_compiledExpressionId = compiler.AddExpression("atan(expr_" + std::to_string(inputExpression) + ")", compiler.GetExpressionType(inputExpression));
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex LengthNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			const ExpressionIndex inputExpression = m_inputPin.GetLink()->GetNode()->Compile(compiler, m_inputPin.GetLink());
			if (inputExpression == IndexNone)
			{
				ELOG("Missing input for cosine node!");
				return IndexNone;
			}

			m_compiledExpressionId = compiler.AddExpression("length(expr_" + std::to_string(inputExpression) + ")", compiler.GetExpressionType(inputExpression));
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex TangentNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			const ExpressionIndex inputExpression = m_inputPin.GetLink()->GetNode()->Compile(compiler, m_inputPin.GetLink());
			if (inputExpression == IndexNone)
			{
				ELOG("Missing input for tangent node!");
				return IndexNone;
			}

			m_compiledExpressionId = compiler.AddExpression("tan(expr_" + std::to_string(inputExpression) + ")", compiler.GetExpressionType(inputExpression));
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex ArcTangent2Node::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			const ExpressionIndex xExpression = m_xPin.GetLink()->GetNode()->Compile(compiler, m_xPin.GetLink());
			if (xExpression == IndexNone)
			{
				ELOG("Missing input x for arctan2 node!");
				return IndexNone;
			}

			const ExpressionIndex yExpression = m_yPin.GetLink()->GetNode()->Compile(compiler, m_yPin.GetLink());
			if (yExpression == IndexNone)
			{
				ELOG("Missing input y for arctan2 node!");
				return IndexNone;
			}

			if (compiler.GetExpressionType(xExpression) != compiler.GetExpressionType(yExpression))
			{
				ELOG("Input x and y for arctan2 node must be the same!");
				return IndexNone;
			}

			m_compiledExpressionId = compiler.AddExpression("atan2(expr_" + std::to_string(yExpression) + ", expr_" + std::to_string(xExpression) + ")", compiler.GetExpressionType(xExpression));
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex FracNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			const ExpressionIndex inputExpression = m_inputPin.GetLink()->GetNode()->Compile(compiler, m_inputPin.GetLink());
			if (inputExpression == IndexNone)
			{
				ELOG("Missing input for frac node!");
				return IndexNone;
			}

			m_compiledExpressionId = compiler.AddExpression("frac(expr_" + std::to_string(inputExpression) + ")", compiler.GetExpressionType(inputExpression));
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex ScalarParameterNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddScalarParameterExpression(m_name, m_value);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex IfNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			std::ostringstream strm;

			if (!m_aPin.IsLinked())
			{
				ELOG("'if' node requires expression for input 'A'!");
				return IndexNone;
			}

			if (!m_bPin.IsLinked())
			{
				ELOG("'if' node requires expression for input 'B'!");
				return IndexNone;
			}

			const ExpressionIndex aExpression = m_aPin.GetLink()->GetNode()->Compile(compiler, m_aPin.GetLink());
			const ExpressionIndex bExpression = m_bPin.GetLink()->GetNode()->Compile(compiler, m_bPin.GetLink());

			const auto aType = compiler.GetExpressionType(aExpression);
			const auto bType = compiler.GetExpressionType(bExpression);
			const uint32 aSize = GetExpressionTypeComponentCount(aType);
			const uint32 bSize = GetExpressionTypeComponentCount(bType);

			if (aSize != bSize)
			{
				WLOG("input size of A and B does not equal!");
			}

			if (m_equalsPin.IsLinked())
			{
				const ExpressionIndex greaterExpression = m_greaterPin.GetLink()->GetNode()->Compile(compiler, m_greaterPin.GetLink());
				const ExpressionIndex lessExpression = m_lessPin.GetLink()->GetNode()->Compile(compiler, m_lessPin.GetLink());
				const ExpressionIndex equalExpression = m_equalsPin.GetLink()->GetNode()->Compile(compiler, m_equalsPin.GetLink());

				strm << "select((abs(expr_" << aExpression << " - expr_" << bExpression << ") > " << m_threshold << "), select((expr_" << aExpression << " >= expr_" << bExpression << "), expr_" << greaterExpression << ", expr_" << lessExpression << "), expr_" << equalExpression << ")";
			}
			else
			{
				const ExpressionIndex greaterExpression = m_greaterPin.GetLink()->GetNode()->Compile(compiler, m_greaterPin.GetLink());
				const ExpressionIndex lessExpression = m_lessPin.GetLink()->GetNode()->Compile(compiler, m_lessPin.GetLink());
				strm << "select((expr_" << aExpression << " >= expr_" << bExpression << "), expr_" << greaterExpression << ", expr_" << lessExpression << ")";
			}

			m_compiledExpressionId = compiler.AddExpression(strm.str(), aSize < bSize ? aType : bType);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex ConstVectorNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			std::ostringstream strm;
			strm << "float4(";
			strm << m_value.GetRed() << ", " << m_value.GetGreen() << ", " << m_value.GetBlue() << ", " << m_value.GetAlpha();
			strm << ")";
			strm.flush();

			m_compiledExpressionId = compiler.AddExpression(strm.str(), ExpressionType::Float_4);
		}

		// The ARGB pin (and the implicit default when no specific pin is requested) yields the whole
		// float4. Every other pin masks the value down to the referenced channels, so downstream nodes
		// receive a float3/float1 instead of the raw float4 (which would otherwise fail to compile).
		if (outputPin && outputPin != &m_argb)
		{
			if (outputPin == &m_a)
			{
				return compiler.AddMask(m_compiledExpressionId, false, false, false, true);
			}
			if (outputPin == &m_r)
			{
				return compiler.AddMask(m_compiledExpressionId, true, false, false, false);
			}
			if (outputPin == &m_g)
			{
				return compiler.AddMask(m_compiledExpressionId, false, true, false, false);
			}
			if (outputPin == &m_b)
			{
				return compiler.AddMask(m_compiledExpressionId, false, false, true, false);
			}
			if (outputPin == &m_rgb)
			{
				return compiler.AddMask(m_compiledExpressionId, true, true, true, false);
			}
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex VectorParameterNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddVectorParameterExpression(m_name, Vector4(m_value.GetRed(), m_value.GetGreen(), m_value.GetBlue(), m_value.GetAlpha()));
		}

		if (outputPin && outputPin != &m_argb)
		{
			if (outputPin == &m_a)
			{
				return compiler.AddMask(m_compiledExpressionId, false, false, false, true);
			}
			if (outputPin == &m_r)
			{
				return compiler.AddMask(m_compiledExpressionId, true, false, false, false);
			}
			if (outputPin == &m_g)
			{
				return compiler.AddMask(m_compiledExpressionId, false, true, false, false);
			}
			if (outputPin == &m_b)
			{
				return compiler.AddMask(m_compiledExpressionId, false, false, true, false);
			}
			if (outputPin == &m_rgb)
			{
				return compiler.AddMask(m_compiledExpressionId, true, true, true, false);
			}
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex GlobalScalarParameterNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_name.empty())
		{
			ELOG("Global Scalar Parameter node has no parameter name set!");
			return IndexNone;
		}

		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddGlobalScalarParameterExpression(m_name);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex GlobalVectorParameterNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_name.empty())
		{
			ELOG("Global Vector Parameter node has no parameter name set!");
			return IndexNone;
		}

		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddGlobalVectorParameterExpression(m_name);
		}

		if (outputPin && outputPin != &m_argb)
		{
			if (outputPin == &m_a)
			{
				return compiler.AddMask(m_compiledExpressionId, false, false, false, true);
			}
			if (outputPin == &m_r)
			{
				return compiler.AddMask(m_compiledExpressionId, true, false, false, false);
			}
			if (outputPin == &m_g)
			{
				return compiler.AddMask(m_compiledExpressionId, false, true, false, false);
			}
			if (outputPin == &m_b)
			{
				return compiler.AddMask(m_compiledExpressionId, false, false, true, false);
			}
			if (outputPin == &m_rgb)
			{
				return compiler.AddMask(m_compiledExpressionId, true, true, true, false);
			}
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex NamedVariableSetNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			if (!m_input.IsLinked())
			{
				ELOG("Set Variable node '" << m_variableName << "' has no input value connected!");
				return IndexNone;
			}

			m_compiledExpressionId = m_input.GetLink()->GetNode()->Compile(compiler, m_input.GetLink());
		}

		return m_compiledExpressionId;
	}

	NamedVariableSetNode* NamedVariableGetNode::FindDeclaration() const
	{
		if (m_variableName.empty() || !m_material)
		{
			return nullptr;
		}

		const uint32 setTypeId = NamedVariableSetNode::GetStaticTypeInfo().id;
		for (GraphNode* node : m_material->GetNodes())
		{
			if (node->GetTypeInfo().id != setTypeId)
			{
				continue;
			}

			auto* setNode = static_cast<NamedVariableSetNode*>(node);
			if (setNode->GetVariableName() == m_variableName)
			{
				return setNode;
			}
		}

		return nullptr;
	}

	uint32 NamedVariableGetNode::GetColor()
	{
		if (NamedVariableSetNode* declaration = FindDeclaration())
		{
			return declaration->GetColor();
		}

		// Unresolved reference: neutral grey so the broken link is visually obvious.
		return 0xFF808080u;
	}

	ExpressionIndex NamedVariableGetNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			NamedVariableSetNode* declaration = FindDeclaration();
			if (!declaration)
			{
				ELOG("Get Variable node references unknown variable '" << m_variableName << "'!");
				return IndexNone;
			}

			m_compiledExpressionId = declaration->Compile(compiler, nullptr);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex AddNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex firstExpression = IndexNone;
			if (m_input1.IsLinked())
			{
				firstExpression = m_input1.GetLink()->GetNode()->Compile(compiler, m_input1.GetLink());
			}
			else
			{
				firstExpression = compiler.AddExpression(std::to_string(m_values[0]), ExpressionType::Float_1);
			}

			ExpressionIndex secondExpression = IndexNone;
			if (m_input2.IsLinked())
			{
				secondExpression = m_input2.GetLink()->GetNode()->Compile(compiler, m_input2.GetLink());
			}
			else
			{
				secondExpression = compiler.AddExpression(std::to_string(m_values[1]), ExpressionType::Float_1);
			}

			m_compiledExpressionId = compiler.AddAddition(firstExpression, secondExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex MultiplyNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex firstExpression = IndexNone;
			if (m_input1.IsLinked())
			{
				firstExpression = m_input1.GetLink()->GetNode()->Compile(compiler, m_input1.GetLink());
			}
			else
			{
				firstExpression = compiler.AddExpression(std::to_string(m_values[0]), ExpressionType::Float_1);
			}

			ExpressionIndex secondExpression = IndexNone;
			if (m_input2.IsLinked())
			{
				secondExpression = m_input2.GetLink()->GetNode()->Compile(compiler, m_input2.GetLink());
			}
			else
			{
				secondExpression = compiler.AddExpression(std::to_string(m_values[1]), ExpressionType::Float_1);
			}

			m_compiledExpressionId = compiler.AddMultiply(firstExpression, secondExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex MaxNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex firstExpression = IndexNone;
			if (m_input1.IsLinked())
			{
				firstExpression = m_input1.GetLink()->GetNode()->Compile(compiler, m_input1.GetLink());
			}
			else
			{
				firstExpression = compiler.AddExpression(std::to_string(m_values[0]), ExpressionType::Float_1);
			}

			ExpressionIndex secondExpression = IndexNone;
			if (m_input2.IsLinked())
			{
				secondExpression = m_input2.GetLink()->GetNode()->Compile(compiler, m_input2.GetLink());
			}
			else
			{
				secondExpression = compiler.AddExpression(std::to_string(m_values[1]), ExpressionType::Float_1);
			}

			m_compiledExpressionId = compiler.AddMax(firstExpression, secondExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex MinNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex firstExpression = IndexNone;
			if (m_input1.IsLinked())
			{
				firstExpression = m_input1.GetLink()->GetNode()->Compile(compiler, m_input1.GetLink());
			}
			else
			{
				firstExpression = compiler.AddExpression(std::to_string(m_values[0]), ExpressionType::Float_1);
			}

			ExpressionIndex secondExpression = IndexNone;
			if (m_input2.IsLinked())
			{
				secondExpression = m_input2.GetLink()->GetNode()->Compile(compiler, m_input2.GetLink());
			}
			else
			{
				secondExpression = compiler.AddExpression(std::to_string(m_values[1]), ExpressionType::Float_1);
			}

			m_compiledExpressionId = compiler.AddMin(firstExpression, secondExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex MaskNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex inputExpression = IndexNone;
			if (!m_input.IsLinked())
			{
				ELOG("Missing input expression!");
				return IndexNone;
			}

			inputExpression = m_input.GetLink()->GetNode()->Compile(compiler, m_input.GetLink());
			
			m_compiledExpressionId = compiler.AddMask(inputExpression, m_channels[0], m_channels[1], m_channels[2], m_channels[3]);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex DotNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex firstExpression = IndexNone;
			if (!m_input1.IsLinked())
			{
				ELOG("Missing A expression!");
				return IndexNone;
			}

			ExpressionIndex secondExpression = IndexNone;
			if (!m_input2.IsLinked())
			{
				ELOG("Missing B expression!");
				return IndexNone;
			}
			
			firstExpression = m_input1.GetLink()->GetNode()->Compile(compiler, m_input1.GetLink());
			secondExpression = m_input2.GetLink()->GetNode()->Compile(compiler, m_input2.GetLink());
			
			m_compiledExpressionId = compiler.AddDot(firstExpression, secondExpression);
		}
		
		return m_compiledExpressionId;
	}

	ExpressionIndex OneMinusNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex inputExpression = IndexNone;
			if (!m_input.IsLinked())
			{
				ELOG("Missing input expression!");
				return IndexNone;
			}
			
			inputExpression = m_input.GetLink()->GetNode()->Compile(compiler, m_input.GetLink());
			
			m_compiledExpressionId = compiler.AddOneMinus(inputExpression);
		}
		
		return m_compiledExpressionId;
	}

	ExpressionIndex ClampNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex valueExpression = IndexNone;
			if (!m_input.IsLinked())
			{
				ELOG("Missing base value expression for clamp");
				return IndexNone;
			}
			
			valueExpression = m_input.GetLink()->GetNode()->Compile(compiler, m_input.GetLink());

			ExpressionIndex minExpression = IndexNone;
			if (m_input1.IsLinked())
			{
				minExpression = m_input1.GetLink()->GetNode()->Compile(compiler, m_input1.GetLink());
			}
			else
			{
				minExpression = compiler.AddExpression(std::to_string(m_values[0]), ExpressionType::Float_1);
			}

			ExpressionIndex maxExpression = IndexNone;
			if (m_input2.IsLinked())
			{
				maxExpression = m_input2.GetLink()->GetNode()->Compile(compiler, m_input2.GetLink());
			}
			else
			{
				maxExpression = compiler.AddExpression(std::to_string(m_values[1]), ExpressionType::Float_1);
			}

			m_compiledExpressionId = compiler.AddClamp(valueExpression, minExpression, maxExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex PowerNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex baseExpression = IndexNone;
			if (!m_input1.IsLinked())
			{
				ELOG("Missing base expression");
				return IndexNone;
			}

			baseExpression = m_input1.GetLink()->GetNode()->Compile(compiler, m_input1.GetLink());
			
			ExpressionIndex exponentExpression = IndexNone;
			if (m_input2.IsLinked())
			{
				exponentExpression = m_input2.GetLink()->GetNode()->Compile(compiler, m_input2.GetLink());
			}
			else
			{
				exponentExpression = compiler.AddExpression(std::to_string(m_exponent), ExpressionType::Float_1);
			}

			m_compiledExpressionId = compiler.AddPower(baseExpression, exponentExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex LerpNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex firstExpression = IndexNone;
			if (m_input1.IsLinked())
			{
				firstExpression = m_input1.GetLink()->GetNode()->Compile(compiler, m_input1.GetLink());
			}
			else
			{
				firstExpression = compiler.AddExpression(std::to_string(m_values[0]), ExpressionType::Float_1);
			}

			ExpressionIndex secondExpression = IndexNone;
			if (m_input2.IsLinked())
			{
				secondExpression = m_input2.GetLink()->GetNode()->Compile(compiler, m_input2.GetLink());
			}
			else
			{
				secondExpression = compiler.AddExpression(std::to_string(m_values[1]), ExpressionType::Float_1);
			}

			ExpressionIndex alphaExpression = IndexNone;
			if (m_input3.IsLinked())
			{
				alphaExpression = m_input3.GetLink()->GetNode()->Compile(compiler, m_input3.GetLink());
			}
			else
			{
				alphaExpression = compiler.AddExpression(std::to_string(m_values[2]), ExpressionType::Float_1);
			}

			m_compiledExpressionId = compiler.AddLerp(firstExpression, secondExpression, alphaExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex TextureCoordNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		compiler.NotifyTextureCoordinateIndex(m_uvCoordIndex);

		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddTextureCoordinate(m_uvCoordIndex);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex WorldPositionNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddWorldPosition();
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex CameraPositionNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddCameraPosition();
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex TimeNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddTime();
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex RotatorNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			// Coordinates input is required
			ExpressionIndex coordsExpression = IndexNone;
			if (m_coordsInput.IsLinked())
			{
				coordsExpression = m_coordsInput.GetLink()->GetNode()->Compile(compiler, m_coordsInput.GetLink());
			}
			else
			{
				ELOG("Missing coordinates input for Rotator node");
				return IndexNone;
			}

			// Center input: use linked pin or fall back to property defaults
			ExpressionIndex centerExpression = IndexNone;
			if (m_centerInput.IsLinked())
			{
				centerExpression = m_centerInput.GetLink()->GetNode()->Compile(compiler, m_centerInput.GetLink());
			}
			else
			{
				std::ostringstream defaultCenter;
				defaultCenter << "float2(" << m_centerX << ", " << m_centerY << ")";
				centerExpression = compiler.AddExpression(defaultCenter.str(), ExpressionType::Float_2);
			}

			// Rotation input: use linked pin or fall back to property default
			ExpressionIndex rotationExpression = IndexNone;
			if (m_rotationInput.IsLinked())
			{
				rotationExpression = m_rotationInput.GetLink()->GetNode()->Compile(compiler, m_rotationInput.GetLink());
			}
			else
			{
				std::ostringstream defaultRotation;
				defaultRotation << m_rotation;
				rotationExpression = compiler.AddExpression(defaultRotation.str(), ExpressionType::Float_1);
			}

			m_compiledExpressionId = compiler.AddRotator(coordsExpression, centerExpression, rotationExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex FresnelNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			// Exponent input: use linked pin or fall back to property default
			ExpressionIndex exponentExpression = IndexNone;
			if (m_exponentInput.IsLinked())
			{
				exponentExpression = m_exponentInput.GetLink()->GetNode()->Compile(compiler, m_exponentInput.GetLink());
			}
			else
			{
				std::ostringstream defaultExponent;
				defaultExponent << m_exponent;
				exponentExpression = compiler.AddExpression(defaultExponent.str(), ExpressionType::Float_1);
			}

			// Base reflect fraction input: use linked pin or fall back to property default
			ExpressionIndex baseReflectExpression = IndexNone;
			if (m_baseReflectFractionInput.IsLinked())
			{
				baseReflectExpression = m_baseReflectFractionInput.GetLink()->GetNode()->Compile(compiler, m_baseReflectFractionInput.GetLink());
			}
			else
			{
				std::ostringstream defaultBaseReflect;
				defaultBaseReflect << m_baseReflectFraction;
				baseReflectExpression = compiler.AddExpression(defaultBaseReflect.str(), ExpressionType::Float_1);
			}

			// Normal input: use linked pin or IndexNone (compiler will use default vertex normal)
			ExpressionIndex normalExpression = IndexNone;
			if (m_normalInput.IsLinked())
			{
				normalExpression = m_normalInput.GetLink()->GetNode()->Compile(compiler, m_normalInput.GetLink());
			}

			m_compiledExpressionId = compiler.AddFresnel(exponentExpression, baseReflectExpression, normalExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex CameraVectorNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddCameraVector();
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex VertexNormalNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddVertexNormal();
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex VertexColorNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddVertexColor();
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex AbsNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex inputExpression = IndexNone;
			if (!m_input.IsLinked())
			{
				ELOG("Missing input expression");
				return IndexNone;
			}

			inputExpression = m_input.GetLink()->GetNode()->Compile(compiler, m_input.GetLink());
			m_compiledExpressionId = compiler.AddAbs(inputExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex DivideNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex firstExpression = IndexNone;
			if (m_input1.IsLinked())
			{
				firstExpression = m_input1.GetLink()->GetNode()->Compile(compiler, m_input1.GetLink());
			}
			else
			{
				firstExpression = compiler.AddExpression(std::to_string(m_values[0]), ExpressionType::Float_1);
			}

			ExpressionIndex secondExpression = IndexNone;
			if (m_input2.IsLinked())
			{
				secondExpression = m_input2.GetLink()->GetNode()->Compile(compiler, m_input2.GetLink());
			}
			else
			{
				secondExpression = compiler.AddExpression(std::to_string(m_values[1]), ExpressionType::Float_1);
			}

			m_compiledExpressionId = compiler.AddDivide(firstExpression, secondExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex SubtractNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex firstExpression = IndexNone;
			if (m_input1.IsLinked())
			{
				firstExpression = m_input1.GetLink()->GetNode()->Compile(compiler, m_input1.GetLink());
			}
			else
			{
				firstExpression = compiler.AddExpression(std::to_string(m_values[0]), ExpressionType::Float_1);
			}

			ExpressionIndex secondExpression = IndexNone;
			if (m_input2.IsLinked())
			{
				secondExpression = m_input2.GetLink()->GetNode()->Compile(compiler, m_input2.GetLink());
			}
			else
			{
				secondExpression = compiler.AddExpression(std::to_string(m_values[1]), ExpressionType::Float_1);
			}

			m_compiledExpressionId = compiler.AddSubtract(firstExpression, secondExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex WorldToTangentNormalNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex inputExpression = IndexNone;
			if (m_input.IsLinked())
			{
				inputExpression = m_input.GetLink()->GetNode()->Compile(compiler, m_input.GetLink());
			}
			
			m_compiledExpressionId = compiler.AddTransform(inputExpression, Space::World, Space::Tangent);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex NormalizeNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex inputExpression = IndexNone;
			if (!m_input.IsLinked())
			{
				ELOG("Missing input expression for Normalize!");
				return IndexNone;
			}
			
			inputExpression = m_input.GetLink()->GetNode()->Compile(compiler, m_input.GetLink());

			m_compiledExpressionId = compiler.AddNormalize(inputExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex AppendNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex inputAExpression = IndexNone;
			if (!m_inputA.IsLinked())
			{
				ELOG("Missing input A expression for append!");
				return IndexNone;
			}
			
			ExpressionIndex inputBExpression = IndexNone;
			if (!m_inputA.IsLinked())
			{
				ELOG("Missing input B expression for append!");
				return IndexNone;
			}

			inputAExpression = m_inputA.GetLink()->GetNode()->Compile(compiler, m_inputA.GetLink());
			inputBExpression = m_inputB.GetLink()->GetNode()->Compile(compiler, m_inputB.GetLink());

			m_compiledExpressionId = compiler.AddAppend(inputAExpression, inputBExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex TextureNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			int32 uvExpression = IndexNone;

			if (m_uvs.IsLinked())
			{
				uvExpression = m_uvs.GetLink()->GetNode()->Compile(compiler, m_uvs.GetLink());
			}

			if (m_samplerType >= static_cast<int>(SamplerType::Count))
			{
				ELOG("Invalid sampler type for texture node: " << m_samplerType);
				return IndexNone;
			}

			m_compiledExpressionId = compiler.AddTextureSample(m_texturePath.GetPath(), uvExpression, false, static_cast<SamplerType>(m_samplerType));
		}

		if (outputPin && outputPin != &m_rgba)
		{
			if (outputPin == &m_a)
			{
				return compiler.AddMask(m_compiledExpressionId, false, false, false, true);
			}
			if (outputPin == &m_r)
			{
				return compiler.AddMask(m_compiledExpressionId, true, false, false, false);
			}
			if (outputPin == &m_g)
			{
				return compiler.AddMask(m_compiledExpressionId, false, true, false, false);
			}
			if (outputPin == &m_b)
			{
				return compiler.AddMask(m_compiledExpressionId, false, false, true, false);
			}
			if (outputPin == &m_rgb)
			{
				return compiler.AddMask(m_compiledExpressionId, true, true, true, false);
			}
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex TextureParameterNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			int32 uvExpression = IndexNone;

			if (m_uvs.IsLinked())
			{
				uvExpression = m_uvs.GetLink()->GetNode()->Compile(compiler, m_uvs.GetLink());
			}

			if (m_samplerType >= static_cast<int>(SamplerType::Count))
			{
				ELOG("Invalid sampler type for texture parameter node: " << m_samplerType);
				return IndexNone;
			}

			m_compiledExpressionId = compiler.AddTextureParameterSample(m_textureName, m_texturePath.GetPath(), uvExpression, false, static_cast<SamplerType>(m_samplerType));
		}

		if (outputPin && outputPin != &m_rgba)
		{
			if (outputPin == &m_a)
			{
				return compiler.AddMask(m_compiledExpressionId, false, false, false, true);
			}
			if (outputPin == &m_r)
			{
				return compiler.AddMask(m_compiledExpressionId, true, false, false, false);
			}
			if (outputPin == &m_g)
			{
				return compiler.AddMask(m_compiledExpressionId, false, true, false, false);
			}
			if (outputPin == &m_b)
			{
				return compiler.AddMask(m_compiledExpressionId, false, false, true, false);
			}
			if (outputPin == &m_rgb)
			{
				return compiler.AddMask(m_compiledExpressionId, true, true, true, false);
			}
		}

		return m_compiledExpressionId;
	}


	ExpressionIndex MaterialFunctionOutputNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		// Make sure we have an input
		if (m_inputPins.empty() || !m_inputPins[0]->IsLinked())
		{
			// No input connected, return a default value
			return compiler.AddExpression("float3(0.0, 0.0, 0.0)", ExpressionType::Float_3);
		}

		// Get the connected pin and compile it
		const Pin* linkedPin = m_inputPins[0]->GetLink();
		GraphNode* linkedNode = linkedPin->GetNode();
		return linkedNode->Compile(compiler, linkedPin);
	}

	ExpressionIndex MaterialFunctionInputNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		return m_userExpression;
	}

	ExpressionIndex MaterialFunctionInputNode::CompileDefaultValueExpression(MaterialCompiler& compiler) const
	{
		std::ostringstream strm;
		switch (m_paramType)
		{
		case MaterialFunctionParamType::Float2:
			strm << "float2(" << m_defaultValue << ", " << m_defaultValueY << ")";
			return compiler.AddExpression(strm.str(), ExpressionType::Float_2);

		case MaterialFunctionParamType::Float3:
			strm << "float3(" << m_defaultValue << ", " << m_defaultValueY << ", " << m_defaultValueZ << ")";
			return compiler.AddExpression(strm.str(), ExpressionType::Float_3);

		case MaterialFunctionParamType::Float4:
			strm << "float4(" << m_defaultValue << ", " << m_defaultValueY << ", " << m_defaultValueZ << ", " << m_defaultValueW << ")";
			return compiler.AddExpression(strm.str(), ExpressionType::Float_4);

		case MaterialFunctionParamType::Float:
		case MaterialFunctionParamType::Texture:
		default:
			// Texture inputs have no meaningful scalar default; fall back to a single float so the
			// expression stays valid (matching the previous behaviour for unconnected inputs).
			strm << m_defaultValue;
			return compiler.AddExpression(strm.str(), ExpressionType::Float_1);
		}
	}

	io::Reader& MaterialFunctionInputNode::Deserialize(io::Reader& reader, IMaterialGraphLoadContext& context)
	{
		GraphNode::Deserialize(reader, context);

		// Refresh output pins
		UpdatePinNames();

		return reader;
	}

	std::span<Pin*> MaterialFunctionNode::GetInputPins()
	{
		return m_inputPins;
	}

	std::span<Pin*> MaterialFunctionNode::GetOutputPins()
	{
		return m_outputPins;
	}

	std::string_view MaterialFunctionNode::GetName() const
	{
		return m_name;
	}

	ExpressionIndex MaterialFunctionNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		// If we have already compiled this for the specific output pin, return the cached value
		for (const auto& cache : m_compiledExpressionCache)
		{
			if (cache.outputPin == outputPin)
			{
				return cache.expressionId;
			}
		}

		// Skip if no material function is set
		if (m_materialFunctionPath.GetPath().empty())
		{
			WLOG("Material function node has no material function set");
			return IndexNone;
		}

		// Get the output pin index to determine which output we need
		int32 outputIndex = -1;
		for (size_t i = 0; i < m_outputPins.size(); ++i)
		{
			if (m_outputPins[i] == outputPin)
			{
				outputIndex = static_cast<int32>(i);
				break;
			}
		}

		if (outputIndex == -1)
		{
			ELOG("Invalid output pin for material function node");
			return IndexNone;
		}

		// Load the material function asset
		ExecutableMaterialGraphLoadContext loadContext;

		// Load the material function file
		auto file = AssetRegistry::OpenFile(String(m_materialFunctionPath.GetPath()));
		if (!file)
		{
			ELOG("Failed to open material function file: " << m_materialFunctionPath.GetPath());
			return IndexNone;
		}

		// Create a new graph
		auto newGraph = std::make_unique<MaterialGraph>();

		// Custom nodes only available in material functions
		auto registry = newGraph->GetNodeRegistry();
		registry->RegisterNodeType(MaterialFunctionOutputNode::GetStaticTypeInfo());
		registry->RegisterNodeType(MaterialFunctionInputNode::GetStaticTypeInfo());

		// Deserialize the graph
		io::StreamSource source(*file);
		io::Reader reader(source);

		// Create a deserializer
		ChunkReader chunkReader;
		chunkReader.SetIgnoreUnhandledChunks(true);

		// Add graph chunk handler
		chunkReader.AddChunkHandler(*ChunkMagic({ 'G', 'R', 'P', 'H' }), false, [&newGraph, &loadContext](io::Reader& reader, uint32, uint32) -> bool
			{
				return newGraph->Deserialize(reader, loadContext);
			});

		// Read the chunks
		if (!chunkReader.Read(reader) || !loadContext.PerformAfterLoadActions())
		{
			ELOG("Failed to load material function graph from file: " << m_materialFunctionPath.GetPath());
			return IndexNone;
		}

		// Find the input and output nodes in the function graph
		std::vector<MaterialFunctionInputNode*> inputNodes;
		std::vector<MaterialFunctionOutputNode*> outputNodes;
		for (auto node : newGraph->GetNodes())
		{
			if (auto* inputNode = dynamic_cast<MaterialFunctionInputNode*>(node))
			{
				inputNodes.push_back(inputNode);
			}
			else if (auto* outputNode = dynamic_cast<MaterialFunctionOutputNode*>(node))
			{
				outputNodes.push_back(outputNode);
			}
		}

		// Sort input nodes by their name to match our input pins order
		std::sort(inputNodes.begin(), inputNodes.end(), [](const MaterialFunctionInputNode* a, const MaterialFunctionInputNode* b) {
			return a->GetName() < b->GetName();
			});

		// Create a map of input node IDs to expression indices
		std::map<uint32, ExpressionIndex> inputExpressionMap;

		// Set up a node compiler wrapper that uses our input expressions. It is created before the
		// input binding loop so that a function input's default value pin can be evaluated within the
		// function graph (the connected expression may reference other function-graph nodes).
		class FunctionNodeCompiler
		{
		public:
			FunctionNodeCompiler(MaterialCompiler& compiler, const std::map<uint32, ExpressionIndex>& inputExpressions)
				: m_compiler(compiler)
				, m_inputExpressions(inputExpressions)
			{
			}

			ExpressionIndex CompileNode(GraphNode* node, const Pin* outputPin)
			{
				// If this is a function input node, return the mapped expression
				if (auto* inputNode = dynamic_cast<MaterialFunctionInputNode*>(node))
				{
					auto it = m_inputExpressions.find(inputNode->GetId());
					if (it != m_inputExpressions.end())
					{
						return it->second;
					}

					// If not found, let the input node compile itself with default values
					return inputNode->Compile(m_compiler, outputPin);
				}

				// Otherwise, check the cache first
				auto cacheKey = std::make_pair(node->GetId(), outputPin->GetId());
				auto it = m_expressionCache.find(cacheKey);
				if (it != m_expressionCache.end())
				{
					return it->second;
				}

				// If not cached, compile the node normally
				ExpressionIndex expression = node->Compile(m_compiler, outputPin);

				// Cache the result
				m_expressionCache[cacheKey] = expression;

				return expression;
			}

		private:
			MaterialCompiler& m_compiler;
			const std::map<uint32, ExpressionIndex>& m_inputExpressions;
			std::map<std::pair<uint32, uint32>, ExpressionIndex> m_expressionCache;
		};

		FunctionNodeCompiler functionCompiler(compiler, inputExpressionMap);

		// Compile all input connections and map them to input nodes
		for (size_t i = 0; i < m_inputPins.size() && i < inputNodes.size(); ++i)
		{
			ExpressionIndex inputExpr = IndexNone;

			// If the caller connected this input, use the connected node's output.
			if (m_inputPins[i]->IsLinked())
			{
				const Pin* linkedPin = m_inputPins[i]->GetLink();
				GraphNode* linkedNode = linkedPin->GetNode();
				inputExpr = linkedNode->Compile(compiler, linkedPin);
			}
			else
			{
				// The caller left this input unconnected. If the input node has an expression wired to
				// its optional default value pin, evaluate that within the function graph; otherwise
				// fall back to the scalar default value sized to the parameter type.
				const Pin* defaultPin = inputNodes[i]->GetDefaultValuePin();
				if (defaultPin && defaultPin->IsLinked())
				{
					const Pin* defaultLinkedPin = defaultPin->GetLink();
					GraphNode* defaultLinkedNode = defaultLinkedPin->GetNode();
					inputExpr = functionCompiler.CompileNode(defaultLinkedNode, defaultLinkedPin);
				}
				else
				{
					inputExpr = inputNodes[i]->CompileDefaultValueExpression(compiler);
				}
			}

			inputNodes[i]->SetExpressionId(inputExpr);
		}

		// Find the matching output node for our output pin
		MaterialFunctionOutputNode* outputNode = nullptr;
		if (outputIndex < static_cast<int32>(outputNodes.size()))
		{
			// Sort output nodes to match our output pins order
			std::sort(outputNodes.begin(), outputNodes.end(), [](const MaterialFunctionOutputNode* a, const MaterialFunctionOutputNode* b) {
				return a->GetName() < b->GetName();
				});

			outputNode = outputNodes[outputIndex];
		}
		else
		{
			ELOG("Output pin index out of range for material function");
			return IndexNone;
		}

		// Make sure the output node has inputs
		auto inputPins = outputNode->GetInputPins();
		if (inputPins.empty() || !inputPins[0]->IsLinked())
		{
			WLOG("Material function output has no connected input");
			ExpressionIndex defaultExpr = compiler.AddExpression("float3(0.0, 0.0, 0.0)", ExpressionType::Float_3);
			m_compiledExpressionCache.push_back({ outputPin, defaultExpr });
			return defaultExpr;
		}

		// Get the output node's connected pin
		const Pin* outputLinkedPin = inputPins[0]->GetLink();
		GraphNode* outputLinkedNode = outputLinkedPin->GetNode();

		// Compile the connected node
		ExpressionIndex resultExpr = functionCompiler.CompileNode(outputLinkedNode, outputLinkedPin);

		// Cache the result
		m_compiledExpressionCache.push_back({ outputPin, resultExpr });

		return resultExpr;
	}

	void MaterialFunctionNode::RefreshPins()
	{
		// If no material function is set, return
		if (!m_materialFunctionPath.GetPath().empty())
		{
			// Try to load the material function
			const auto materialFunction = MaterialFunctionManager::Get().Load(m_materialFunctionPath.GetPath());
			if (!materialFunction)
			{
				ELOG("Failed to load material function: " << m_materialFunctionPath.GetPath());
				return;
			}

			// Set the node name based on the function name
			m_name = std::filesystem::path(m_materialFunctionPath.GetPath()).filename().replace_extension().string();

			// Add input pins based on the material function's input parameters
			for (const auto& input : materialFunction->GetInputParams())
			{
				// Find input pin
				auto it = std::find_if(m_inputPins.begin(), m_inputPins.end(), [&input](const Pin* pin) {
					return pin->GetName() == input.name;
					});

				if (it == m_inputPins.end())
				{
					// If not found, create a new input pin
					MaterialPin* inputPin = new MaterialPin(this, input.name);
					m_inputPins.push_back(inputPin);
				}
				else
				{
					// If found, update the existing pin
					(*it)->SetName(input.name);
				}
			}

			// Remove all non-referenced input and output pins
			for (auto it = m_inputPins.begin(); it != m_inputPins.end();)
			{
				if (std::none_of(materialFunction->GetInputParams().begin(), materialFunction->GetInputParams().end(), [&it](const MaterialFunctionParam& param) { return param.name == (*it)->GetName(); }))
				{
					if (*it && (*it)->IsLinked())
					{
						(*it)->Unlink();
					}

					delete* it;
					it = m_inputPins.erase(it);
				}
				else
				{
					++it;
				}
			}

			// Add an output pin for the material function's output
			for (const auto& output : materialFunction->GetOutputs())
			{
				// Find output pin
				auto it = std::find_if(m_outputPins.begin(), m_outputPins.end(), [&output](const Pin* pin) {
					return pin->GetName() == output.name;
					});

				if (it == m_outputPins.end())
				{
					// If not found, create a new output pin
					MaterialPin* outputPin = new MaterialPin(this, output.name);
					m_outputPins.push_back(outputPin);
				}
				else
				{
					// If found, update the existing pin
					(*it)->SetName(output.name);
				}
			}

			for (auto it = m_outputPins.begin(); it != m_outputPins.end();)
			{
				if (std::none_of(materialFunction->GetOutputs().begin(), materialFunction->GetOutputs().end(), [&it](const MaterialFunctionParam& param) { return param.name == (*it)->GetName(); }))
				{
					if (*it && (*it)->IsLinked())
					{
						(*it)->Unlink();
					}

					delete* it;
					it = m_outputPins.erase(it);
				}
				else
				{
					++it;
				}
			}
		}

	}

	io::Writer& MaterialFunctionNode::Serialize(io::Writer& writer)
	{
		// Write the material function path
		writer << io::write_dynamic_range<uint16>(m_materialFunctionPath.GetPath());

		GraphNode::Serialize(writer);

		return writer;
	}

	io::Reader& MaterialFunctionNode::Deserialize(io::Reader& reader, IMaterialGraphLoadContext& context)
	{
		// Read the material function path
		std::string path;
		reader >> io::read_container<uint16>(path);
		m_materialFunctionPath.SetPath(path);

		// Refresh the pins based on the loaded material function
		RefreshPins();

		GraphNode::Deserialize(reader, context);

		// Update the material function path property
		m_materialFunctionChanged = m_materialFunctionPathProp.OnValueChanged.connect([this]() {
			RefreshPins();
			});

		return reader;
	}

	const uint32 PannerNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);
	const uint32 ReflectionVectorNode::Color = PackNodeColor(0.88f, 0.0f, 0.0f, 0.25f);
	const uint32 SmoothStepNode::Color = PackNodeColor(0.57f, 0.88f, 0.29f, 0.25f);

	ExpressionIndex PannerNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			// UVs: use linked pin or fall back to uv0
			ExpressionIndex uvsExpression = IndexNone;
			if (m_uvsInput.IsLinked())
			{
				uvsExpression = m_uvsInput.GetLink()->GetNode()->Compile(compiler, m_uvsInput.GetLink());
			}
			else
			{
				uvsExpression = compiler.AddTextureCoordinate(0);
			}

			if (uvsExpression == IndexNone)
			{
				ELOG("Invalid UVs input for Panner node");
				return IndexNone;
			}

			// Time: use linked pin or fall back to shader 'time' variable
			ExpressionIndex timeExpression = IndexNone;
			if (m_timeInput.IsLinked())
			{
				timeExpression = m_timeInput.GetLink()->GetNode()->Compile(compiler, m_timeInput.GetLink());
			}
			else
			{
				timeExpression = compiler.AddTime();
			}

			// Apply optional scalar speed multiplier to time
			if (m_speedInput.IsLinked())
			{
				const ExpressionIndex speedScale = m_speedInput.GetLink()->GetNode()->Compile(compiler, m_speedInput.GetLink());
				if (speedScale != IndexNone)
				{
					timeExpression = compiler.AddMultiply(timeExpression, speedScale);
				}
			}

			// Build scroll direction from properties
			std::ostringstream speedStream;
			speedStream << "float2(" << m_speedX << ", " << m_speedY << ")";
			const ExpressionIndex speedDirExpression = compiler.AddExpression(speedStream.str(), ExpressionType::Float_2);

			// offset = direction * time
			const ExpressionIndex offsetExpression = compiler.AddMultiply(speedDirExpression, timeExpression);

			// result = UVs + offset
			m_compiledExpressionId = compiler.AddAddition(uvsExpression, offsetExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex ReflectionVectorNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			std::string normalCode;
			if (m_normalInput.IsLinked())
			{
				const ExpressionIndex normalExpression = m_normalInput.GetLink()->GetNode()->Compile(compiler, m_normalInput.GetLink());
				if (normalExpression == IndexNone)
				{
					ELOG("Invalid normal input for ReflectionVector node");
					return IndexNone;
				}
				normalCode = "normalize(expr_" + std::to_string(normalExpression) + ".xyz)";
			}
			else
			{
				normalCode = "N";
			}

			// reflect(-V, N): V is the view direction (surface→camera), so -V is the incident ray
			m_compiledExpressionId = compiler.AddExpression(
				"reflect(-V, " + normalCode + ")",
				ExpressionType::Float_3
			);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex SmoothStepNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			if (!m_valueInput.IsLinked())
			{
				ELOG("Missing value input for SmoothStep node");
				return IndexNone;
			}

			const ExpressionIndex valueExpression = m_valueInput.GetLink()->GetNode()->Compile(compiler, m_valueInput.GetLink());
			if (valueExpression == IndexNone)
			{
				ELOG("Invalid value input for SmoothStep node");
				return IndexNone;
			}

			// Edge0: optional, falls back to property default
			ExpressionIndex edge0Expression = IndexNone;
			if (m_edge0Input.IsLinked())
			{
				edge0Expression = m_edge0Input.GetLink()->GetNode()->Compile(compiler, m_edge0Input.GetLink());
			}
			else
			{
				edge0Expression = compiler.AddExpression(std::to_string(m_edge0), ExpressionType::Float_1);
			}

			// Edge1: optional, falls back to property default
			ExpressionIndex edge1Expression = IndexNone;
			if (m_edge1Input.IsLinked())
			{
				edge1Expression = m_edge1Input.GetLink()->GetNode()->Compile(compiler, m_edge1Input.GetLink());
			}
			else
			{
				edge1Expression = compiler.AddExpression(std::to_string(m_edge1), ExpressionType::Float_1);
			}

			const ExpressionType valueType = compiler.GetExpressionType(valueExpression);

			m_compiledExpressionId = compiler.AddExpression(
				"smoothstep(expr_" + std::to_string(edge0Expression) +
				", expr_" + std::to_string(edge1Expression) +
				", expr_" + std::to_string(valueExpression) + ")",
				valueType
			);
		}

		return m_compiledExpressionId;
	}

	const uint32 PixelDepthNode::Color = PackNodeColor(0.88f, 0.0f, 0.0f, 0.25f);
	const uint32 SceneDepthNode::Color = PackNodeColor(0.88f, 0.0f, 0.0f, 0.25f);
	const uint32 ScreenPositionNode::Color = PackNodeColor(0.88f, 0.0f, 0.0f, 0.25f);
	const uint32 SceneColorNode::Color = PackNodeColor(0.29f, 0.29f, 0.88f, 0.25f);

	ExpressionIndex PixelDepthNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddPixelDepth();
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex SceneDepthNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddSceneDepth();
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex ScreenPositionNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			m_compiledExpressionId = compiler.AddScreenPosition();
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex SaturateNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			if (!m_input.IsLinked())
			{
				ELOG("Missing input for Saturate node");
				return IndexNone;
			}

			const ExpressionIndex inputExpression = m_input.GetLink()->GetNode()->Compile(compiler, m_input.GetLink());
			if (inputExpression == IndexNone)
			{
				ELOG("Invalid input for Saturate node");
				return IndexNone;
			}

			m_compiledExpressionId = compiler.AddSaturate(inputExpression);
		}

		return m_compiledExpressionId;
	}

	const uint32 ScreenSpaceReflectionNode::Color = PackNodeColor(0.0f, 0.55f, 0.88f, 0.25f);

	ExpressionIndex ScreenSpaceReflectionNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex normalExpression = IndexNone;
			if (m_normal.IsLinked())
			{
				normalExpression = m_normal.GetLink()->GetNode()->Compile(compiler, m_normal.GetLink());
			}

			ExpressionIndex maxDistanceExpression = IndexNone;
			if (m_maxDistance.IsLinked())
			{
				maxDistanceExpression = m_maxDistance.GetLink()->GetNode()->Compile(compiler, m_maxDistance.GetLink());
			}

			ExpressionIndex stepsExpression = IndexNone;
			if (m_steps.IsLinked())
			{
				stepsExpression = m_steps.GetLink()->GetNode()->Compile(compiler, m_steps.GetLink());
			}

			m_compiledExpressionId = m_linear
				? compiler.AddScreenSpaceReflectionLinear(normalExpression, maxDistanceExpression, stepsExpression)
				: compiler.AddScreenSpaceReflection(normalExpression, maxDistanceExpression, stepsExpression);
		}

		if (m_compiledExpressionId == IndexNone)
		{
			return IndexNone;
		}

		// One ray march feeds both outputs. Masking the cached float4 rather than calling
		// AddScreenSpaceReflection again keeps the cost at a single march even when the graph
		// consumes the colour and the hit mask separately, which is the expected usage.
		if (outputPin == &m_hitMask)
		{
			if (m_hitMaskExpression == IndexNone)
			{
				m_hitMaskExpression = compiler.AddMask(m_compiledExpressionId, false, false, false, true);
			}

			return m_hitMaskExpression;
		}

		if (m_colorExpression == IndexNone)
		{
			m_colorExpression = compiler.AddMask(m_compiledExpressionId, true, true, true, false);
		}

		return m_colorExpression;
	}

	const uint32 WaterWavesNode::Color = PackNodeColor(0.0f, 0.55f, 0.88f, 0.25f);

	ExpressionIndex WaterWavesNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex positionExpression = IndexNone;
			if (m_position.IsLinked())
			{
				positionExpression = m_position.GetLink()->GetNode()->Compile(compiler, m_position.GetLink());
			}

			m_compiledExpressionId = compiler.AddWaterWaves(positionExpression);
		}

		if (m_compiledExpressionId == IndexNone)
		{
			return IndexNone;
		}

		if (outputPin == &m_broadSlope)
		{
			if (m_broadSlopeExpression == IndexNone)
			{
				m_broadSlopeExpression = compiler.AddMask(m_compiledExpressionId, false, false, true, true);
			}

			return m_broadSlopeExpression;
		}

		if (m_slopeExpression == IndexNone)
		{
			m_slopeExpression = compiler.AddMask(m_compiledExpressionId, true, true, false, false);
		}

		return m_slopeExpression;
	}

	ExpressionIndex SceneColorNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex offsetExpression = IndexNone;
			if (m_offsetInput.IsLinked())
			{
				offsetExpression = m_offsetInput.GetLink()->GetNode()->Compile(compiler, m_offsetInput.GetLink());
			}

			m_compiledExpressionId = m_linear
				? compiler.AddSceneColorLinear(offsetExpression)
				: compiler.AddSceneColor(offsetExpression);
		}

		return m_compiledExpressionId;
	}

	ExpressionIndex TransformVectorNode::Compile(MaterialCompiler& compiler, const Pin* outputPin)
	{
		if (m_compiledExpressionId == IndexNone)
		{
			ExpressionIndex inputExpression = IndexNone;
			if (m_input.IsLinked())
			{
				inputExpression = m_input.GetLink()->GetNode()->Compile(compiler, m_input.GetLink());
			}

			if (m_sourceSpace == m_targetSpace)
			{
				WLOG("TransformVectorNode: source and target space are identical — node is a no-op.");
				m_compiledExpressionId = inputExpression;
			}
			else
			{
				m_compiledExpressionId = compiler.AddTransform(inputExpression, ToCompilerSpace(m_sourceSpace), ToCompilerSpace(m_targetSpace));
			}
		}

		return m_compiledExpressionId;
	}
}
