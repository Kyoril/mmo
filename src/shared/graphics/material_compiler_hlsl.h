// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "graphics/material_compiler.h"

namespace mmo
{
	/// @brief Implementation of the material compiler for HLSL. This compiler generates HLSL code
	///		   for shader model 5.0.
	class MaterialCompilerHlsl final : public MaterialCompiler
	{
	public:
		/// @brief Creates a new instance of the MaterialCompilerHlsl class and initialize it.
		MaterialCompilerHlsl() = default;

		/// @brief Default destructor.
		~MaterialCompilerHlsl() override = default;

	public:
		/// @copydoc MaterialCompiler::AddGlobalFunction
		void AddGlobalFunction(std::string_view name, std::string_view code) override;

		/// @copydoc MaterialCompiler::AddExpression
		ExpressionIndex AddExpression(std::string_view code, ExpressionType type) override;

		/// @copydoc MaterialCompiler::NotifyTextureCoordinateIndex
		void NotifyTextureCoordinateIndex(uint32 textureCoordinateIndex) override;
		
		/// @copydoc MaterialCompiler::AddTextureCoordinate
		ExpressionIndex AddTextureCoordinate(int32 coordinateIndex) override;
		
		/// @copydoc MaterialCompiler::AddTextureSample
		ExpressionIndex AddTextureSample(std::string_view texture, ExpressionIndex coordinates, bool srgb, SamplerType type) override;
		
		/// @copydoc MaterialCompiler::AddMultiply
		ExpressionIndex AddMultiply(ExpressionIndex first, ExpressionIndex second) override;
		
		/// @copydoc MaterialCompiler::AddAddition
		ExpressionIndex AddAddition(ExpressionIndex first, ExpressionIndex second) override;
		
		/// @copydoc MaterialCompiler::AddSubtract
		ExpressionIndex AddSubtract(ExpressionIndex first, ExpressionIndex second) override;

		/// @copydoc MaterialCompiler::AddLerp
		ExpressionIndex AddLerp(ExpressionIndex first, ExpressionIndex second, ExpressionIndex alpha) override;
		
		/// @copydoc MaterialCompiler::AddDot
		ExpressionIndex AddDot(ExpressionIndex first, ExpressionIndex second) override;
		
		/// @copydoc MaterialCompiler::AddClamp
		ExpressionIndex AddClamp(ExpressionIndex value, ExpressionIndex min, ExpressionIndex max) override;

		/// @copydoc MaterialCompiler::AddMax
		ExpressionIndex AddMax(ExpressionIndex first, ExpressionIndex second) override;

		/// @copydoc MaterialCompiler::AddMin
		ExpressionIndex AddMin(ExpressionIndex first, ExpressionIndex second) override;

		/// @copydoc MaterialCompiler::AddOneMinus
		ExpressionIndex AddOneMinus(ExpressionIndex input) override;
		
		/// @copydoc MaterialCompiler::AddPower
		ExpressionIndex AddPower(ExpressionIndex base, ExpressionIndex exponent) override;
		
		/// @copydoc MaterialCompiler::AddWorldPosition
		ExpressionIndex AddWorldPosition() override;
		
		/// @copydoc MaterialCompiler::AddCameraPosition
		ExpressionIndex AddCameraPosition() override;

		/// @copydoc MaterialCompiler::AddCameraVector
		ExpressionIndex AddCameraVector() override;
		
		/// @copydoc MaterialCompiler::AddWorldPosition
		ExpressionIndex AddMask(ExpressionIndex input, bool r, bool g, bool b, bool a) override;
		
		/// @copydoc MaterialCompiler::AddVertexNormal
		ExpressionIndex AddVertexNormal() override;

		/// @copydoc MaterialCompiler::AddDivide
		ExpressionIndex AddDivide(ExpressionIndex first, ExpressionIndex second) override;

		/// @copydoc MaterialCompiler::AddAbs
		ExpressionIndex AddAbs(ExpressionIndex input) override;
		
		/// @copydoc MaterialCompiler::AddNormalize
		ExpressionIndex AddNormalize(ExpressionIndex input) override;
		
