// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "material_shader_build.h"

#include "base/chunk_reader.h"
#include "base/chunk_writer.h"
#include "base/task_system.h"
#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "graphics/material.h"
#include "graphics/material_compiler_hlsl.h"
#include "graphics/shader_build_info.h"
#include "graphics/shader_compiler.h"
#include "log/default_log_levels.h"
#include "material_graph/material_graph.h"
#include "material_graph/material_graph_hash.h"
#include "material_graph/material_node.h"

namespace mmo
{
	namespace
	{
		constexpr uint32 VertexShaderTypeCount = 6;
		constexpr uint32 PixelShaderTypeCount = 4;
	}

	MaterialShaderBuild::MaterialShaderBuild(ShaderCompiler& compiler)
		: m_compiler(compiler)
	{
	}

	MaterialShaderBuild::~MaterialShaderBuild() = default;

	bool MaterialShaderBuild::Begin(const std::string_view name, const MaterialGraph& graph)
	{
		if (!graph.HasRootNode())
		{
			WLOG("Material " << name << ": graph has no root node, can't build shaders");
			return false;
		}

		m_functions.clear();
		if (!CollectFunctionHashes(graph, m_functions))
		{
			WLOG("Material " << name << ": a material function is missing, can't build shaders");
			return false;
		}

		// Compile into a scratch material: only the platform's shaders are taken over.
		m_generator = std::make_unique<MaterialCompilerHlsl>();
		graph.Compile(*m_generator);

		m_scratch = std::make_unique<Material>(name);
		m_inputs = m_generator->BeginCompile(*m_scratch);
		m_outputs.assign(m_inputs.size(), ShaderCompileResult());
		return true;
	}

	void MaterialShaderBuild::CompileVariant(const size_t index)
	{
		m_compiler.Compile(m_inputs[index], m_outputs[index]);
	}

	MaterialShaderBuildResult BuildMaterialShaders(Material& material, const MaterialGraph& graph, ShaderCompiler& compiler)
	{
		MaterialShaderBuild build(compiler);
		if (!build.Begin(material.GetName(), graph))
		{
			return {};
		}

		// Together where possible: compiling takes nearly all of the time.
		const size_t variants = build.GetVariantCount();
		TaskSystem::Get().ParallelFor(variants, compiler.IsThreadSafe() ? 1 : variants, [&build](const size_t begin, const size_t end)
		{
			for (size_t i = begin; i < end; ++i)
			{
				build.CompileVariant(i);
			}
		});

		return build.Finish(material, graph);
	}

	MaterialShaderBuildResult MaterialShaderBuild::Finish(Material& material, const MaterialGraph& graph)
	{
		MaterialShaderBuildResult result;

		const Material& scratch = *m_scratch;
		m_generator->FinishCompile(m_compiler.GetPlatform(), m_outputs);

		// Texture slots are assigned by the compiler, so the shaders only fit the stored
		// texture list if the graph still produces the same one.
		if (scratch.GetTextureFiles() != material.GetTextureFiles())
		{
			WLOG("Material " << material.GetName() << ": the graph produces a different texture list than the material stores; it needs to be resaved in the editor");
			return result;
		}

		const std::string_view platform = m_compiler.GetPlatform();

		for (uint32 i = 0; i < VertexShaderTypeCount; ++i)
		{
			const auto type = static_cast<VertexShaderType>(i);
			const auto code = scratch.GetVertexShaderCode(platform, type);
			std::vector<uint8> copy(code.begin(), code.end());
			if (copy.empty())
			{
				result.failedVariants.push_back("VS" + std::to_string(i));
			}
			material.SetVertexShaderCode(platform, type, copy);
		}

		for (uint32 i = 0; i < PixelShaderTypeCount; ++i)
		{
			const auto type = static_cast<PixelShaderType>(i);
			const auto code = scratch.GetPixelShaderCode(platform, type);
			std::vector<uint8> copy(code.begin(), code.end());
			if (copy.empty())
			{
				result.failedVariants.push_back("PS" + std::to_string(i));
			}
			material.SetPixelShaderCode(platform, type, copy);
		}

		RecordShaderBuildInfo(material, graph, platform, std::move(m_functions));

		result.cookable = true;
		return result;
	}

	void RecordShaderBuildInfo(Material& material, const MaterialGraph& graph, const std::string_view platform, std::vector<FunctionHash> functions)
	{
		const SHA1Hash graphHash = ComputeGraphHash(graph);

		ShaderBuildInfo info;
		info.graphHash = graphHash;
		info.generatorVersion = material_compiler_version::Generator;
		info.backendVersion = material_compiler_version::GetBackendVersion(platform);
		info.functions = std::move(functions);
		material.SetShaderBuildInfo(platform, std::move(info));
		material.SetGraphHash(graphHash);
	}

	bool IsMaterialShaderBuildCurrent(const Material& material, const MaterialGraph& graph, const std::string_view platform)
	{
		const ShaderBuildInfo* info = material.GetShaderBuildInfo(platform);
		if (!info)
		{
			return false;
		}

		std::vector<FunctionHash> functions;
		if (!CollectFunctionHashes(graph, functions))
		{
			return false;
		}

		return IsShaderBuildCurrent(*info, platform, ComputeGraphHash(graph), functions);
	}

	bool ReadMaterialGraphChunk(const std::span<const uint8> hmatBytes, std::vector<uint8>& outGraphChunk)
	{
		bool found = false;
		std::vector<uint8> chunk;

		const auto* hmatBegin = reinterpret_cast<const char*>(hmatBytes.data());
		io::MemorySource source(hmatBegin, hmatBegin + hmatBytes.size());
		io::Reader reader(source);

		ChunkReader chunkReader(true);
		chunkReader.AddChunkHandler(*ChunkMagic({ 'G', 'R', 'P', 'H' }), false, [&chunk, &found](io::Reader& chunkStream, uint32, const uint32 size) -> bool
		{
			chunk.resize(size);
			found = true;
			return size == 0 || (chunkStream >> io::read_range(chunk.begin(), chunk.end()));
		});

		if (!chunkReader.Read(reader) || !found)
		{
			return false;
		}

		outGraphChunk = std::move(chunk);
		return true;
	}

	bool LoadMaterialGraph(const std::span<const uint8> graphChunk, MaterialGraph& outGraph)
	{
		outGraph.GetNodeRegistry()->RegisterNodeType(MaterialNode::GetStaticTypeInfo());
		outGraph.CreateNode<MaterialNode>(true);

		ExecutableMaterialGraphLoadContext context;
		const auto* chunkBegin = reinterpret_cast<const char*>(graphChunk.data());
		io::MemorySource source(chunkBegin, chunkBegin + graphChunk.size());
		io::Reader reader(source);
		return outGraph.Deserialize(reader, context) && context.PerformAfterLoadActions();
	}
}
