add_library(facile_server
  src/server.cpp
)
target_include_directories(facile_server
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(facile_server PUBLIC facile_core facile_world)
