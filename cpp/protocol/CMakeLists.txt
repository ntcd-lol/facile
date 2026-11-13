add_library(facile_protocol
  src/protocol.cpp
)
target_include_directories(facile_protocol
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(facile_protocol PUBLIC facile_core)
