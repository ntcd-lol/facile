cmake_minimum_required(VERSION 3.20)
project(facile VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(FACILE_WARNINGS_AS_ERRORS "Treat warnings as errors" OFF)
option(FACILE_BUILD_TESTS "Build tests" ON)
option(FACILE_SANITIZERS "Enable address/undefined sanitizers in Debug (where supported)" OFF)

if(MSVC)
  add_compile_options(/W4 /permissive-)
  if(FACILE_WARNINGS_AS_ERRORS)
    add_compile_options(/WX)
  endif()
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
  if(FACILE_WARNINGS_AS_ERRORS)
    add_compile_options(-Werror)
  endif()
endif()

if(FACILE_SANITIZERS AND NOT MSVC)
  add_compile_options($<$<CONFIG:Debug>:-fsanitize=address,undefined -fno-omit-frame-pointer>)
  add_link_options($<$<CONFIG:Debug>:-fsanitize=address,undefined>)
endif()

add_library(facile_core
  core/src/version.cpp
  core/src/controller.cpp
  core/src/nbt.cpp
)
target_include_directories(facile_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)

find_package(Threads REQUIRED)
target_link_libraries(facile_core PUBLIC Threads::Threads)

add_library(facile_ui
  ui/src/image.cpp
)
target_include_directories(facile_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/ui/include)

add_subdirectory(world)
add_subdirectory(protocol)
add_subdirectory(server)
add_subdirectory(renderer)
add_subdirectory(platform)
add_subdirectory(client)

add_executable(facile_app
  app/src/main.cpp
)
target_link_libraries(facile_app PRIVATE facile_core facile_world facile_protocol facile_server facile_platform facile_client facile_renderer facile_ui)

include(CTest)
if(FACILE_BUILD_TESTS)
  add_executable(facile_core_tests
    tests/core_version_test.cpp
  )
  target_link_libraries(facile_core_tests PRIVATE facile_core)
  add_test(NAME core_version COMMAND facile_core_tests)

  add_executable(facile_controller_tests
    tests/controller_test.cpp
  )
  target_link_libraries(facile_controller_tests PRIVATE facile_core)
  add_test(NAME controller COMMAND facile_controller_tests)

  add_executable(facile_core_primitives_tests
    tests/core_primitives_test.cpp
  )
  target_link_libraries(facile_core_primitives_tests PRIVATE facile_core)
  add_test(NAME core_primitives COMMAND facile_core_primitives_tests)

  add_executable(facile_modules_tests
    tests/modules_test.cpp
  )
  target_link_libraries(facile_modules_tests PRIVATE facile_core facile_world facile_protocol facile_platform facile_client)
  add_test(NAME modules COMMAND facile_modules_tests)

  add_executable(facile_jmath_tests
    tests/jmath_test.cpp
  )
  target_link_libraries(facile_jmath_tests PRIVATE facile_core)
  add_test(NAME jmath COMMAND facile_jmath_tests)

  add_executable(facile_nbt_io_tests
    tests/nbt_io_test.cpp
  )
  target_link_libraries(facile_nbt_io_tests PRIVATE facile_core)
  add_test(NAME nbt_io COMMAND facile_nbt_io_tests)

  add_executable(facile_nbt_port_tests
    tests/nbt_port_test.cpp
  )
  target_link_libraries(facile_nbt_port_tests PRIVATE facile_core)
  add_test(NAME nbt_port COMMAND facile_nbt_port_tests)

  add_executable(facile_compression_tests
    tests/compression_test.cpp
  )
  target_link_libraries(facile_compression_tests PRIVATE facile_world)
  add_test(NAME compression COMMAND facile_compression_tests)

  add_executable(facile_region_tests
    tests/region_test.cpp
  )
  target_link_libraries(facile_region_tests PRIVATE facile_world)
  add_test(NAME region COMMAND facile_region_tests)

  add_executable(facile_world_save_tests
    tests/world_save_test.cpp
  )
  target_link_libraries(facile_world_save_tests PRIVATE facile_world facile_core)
  add_test(NAME world_save COMMAND facile_world_save_tests)

  add_executable(facile_controller_backpressure_tests
    tests/controller_backpressure_test.cpp
  )
  target_link_libraries(facile_controller_backpressure_tests PRIVATE facile_core)
  add_test(NAME controller_backpressure COMMAND facile_controller_backpressure_tests)

  add_executable(facile_server_tests
    tests/server_test.cpp
  )
  target_link_libraries(facile_server_tests PRIVATE facile_server facile_core facile_world)
  add_test(NAME server COMMAND facile_server_tests)

  add_executable(facile_world_chunk_tests
    tests/world_chunk_test.cpp
  )
  target_link_libraries(facile_world_chunk_tests PRIVATE facile_world facile_core)
  add_test(NAME world_chunk COMMAND facile_world_chunk_tests)

  add_executable(facile_chunk_status_port_tests
    tests/chunk_status_port_test.cpp
  )
  target_link_libraries(facile_chunk_status_port_tests PRIVATE facile_world facile_core)
  add_test(NAME chunk_status_port COMMAND facile_chunk_status_port_tests)

  add_executable(facile_java_string_port_tests
    tests/java_string_port_test.cpp
  )
  target_link_libraries(facile_java_string_port_tests PRIVATE facile_core)
  add_test(NAME java_string_port COMMAND facile_java_string_port_tests)

  add_executable(facile_block_state_port_tests
    tests/block_state_port_test.cpp
  )
  target_link_libraries(facile_block_state_port_tests PRIVATE facile_world facile_core)
  add_test(NAME block_state_port COMMAND facile_block_state_port_tests)

  add_executable(facile_saved_paletted_port_tests
    tests/saved_paletted_port_test.cpp
  )
  target_link_libraries(facile_saved_paletted_port_tests PRIVATE facile_world facile_core)
  add_test(NAME saved_paletted_port COMMAND facile_saved_paletted_port_tests)

  add_executable(facile_heightmap_port_tests
    tests/heightmap_port_test.cpp
  )
  target_link_libraries(facile_heightmap_port_tests PRIVATE facile_world facile_core)
  add_test(NAME heightmap_port COMMAND facile_heightmap_port_tests)

  add_executable(facile_renderer_scaffold_tests
    tests/renderer_scaffold_test.cpp
  )
  target_link_libraries(facile_renderer_scaffold_tests PRIVATE facile_renderer facile_core)
  add_test(NAME renderer_scaffold COMMAND facile_renderer_scaffold_tests)

  add_executable(facile_renderer_pipeline_tests
    tests/renderer_pipeline_test.cpp
  )
  target_link_libraries(facile_renderer_pipeline_tests PRIVATE facile_renderer facile_core)
  add_test(NAME renderer_pipeline COMMAND facile_renderer_pipeline_tests)

  add_executable(facile_vec3_tests
    tests/vec3_test.cpp
  )
  target_link_libraries(facile_vec3_tests PRIVATE facile_core)
  add_test(NAME vec3 COMMAND facile_vec3_tests)

  add_executable(facile_chunk_map_tests
    tests/chunk_map_test.cpp
  )
  target_link_libraries(facile_chunk_map_tests PRIVATE facile_world facile_core)
  add_test(NAME chunk_map COMMAND facile_chunk_map_tests)

  add_executable(facile_random_port_tests
    tests/random_port_test.cpp
  )
  target_link_libraries(facile_random_port_tests PRIVATE facile_core)
  add_test(NAME random_port COMMAND facile_random_port_tests)

  add_executable(facile_ticks_port_tests
    tests/ticks_port_test.cpp
  )
  target_link_libraries(facile_ticks_port_tests PRIVATE facile_core)
  add_test(NAME ticks_port COMMAND facile_ticks_port_tests)

  add_executable(facile_traversal_port_tests
    tests/traversal_port_test.cpp
  )
  target_link_libraries(facile_traversal_port_tests PRIVATE facile_core)
  add_test(NAME traversal_port COMMAND facile_traversal_port_tests)

  add_executable(facile_sweep_port_tests
    tests/sweep_port_test.cpp
  )
  target_link_libraries(facile_sweep_port_tests PRIVATE facile_core)
  add_test(NAME sweep_port COMMAND facile_sweep_port_tests)

  add_executable(facile_shape_port_tests
    tests/shape_port_test.cpp
  )
  target_link_libraries(facile_shape_port_tests PRIVATE facile_core)
  add_test(NAME shape_port COMMAND facile_shape_port_tests)

  add_executable(facile_block_box_iter_port_tests
    tests/block_box_iter_port_test.cpp
  )
  target_link_libraries(facile_block_box_iter_port_tests PRIVATE facile_core)
  add_test(NAME block_box_iter_port COMMAND facile_block_box_iter_port_tests)

  add_executable(facile_md5_port_tests
    tests/md5_port_test.cpp
  )
  target_link_libraries(facile_md5_port_tests PRIVATE facile_core)
  add_test(NAME md5_port COMMAND facile_md5_port_tests)

  add_executable(facile_xoroshiro_port_tests
    tests/xoroshiro_port_test.cpp
  )
  target_link_libraries(facile_xoroshiro_port_tests PRIVATE facile_core)
  add_test(NAME xoroshiro_port COMMAND facile_xoroshiro_port_tests)

  add_executable(facile_worldgen_port_tests
    tests/worldgen_port_test.cpp
  )
  target_link_libraries(facile_worldgen_port_tests PRIVATE facile_core)
  add_test(NAME worldgen_port COMMAND facile_worldgen_port_tests)

  add_executable(facile_packed_storage_port_tests
    tests/packed_storage_port_test.cpp
  )
  target_link_libraries(facile_packed_storage_port_tests PRIVATE facile_core)
  add_test(NAME packed_storage_port COMMAND facile_packed_storage_port_tests)

  add_executable(facile_paletted_port_tests
    tests/paletted_port_test.cpp
  )
  target_link_libraries(facile_paletted_port_tests PRIVATE facile_core)
  add_test(NAME paletted_port COMMAND facile_paletted_port_tests)

  add_executable(facile_snapshot_tests
    tests/snapshot_test.cpp
  )
  target_link_libraries(facile_snapshot_tests PRIVATE facile_core)
  add_test(NAME snapshot COMMAND facile_snapshot_tests)

  add_executable(facile_message_queue_tests
    tests/message_queue_test.cpp
  )
  target_link_libraries(facile_message_queue_tests PRIVATE facile_core)
  add_test(NAME message_queue COMMAND facile_message_queue_tests)

  add_executable(facile_single_player_loop_tests
    tests/single_player_loop_test.cpp
  )
  target_link_libraries(facile_single_player_loop_tests PRIVATE facile_server)
  add_test(NAME single_player_loop COMMAND facile_single_player_loop_tests)
  # The controller/worker determinism run generates 9 chunks on 120 ticks twice.
  # That is fast optimized but takes several minutes in Debug, so give it room
  # instead of looking like a hang.
  set_tests_properties(single_player_loop PROPERTIES TIMEOUT 900 LABELS slow)

  add_executable(facile_draw_list_tests
    tests/draw_list_test.cpp
  )
  target_link_libraries(facile_draw_list_tests PRIVATE facile_renderer)
  add_test(NAME draw_list COMMAND facile_draw_list_tests)

  add_executable(facile_generation_port_tests
    tests/generation_port_test.cpp
  )
  target_link_libraries(facile_generation_port_tests PRIVATE facile_world facile_core)
  add_test(NAME generation_port COMMAND facile_generation_port_tests)

  # Parallel Rust-file ports produced by the multi-agent wave.
  add_executable(facile_noise_volume_port_tests tests/noise_volume_port_test.cpp)
  target_link_libraries(facile_noise_volume_port_tests PRIVATE facile_core)
  add_test(NAME noise_volume_port COMMAND facile_noise_volume_port_tests)

  add_executable(facile_random_hash_port_tests tests/random_hash_port_test.cpp)
  target_link_libraries(facile_random_hash_port_tests PRIVATE facile_core)
  add_test(NAME random_hash_port COMMAND facile_random_hash_port_tests)

  add_executable(facile_density_arithmetic_port_tests tests/density_arithmetic_port_test.cpp)
  target_link_libraries(facile_density_arithmetic_port_tests PRIVATE facile_core)
  add_test(NAME density_arithmetic_port COMMAND facile_density_arithmetic_port_tests)

  add_executable(facile_packet_handshake_port_tests tests/packet_handshake_port_test.cpp)
  target_link_libraries(facile_packet_handshake_port_tests PRIVATE facile_protocol facile_core)
  add_test(NAME packet_handshake_port COMMAND facile_packet_handshake_port_tests)

  add_executable(facile_density_interval_port_tests tests/density_interval_port_test.cpp)
  target_link_libraries(facile_density_interval_port_tests PRIVATE facile_core)
  add_test(NAME density_interval_port COMMAND facile_density_interval_port_tests)

  add_executable(facile_item_cooldowns_port_tests tests/item_cooldowns_port_test.cpp)
  target_link_libraries(facile_item_cooldowns_port_tests PRIVATE facile_world facile_core)
  add_test(NAME item_cooldowns_port COMMAND facile_item_cooldowns_port_tests)

  add_executable(facile_tick_generation_port_tests tests/tick_generation_port_test.cpp)
  target_link_libraries(facile_tick_generation_port_tests PRIVATE facile_core)
  add_test(NAME tick_generation_port COMMAND facile_tick_generation_port_tests)

  add_executable(facile_density_power_port_tests tests/density_power_port_test.cpp)
  target_link_libraries(facile_density_power_port_tests PRIVATE facile_core)
  add_test(NAME density_power_port COMMAND facile_density_power_port_tests)

  add_executable(facile_powder_snow_collision_port_tests tests/powder_snow_collision_port_test.cpp)
  target_link_libraries(facile_powder_snow_collision_port_tests PRIVATE facile_world facile_core)
  add_test(NAME powder_snow_collision_port COMMAND facile_powder_snow_collision_port_tests)

  add_executable(facile_tick_heap_port_tests tests/tick_heap_port_test.cpp)
  target_link_libraries(facile_tick_heap_port_tests PRIVATE facile_core)
  add_test(NAME tick_heap_port COMMAND facile_tick_heap_port_tests)

  add_executable(facile_density_slice_port_tests tests/density_slice_port_test.cpp)
  target_link_libraries(facile_density_slice_port_tests PRIVATE facile_core)
  add_test(NAME density_slice_port COMMAND facile_density_slice_port_tests)

  add_executable(facile_packet_status_port_tests tests/packet_status_port_test.cpp)
  target_link_libraries(facile_packet_status_port_tests PRIVATE facile_protocol facile_core)
  add_test(NAME packet_status_port COMMAND facile_packet_status_port_tests)

  add_executable(facile_density_spline_port_tests tests/density_spline_port_test.cpp)
  target_link_libraries(facile_density_spline_port_tests PRIVATE facile_core)
  add_test(NAME density_spline_port COMMAND facile_density_spline_port_tests)

  add_executable(facile_density_cache_port_tests tests/density_cache_port_test.cpp)
  target_link_libraries(facile_density_cache_port_tests PRIVATE facile_core)
  add_test(NAME density_cache_port COMMAND facile_density_cache_port_tests)

  add_executable(facile_carving_ellipsoid_port_tests tests/carving_ellipsoid_port_test.cpp)
  target_link_libraries(facile_carving_ellipsoid_port_tests PRIVATE facile_core)
  add_test(NAME carving_ellipsoid_port COMMAND facile_carving_ellipsoid_port_tests)

  add_executable(facile_item_stack_storage_port_tests tests/item_stack_storage_port_test.cpp)
  target_link_libraries(facile_item_stack_storage_port_tests PRIVATE facile_world facile_core)
  add_test(NAME item_stack_storage_port COMMAND facile_item_stack_storage_port_tests)

  add_executable(facile_fluid_shape_port_tests tests/fluid_shape_port_test.cpp)
  target_link_libraries(facile_fluid_shape_port_tests PRIVATE facile_world facile_core)
  add_test(NAME fluid_shape_port COMMAND facile_fluid_shape_port_tests)

  add_executable(facile_text_component_port_tests tests/text_component_port_test.cpp)
  target_link_libraries(facile_text_component_port_tests PRIVATE facile_core)
  add_test(NAME text_component_port COMMAND facile_text_component_port_tests)

  add_executable(facile_interaction_shapes_port_tests tests/interaction_shapes_port_test.cpp)
  target_link_libraries(facile_interaction_shapes_port_tests PRIVATE facile_world facile_core)
  add_test(NAME interaction_shapes_port COMMAND facile_interaction_shapes_port_tests)

  add_executable(facile_fluid_occupancy_port_tests tests/fluid_occupancy_port_test.cpp)
  target_link_libraries(facile_fluid_occupancy_port_tests PRIVATE facile_world facile_core)
  add_test(NAME fluid_occupancy_port COMMAND facile_fluid_occupancy_port_tests)

  add_executable(facile_biome_seed_hash_port_tests tests/biome_seed_hash_port_test.cpp)
  target_link_libraries(facile_biome_seed_hash_port_tests PRIVATE facile_core)
  add_test(NAME biome_seed_hash_port COMMAND facile_biome_seed_hash_port_tests)

  add_executable(facile_item_durability_port_tests tests/item_durability_port_test.cpp)
  target_link_libraries(facile_item_durability_port_tests PRIVATE facile_world facile_core)
  add_test(NAME item_durability_port COMMAND facile_item_durability_port_tests)

  add_executable(facile_geometry_border_port_tests tests/geometry_border_port_test.cpp)
  target_link_libraries(facile_geometry_border_port_tests PRIVATE facile_core)
  add_test(NAME geometry_border_port COMMAND facile_geometry_border_port_tests)

  add_executable(facile_noise_stack_port_tests tests/noise_stack_port_test.cpp)
  target_link_libraries(facile_noise_stack_port_tests PRIVATE facile_core)
  add_test(NAME noise_stack_port COMMAND facile_noise_stack_port_tests)

  add_executable(facile_hash_ops_port_tests tests/hash_ops_port_test.cpp)
  target_link_libraries(facile_hash_ops_port_tests PRIVATE facile_protocol facile_core)
  add_test(NAME hash_ops_port COMMAND facile_hash_ops_port_tests)

  add_executable(facile_buf_codec_port_tests tests/buf_codec_port_test.cpp)
  target_link_libraries(facile_buf_codec_port_tests PRIVATE facile_protocol facile_core)
  add_test(NAME buf_codec_port COMMAND facile_buf_codec_port_tests)

  add_executable(facile_food_properties_port_tests tests/food_properties_port_test.cpp)
  target_link_libraries(facile_food_properties_port_tests PRIVATE facile_world facile_core)
  add_test(NAME food_properties_port COMMAND facile_food_properties_port_tests)

  add_executable(facile_random_owner_port_tests tests/random_owner_port_test.cpp)
  target_link_libraries(facile_random_owner_port_tests PRIVATE facile_core)
  add_test(NAME random_owner_port COMMAND facile_random_owner_port_tests)

  add_executable(facile_density_rounding_port_tests tests/density_rounding_port_test.cpp)
  target_link_libraries(facile_density_rounding_port_tests PRIVATE facile_core)
  add_test(NAME density_rounding_port COMMAND facile_density_rounding_port_tests)

  add_executable(facile_tick_index_port_tests tests/tick_index_port_test.cpp)
  target_link_libraries(facile_tick_index_port_tests PRIVATE facile_core)
  add_test(NAME tick_index_port COMMAND facile_tick_index_port_tests)

  add_executable(facile_noise_simplex_port_tests tests/noise_simplex_port_test.cpp)
  target_link_libraries(facile_noise_simplex_port_tests PRIVATE facile_core)
  add_test(NAME noise_simplex_port COMMAND facile_noise_simplex_port_tests)

  add_executable(facile_density_interpolation_port_tests tests/density_interpolation_port_test.cpp)
  target_link_libraries(facile_density_interpolation_port_tests PRIVATE facile_core)
  add_test(NAME density_interpolation_port COMMAND facile_density_interpolation_port_tests)

  add_executable(facile_random_ordered_port_tests tests/random_ordered_port_test.cpp)
  target_link_libraries(facile_random_ordered_port_tests PRIVATE facile_core)
  add_test(NAME random_ordered_port COMMAND facile_random_ordered_port_tests)

  add_executable(facile_noise_normal_port_tests tests/noise_normal_port_test.cpp)
  target_link_libraries(facile_noise_normal_port_tests PRIVATE facile_core)
  add_test(NAME noise_normal_port COMMAND facile_noise_normal_port_tests)

  add_executable(facile_density_selection_port_tests tests/density_selection_port_test.cpp)
  target_link_libraries(facile_density_selection_port_tests PRIVATE facile_core)
  add_test(NAME density_selection_port COMMAND facile_density_selection_port_tests)

  add_executable(facile_noise_perlin_port_tests tests/noise_perlin_port_test.cpp)
  target_link_libraries(facile_noise_perlin_port_tests PRIVATE facile_core)
  add_test(NAME noise_perlin_port COMMAND facile_noise_perlin_port_tests)

  add_executable(facile_terrain_density_port_tests tests/terrain_density_port_test.cpp)
  target_link_libraries(facile_terrain_density_port_tests PRIVATE facile_core)
  add_test(NAME terrain_density_port COMMAND facile_terrain_density_port_tests)

  add_executable(facile_menu_scene_tests tests/menu_scene_test.cpp)
  target_link_libraries(facile_menu_scene_tests PRIVATE facile_ui)
  add_test(NAME menu_scene COMMAND facile_menu_scene_tests)

  add_executable(facile_border_render_port_tests tests/border_render_port_test.cpp)
  target_link_libraries(facile_border_render_port_tests PRIVATE facile_renderer)
  add_test(NAME border_render_port COMMAND facile_border_render_port_tests)
  add_executable(facile_shader_pack_runtime_port_tests tests/shader_pack_runtime_port_test.cpp)
  target_link_libraries(facile_shader_pack_runtime_port_tests PRIVATE facile_renderer)
  add_test(NAME shader_pack_runtime_port COMMAND facile_shader_pack_runtime_port_tests)

  add_executable(facile_hud_layout_port_tests tests/hud_layout_port_test.cpp)
  target_link_libraries(facile_hud_layout_port_tests PRIVATE facile_ui facile_core)
  add_test(NAME hud_layout_port COMMAND facile_hud_layout_port_tests)

  add_executable(facile_hud_animate_port_tests tests/hud_animate_port_test.cpp)
  target_link_libraries(facile_hud_animate_port_tests PRIVATE facile_ui facile_core)
  add_test(NAME hud_animate_port COMMAND facile_hud_animate_port_tests)

  add_executable(facile_screen_draw_port_tests tests/screen_draw_port_test.cpp)
  target_link_libraries(facile_screen_draw_port_tests PRIVATE facile_ui facile_core)
  add_test(NAME screen_draw_port COMMAND facile_screen_draw_port_tests)

  add_executable(facile_settings_shell_port_tests tests/settings_shell_port_test.cpp)
  target_link_libraries(facile_settings_shell_port_tests PRIVATE facile_ui)
  add_test(NAME settings_shell_port COMMAND facile_settings_shell_port_tests)

  add_executable(facile_texture_mipmap_port_tests tests/texture_mipmap_port_test.cpp)
  target_link_libraries(facile_texture_mipmap_port_tests PRIVATE facile_core)
  add_test(NAME texture_mipmap_port COMMAND facile_texture_mipmap_port_tests)

  add_executable(facile_atlas_sources_port_tests tests/atlas_sources_port_test.cpp)
  target_link_libraries(facile_atlas_sources_port_tests PRIVATE facile_core)
  add_test(NAME atlas_sources_port COMMAND facile_atlas_sources_port_tests)

  add_executable(facile_sprite_layout_port_tests tests/sprite_layout_port_test.cpp)
  target_link_libraries(facile_sprite_layout_port_tests PRIVATE facile_core)
  add_test(NAME sprite_layout_port COMMAND facile_sprite_layout_port_tests)
endif()
