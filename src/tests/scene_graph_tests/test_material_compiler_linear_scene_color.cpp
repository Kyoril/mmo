// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#ifdef _WIN32

#include "graphics/material.h"
#include "graphics/shader_compiler.h"
#include "graphics/material_compiler_hlsl.h"
#include "graphics_d3d11/shader_compiler_d3d11.h"

using namespace mmo;

// The Scene Color and Screen Space Reflection nodes have a "Linear" option. Its helpers are HLSL
// assembled from C++ string literals and emitted only for graphs that switch it on, so these tests
// run the real HLSL compiler over them, and check that a graph without the option gets none of it:
// existing water materials must keep compiling to the code they were tuned with.

namespace
{
	String CompilePixelVariant(const MaterialCompilerHlsl& compiler, const PixelShaderType type)
	{
		ShaderCompilerD3D11 shaderCompiler;

		ShaderCompileInput input;
		input.shaderCode = compiler.GetPixelShaderCode(type);
		input.shaderType = ShaderType::PixelShader;

		ShaderCompileResult output;
		shaderCompiler.Compile(input, output);

		return output.succeeded ? String() : (output.errorMessage.empty() ? String("<no message>") : output.errorMessage);
	}

	void RequireAllVariantsCompile(const MaterialCompilerHlsl& compiler)
	{
		CHECK(CompilePixelVariant(compiler, PixelShaderType::Forward) == "");
		CHECK(CompilePixelVariant(compiler, PixelShaderType::GBuffer) == "");
		CHECK(CompilePixelVariant(compiler, PixelShaderType::ShadowMap) == "");
		CHECK(CompilePixelVariant(compiler, PixelShaderType::UI) == "");
	}

	void CompileMaterial(MaterialCompilerHlsl& compiler)
	{
		Material material("LinearSceneColorTest");
		ShaderCompilerD3D11 shaderCompiler;
		compiler.Compile(material, shaderCompiler);
	}

	bool Contains(const String& code, const char* text)
	{
		return code.find(text) != String::npos;
	}
}

TEST_CASE("Linear scene colour compiles in every pixel variant", "[material_compiler][water]")
{
	for (const bool lit : { true, false })
	{
		MaterialCompilerHlsl compiler;
		compiler.SetLit(lit);
		compiler.SetTranslucent(true);

		const ExpressionIndex offset = compiler.AddExpression("float2(3.0, -2.0)", ExpressionType::Float_2);
		const ExpressionIndex scene = compiler.AddSceneColorLinear(offset);
		REQUIRE(scene != IndexNone);
		CHECK(compiler.GetExpressionType(scene) == ExpressionType::Float_3);
		REQUIRE(compiler.AddSceneColorLinear(IndexNone) != IndexNone);

		CompileMaterial(compiler);
		RequireAllVariantsCompile(compiler);
		CHECK(Contains(compiler.GetPixelShaderCode(PixelShaderType::Forward), "float3 LoadSceneColorLinear(int2 pixel)"));
	}
}

TEST_CASE("Linear screen space reflection compiles in every pixel variant", "[material_compiler][water]")
{
	for (const bool lit : { true, false })
	{
		MaterialCompilerHlsl compiler;
		compiler.SetLit(lit);
		compiler.SetTranslucent(true);

		const ExpressionIndex reflection = compiler.AddScreenSpaceReflectionLinear(IndexNone, IndexNone, IndexNone);
		REQUIRE(reflection != IndexNone);
		CHECK(compiler.GetExpressionType(reflection) == ExpressionType::Float_4);

		CompileMaterial(compiler);
		RequireAllVariantsCompile(compiler);

		// One shared march, converted afterwards.
		const String code = compiler.GetPixelShaderCode(PixelShaderType::Forward);
		CHECK(Contains(code, "float4 ComputeSSR("));
		CHECK(Contains(code, "float4 SceneColorSampleToLinear(float4 encoded)"));
	}
}

TEST_CASE("Graphs without the linear option get none of its code", "[material_compiler][water]")
{
	MaterialCompilerHlsl compiler;
	compiler.SetLit(true);
	compiler.SetTranslucent(true);

	REQUIRE(compiler.AddSceneColor(IndexNone) != IndexNone);
	REQUIRE(compiler.AddScreenSpaceReflection(IndexNone, IndexNone, IndexNone) != IndexNone);

	CompileMaterial(compiler);

	for (const PixelShaderType type : { PixelShaderType::Forward, PixelShaderType::GBuffer, PixelShaderType::ShadowMap, PixelShaderType::UI })
	{
		const String code = compiler.GetPixelShaderCode(type);
		CHECK_FALSE(Contains(code, "LoadSceneColorLinear"));
		CHECK_FALSE(Contains(code, "SceneColorSampleToLinear"));
	}
}

#endif
