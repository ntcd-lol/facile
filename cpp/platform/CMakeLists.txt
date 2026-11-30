add_library(facile_platform
  src/platform.cpp
)
target_include_directories(facile_platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(facile_platform PUBLIC facile_core)