		/// @copydoc MaterialCompiler::AddVertexColor
		ExpressionIndex AddVertexColor() override;
		
		/// @copydoc MaterialCompiler::AddAppend
		ExpressionIndex AddAppend(ExpressionIndex first, ExpressionIndex second) override;
		
		/// @copydoc MaterialCompiler::AddTransform
		ExpressionIndex AddTransform(ExpressionIndex input, Space sourceSpace, Space targetSpace) override;

		/// @copydoc MaterialCompiler::AddTime
		ExpressionIndex AddTime() override;

		/// @copydoc MaterialCompiler::AddRotator
		ExpressionIndex AddRotator(ExpressionIndex coordinates, ExpressionIndex center, ExpressionIndex rotation) override;

		/// @copydoc MaterialCompiler::AddFresnel
		ExpressionIndex AddFresnel(ExpressionIndex exponent, ExpressionIndex baseReflectFraction, ExpressionIndex normal) override;

		/// @copydoc MaterialCompiler::AddPixelDepth
		ExpressionIndex AddPixelDepth() override;

		/// @copydoc MaterialCompiler::AddSceneDepth
		ExpressionIndex AddSceneDepth() override;

		/// @copydoc MaterialCompiler::AddScreenPosition
		ExpressionIndex AddScreenPosition() override;

		/// @copydoc MaterialCompiler::AddSaturate
		ExpressionIndex AddSaturate(ExpressionIndex input) override;

		/// @copydoc MaterialCompiler::AddSceneColor
		ExpressionIndex AddSceneColor(ExpressionIndex screenOffset) override;

		/// @copydoc MaterialCompiler::AddWaterWaves
		ExpressionIndex AddWaterWaves(ExpressionIndex position) override;

		/// @copydoc MaterialCompiler::AddSceneColorLinear
		ExpressionIndex AddSceneColorLinear(ExpressionIndex screenOffset) override;

		/// @copydoc MaterialCompiler::AddScreenSpaceReflectionLinear
		ExpressionIndex AddScreenSpaceReflectionLinear(ExpressionIndex worldNormal,
			ExpressionIndex maxDistance, ExpressionIndex stepCount) override;

		/// @copydoc MaterialCompiler::AddScreenSpaceReflection
		ExpressionIndex AddScreenSpaceReflection(ExpressionIndex worldNormal,
			ExpressionIndex maxDistance, ExpressionIndex stepCount) override;

	protected:
		/// @copydoc MaterialCompiler::GenerateVertexShaderCode
		void GenerateVertexShaderCode(VertexShaderType type) override;
		
		/// @copydoc MaterialCompiler::GeneratePixelShaderCode
		void GeneratePixelShaderCode(PixelShaderType type = PixelShaderType::Forward) override;

	public:
		ExpressionIndex AddTextureParameterSample(std::string_view name, std::string_view texture,
			ExpressionIndex coordinates, bool srgb, SamplerType type) override;

		ExpressionIndex AddScalarParameterExpression(std::string_view name, float defaultValue) override;

		ExpressionIndex AddVectorParameterExpression(std::string_view name, const Vector4& defaultValue) override;

		ExpressionIndex AddGlobalScalarParameterExpression(std::string_view name) override;

		ExpressionIndex AddGlobalVectorParameterExpression(std::string_view name) override;

	public:
		std::vector<mmo::ScalarParameterValue> m_floatParameters;
		std::vector<mmo::VectorParameterValue> m_vectorParameters;
		std::vector<mmo::TextureParameterValue> m_textureParameters;

	private:
		bool m_needsSceneDepth { false };
		bool m_needsSceneColor { false };
		/// Set by the linear scene colour and reflection expressions: emits their two helpers.
		bool m_needsLinearSceneColor { false };
		/// Emits the wave texture and its helper; other materials keep byte-identical shader code.
		bool m_needsWaterWaves { false };

		/// @brief Whether any expression needs the ComputeSSR helper emitted into the shader.
		/// @remark Gating the helper keeps every material that does not use the node generating
		///         byte-identical shader code, so adding this node cannot cause bytecode drift
		///         across the whole project.
		bool m_needsScreenSpaceReflection { false };
	};
}
