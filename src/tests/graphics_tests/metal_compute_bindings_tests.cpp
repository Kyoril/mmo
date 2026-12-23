// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#ifdef __APPLE__

#include "catch.hpp"

#include <string_view>
#include <vector>

#include "graphics/graphics_device.h"
#include "graphics/render_texture.h"
#include "graphics/texture_array.h"
#include "msl_cross/metal_shader_blob.h"

using namespace mmo;

namespace
{
	constexpr std::string_view computeSource = R"(
		#include <metal_stdlib>
		using namespace metal;
		kernel void main0(constant float4& Value [[buffer(0)]], texture2d_array<float> Input [[texture(0)]],
			texture2d_array<float, access::write> Output [[texture(16)]], uint3 id [[thread_position_in_grid]])
		{
			Output.write(Value + Input.read(id.xy, id.z), id.xy, id.z);
		})";

	constexpr std::string_view vertexSource = R"(
		#include <metal_stdlib>
		using namespace metal;
		struct Out { float4 position [[position]]; };
		vertex Out main0(uint id [[vertex_id]])
		{
			Out result;
			result.position = float4(id == 1 ? 3.0 : -1.0, id == 2 ? 3.0 : -1.0, 0.5, 1.0);
			return result;
		})";

	constexpr std::string_view pixelSource = R"(
		#include <metal_stdlib>
		using namespace metal;
		fragment float4 main0(float4 position [[position]], texture2d_array<float> Input [[texture(0)]])
		{
			return Input.read(uint2(position.xy), 0);
		})";

	ShaderPtr CreateShader(GraphicsDevice& device, const ShaderType type, const metal_shader_blob::Stage stage, const std::string_view source, const uint32 threads = 1)
	{
		const std::vector<uint8> blob = metal_shader_blob::Pack(stage, source, threads, threads, 1);
		return device.CreateShader(type, blob.data(), blob.size());
	}
}

// The ocean simulation binds its constants once and clears the compute bindings between its steps. D3D11
// keeps constant buffers through that; when Metal dropped them, every later step ran on zeros.
TEST_CASE("Clearing compute bindings keeps constant buffers bound", "[graphics_metal]")
{
	constexpr uint16 size = 8;

	GraphicsDeviceDesc desc;
	desc.customWindowHandle = &desc; // Only suppresses the automatic window
	GraphicsDevice& device = GraphicsDevice::CreateMetal(desc);

	// Destroyed after every resource below.
	struct DeviceGuard
	{
		~DeviceGuard()
		{
			GraphicsDevice::Destroy();
		}
	} deviceGuard;

	const ShaderPtr compute = CreateShader(device, ShaderType::ComputeShader, metal_shader_blob::Stage::Compute, computeSource, size);
	const ShaderPtr vertex = CreateShader(device, ShaderType::VertexShader, metal_shader_blob::Stage::Vertex, vertexSource);
	const ShaderPtr pixel = CreateShader(device, ShaderType::PixelShader, metal_shader_blob::Stage::Pixel, pixelSource);
	REQUIRE(compute);
	REQUIRE(vertex);
	REQUIRE(pixel);

	const float value[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
	const ConstantBufferPtr constants = device.CreateConstantBuffer(sizeof(value), value);
	const TextureArrayPtr input = device.CreateTextureArray(size, size, 1, TextureArrayFormat::RGBA32F, true, false);
	const TextureArrayPtr output = device.CreateTextureArray(size, size, 1, TextureArrayFormat::RGBA32F, true, false);
	const TextureArrayPtr intermediate = device.CreateTextureArray(size, size, 1, TextureArrayFormat::RGBA32F, true, false);
	REQUIRE(input);
	REQUIRE(output);
	REQUIRE(intermediate);

	const std::vector<uint8> zeros(size * size * sizeof(value), 0);
	input->Upload(0, zeros.data(), zeros.size());

	// Each step adds the constants to its input: output = (0 + value) + value.
	constants->BindToStage(ShaderType::ComputeShader, 0);

	compute->Set();
	input->Bind(ShaderType::ComputeShader, 0);
	intermediate->BindWritable(0);
	device.Dispatch(1, 1, 1);
	device.ClearComputeBindings();

	compute->Set();
	intermediate->Bind(ShaderType::ComputeShader, 0);
	output->BindWritable(0);
	device.Dispatch(1, 1, 1);
	device.ClearComputeBindings();

	// Copy the result into a render texture, the only kind of texture that can be read back.
	const RenderTexturePtr target = device.CreateRenderTexture("ComputeResult", size, size, RenderTextureFlags::HasColorBuffer | RenderTextureFlags::ShaderResourceView, PixelFormat::R32G32B32A32);
	REQUIRE(target);
	target->Activate();
	device.SetTopologyType(TopologyType::TriangleList);
	device.SetBlendMode(BlendMode::Opaque);
	device.SetDepthEnabled(false);
	device.SetFaceCullMode(FaceCullMode::None);
	vertex->Set();
	pixel->Set();
	output->Bind(ShaderType::PixelShader, 0);
	device.Draw(3);

	REQUIRE(target->GetPixelDataSize() == size * size * sizeof(value));
	std::vector<float> texels(size * size * 4);
	target->CopyPixelDataTo(reinterpret_cast<uint8*>(texels.data()));

	for (size_t channel = 0; channel < 4; ++channel)
	{
		CHECK(texels[channel] == Approx(2.0f * value[channel]));
		CHECK(texels[texels.size() - 4 + channel] == Approx(2.0f * value[channel]));
	}
}

#endif
