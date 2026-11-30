add_library(facile_client
  src/client.cpp
)
target_include_directories(facile_client PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(facile_client PUBLIC facile_core facile_world facile_protocol facile_platform)
