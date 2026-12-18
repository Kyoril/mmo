// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#ifdef _WIN32

#include "graphics/material.h"
#include "graphics/material_compiler_hlsl.h"
#include "graphics_d3d11/shader_compiler_d3d11.h"

using namespace mmo;

namespace
{
	/// Compiles a lit material and returns its forward pixel shader source.
	String CompileLitForward(const bool translucent)
	{
		MaterialCompilerHlsl compiler;
		compiler.SetLit(true);
		compiler.SetTranslucent(translucent);

		Material material("ForwardLightingTest");
		ShaderCompilerD3D11 shaderCompiler;
		compiler.Compile(material, shaderCompiler);
		CHECK_FALSE(material.GetPixelShaderCode(PixelShaderType::Forward).empty());

		return compiler.GetPixelShaderCode(PixelShaderType::Forward);
	}

	bool Contains(const String& code, const char* text)
	{
		return code.find(text) != String::npos;
	}
}

TEST_CASE("Opaque forward ambient matches the deferred pass, metal included", "[material_compiler][forward_lighting]")
{
	const String code = CompileLitForward(false);
	CHECK(Contains(code, "float3 ambient = ambientColor * hemisphere * baseColor * ao;"));
	CHECK_FALSE(Contains(code, "(kD * diffuse) * ao"));
}

TEST_CASE("Translucent forward ambient keeps the look the world's water was tuned with", "[material_compiler][forward_lighting]")
{
	const String code = CompileLitForward(true);
	CHECK(Contains(code, "float3 ambient = (kD * diffuse) * ao;"));
	CHECK_FALSE(Contains(code, "hemisphere"));
}

#endif
