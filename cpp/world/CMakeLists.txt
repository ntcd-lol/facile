add_library(facile_world
  src/compression.cpp
  src/region.cpp
  src/world.cpp
  src/level_save.cpp
)
target_include_directories(facile_world
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(facile_world PUBLIC facile_core)
