// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "material_compiler.h"
#include "material.h"
#include "graphics/shader_compiler.h"
#include "base/macros.h"
#include "base/task_system.h"
#include "log/default_log_levels.h"

namespace mmo
{
	uint32 GetExpressionTypeComponentCount(const ExpressionType type)
	{
		switch(type)
		{
		case ExpressionType::Float_1: return 1;
		case ExpressionType::Float_2: return 2;
		case ExpressionType::Float_3: return 3;
		case ExpressionType::Float_4: return 4;
		default:
			return 0;
		}
	}

	namespace
	{
		constexpr uint32 VertexVariantCount = 6;
		constexpr uint32 PixelVariantCount = 4;
		constexpr const char* PixelVariantNames[PixelVariantCount] = { "forward", "GBuffer", "ShadowMap", "UI" };
		static_assert(static_cast<uint32>(PixelShaderType::Forward) == 0 && static_cast<uint32>(PixelShaderType::GBuffer) == 1
			&& static_cast<uint32>(PixelShaderType::ShadowMap) == 2 && static_cast<uint32>(PixelShaderType::UI) == 3);
	}

	void MaterialCompiler::Compile(Material& material, ShaderCompiler& shaderCompiler)
	{
		const std::vector<ShaderCompileInput> inputs = BeginCompile(material);
		std::vector<ShaderCompileResult> outputs(inputs.size());

		// Together where possible: compiling takes nearly all of the time.
		TaskSystem::Get().ParallelFor(inputs.size(), shaderCompiler.IsThreadSafe() ? 1 : inputs.size(),
			[&shaderCompiler, &inputs, &outputs](const size_t begin, const size_t end)
			{
				for (size_t i = begin; i < end; ++i)
				{
					shaderCompiler.Compile(inputs[i], outputs[i]);
				}
			});

		FinishCompile(shaderCompiler.GetPlatform(), outputs);
	}

	std::vector<ShaderCompileInput> MaterialCompiler::BeginCompile(Material& material)
	{
		m_material = &material;
		m_material->ClearParameters();

		if (m_userInterface)
		{
			material.SetType(MaterialType::UserInterface);
		}
		else
		{
			if (m_lit)
			{
				if (m_translucent)
				{
					material.SetType(MaterialType::Translucent);
				}
				else if (m_masked)
				{
					material.SetType(MaterialType::Masked);
				}
				else
				{
					material.SetType(MaterialType::Opaque);
				}
			}
			else if (m_translucent)
			{
				// Unlit translucent (e.g. glowing particle sprites): the unlit shading is already baked
				// into the generated shaders (m_lit == false skips all lighting code), but the material
				// TYPE must remain Translucent so IsTranslucent() still routes it into the transparent
				// render queue with alpha blending. Using MaterialType::Unlit here would silently turn
				// these materials opaque.
				material.SetType(MaterialType::Translucent);
			}
			else
			{
				material.SetType(MaterialType::Unlit);
			}
		}

		material.SetDepthWriteEnabled(m_depthWrite);
		material.SetDepthTestEnabled(m_depthTest);
		material.SetTwoSided(m_twoSided);

		std::vector<ShaderCompileInput> inputs(VertexVariantCount + PixelVariantCount);
		for (uint32 i = 0; i < VertexVariantCount; ++i)
		{
			m_vertexShaderCode.clear();
			GenerateVertexShaderCode(static_cast<VertexShaderType>(i));

			// Keep a copy of each generated variant around so the high level HLSL can be inspected
			// (e.g. by the material editor's shader code viewer) after compilation has finished.
			m_vertexShaderCodeByType[i] = m_vertexShaderCode;

			inputs[i].shaderCode = m_vertexShaderCode;
			inputs[i].shaderType = ShaderType::VertexShader;
		}
		for (uint32 i = 0; i < PixelVariantCount; ++i)
		{
			GeneratePixelShaderCode(static_cast<PixelShaderType>(i));
			inputs[VertexVariantCount + i].shaderCode = m_pixelShaderCode[i];
			inputs[VertexVariantCount + i].shaderType = ShaderType::PixelShader;
		}

		return inputs;
	}

	void MaterialCompiler::FinishCompile(const std::string_view platform, std::vector<ShaderCompileResult>& outputs)
	{
		ASSERT(m_material);
		ASSERT(outputs.size() == VertexVariantCount + PixelVariantCount);
		Material& material = *m_material;

		for (uint32 i = 0; i < outputs.size(); ++i)
		{
			const bool isVertexShader = i < VertexVariantCount;
			const String name = isVertexShader ? String("vertex") : String(PixelVariantNames[i - VertexVariantCount]) + " pixel";
			ShaderCompileResult& output = outputs[i];
			if (!output.succeeded)
			{
				ELOG("Error compiling " << name << " shader: " << output.errorMessage);

				// A failed variant is stored as empty, so a stale one from an earlier compile cannot survive.
				output.code.data.clear();
			}
			else
			{
				DLOG("Successfully compiled " << name << " shader. Size: " << output.code.data.size());
			}

			if (isVertexShader)
			{
				material.SetVertexShaderCode(platform, static_cast<VertexShaderType>(i), { output.code.data });
			}
			else
			{
				material.SetPixelShaderCode(platform, static_cast<PixelShaderType>(i - VertexVariantCount), { output.code.data });
			}
		}

		// Set material textures
		material.ClearTextures();
		for (const auto& texture : m_textures)
		{
			material.AddTexture(texture);
		}

		m_material = nullptr;
	}
	
	void MaterialCompiler::AnnotateExpression(const ExpressionIndex index, const std::string_view comment)
	{
		if (index == IndexNone)
		{
			return;
		}

		m_expressionComments[index] = String(comment);
	}

	const String* MaterialCompiler::GetExpressionComment(const ExpressionIndex index) const
	{
		const auto it = m_expressionComments.find(index);
		if (it == m_expressionComments.end())
		{
			return nullptr;
		}

		return &it->second;
	}

	ExpressionType MaterialCompiler::GetExpressionType(ExpressionIndex index)
	{
		if (index < 0 || index >= m_expressionTypes.size())
		{
			return ExpressionType::Unknown;
		}

		return m_expressionTypes[index];
	}

	void MaterialCompiler::SetBaseColorExpression(ExpressionIndex expression)
	{
		m_baseColorExpression = expression;
	}

	void MaterialCompiler::SetEmissiveExpression(ExpressionIndex expression)
	{
		m_emissiveExpression = expression;
	}

	void MaterialCompiler::SetMetallicExpression(ExpressionIndex expression)
	{
		m_metallicExpression = expression;
	}

	void MaterialCompiler::SetRoughnessExpression(ExpressionIndex expression)
	{
		m_roughnessExpression = expression;
	}

	void MaterialCompiler::SetSpecularExpression(ExpressionIndex expression)
	{
		m_specularExpression = expression;
	}

	void MaterialCompiler::SetNormalExpression(ExpressionIndex expression)
	{
		m_normalExpression = expression;
	}

	void MaterialCompiler::SetAmbientOcclusionExpression(ExpressionIndex expression)
	{
		m_ambientOcclusionExpression = expression;
	}

	void MaterialCompiler::SetOpacityExpression(ExpressionIndex expression)
	{
		m_opacityExpression = expression;
	}
}
