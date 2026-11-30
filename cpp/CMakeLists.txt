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

add_subdirectory(world)
add_subdirectory(protocol)
add_subdirectory(server)
add_subdirectory(renderer)
add_subdirectory(platform)
add_subdirectory(client)

add_executable(facile_app
  app/src/main.cpp
)
target_link_libraries(facile_app PRIVATE facile_core facile_world facile_protocol facile_server facile_platform facile_client facile_renderer)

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

  add_executable(facile_draw_list_tests
    tests/draw_list_test.cpp
  )
  target_link_libraries(facile_draw_list_tests PRIVATE facile_renderer)
  add_test(NAME draw_list COMMAND facile_draw_list_tests)
endif()
