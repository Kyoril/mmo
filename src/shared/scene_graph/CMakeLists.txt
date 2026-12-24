
# Add shared graphics library
add_lib(scene_graph)
target_link_libraries(scene_graph base)

# Compute shaders that build the vertices of particles. Direct3D only, see particle_geometry.h.
if (WIN32)
	file(GLOB d3d11_cs_shaders "shaders/CS_*.hlsl")
	file(GLOB d3d11_shader_includes "shaders/*.hlsli")

	target_sources(scene_graph PRIVATE ${d3d11_cs_shaders} ${d3d11_shader_includes})
	source_group(src\\shaders FILES ${d3d11_cs_shaders} ${d3d11_shader_includes})

	# Include files are pulled in by #include only; MSBuild must not try to compile them.
	set_source_files_properties(${d3d11_shader_includes} PROPERTIES VS_TOOL_OVERRIDE "None")

	set_source_files_properties(${d3d11_cs_shaders} PROPERTIES VS_SHADER_TYPE Compute VS_SHADER_MODEL 5.0 VS_SHADER_ENTRYPOINT main
		VS_SHADER_OUTPUT_HEADER_FILE "${CMAKE_CURRENT_LIST_DIR}/shaders/%(Filename).h" VS_SHADER_OBJECT_FILE_NAME "$(IntDir)%(Filename).cso"
		VS_SHADER_VARIABLE_NAME "g_%(Filename)")
endif()

# Put the library into the shared solution folder
set_property(TARGET scene_graph PROPERTY FOLDER "shared")
