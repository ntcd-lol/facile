add_library(facile_renderer
  src/renderer.cpp
)
target_include_directories(facile_renderer PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

find_package(Vulkan REQUIRED)

# SDL3 is shipped with Vulkan SDK on Windows in this environment; also honor standalone SDL3.
if(DEFINED ENV{VULKAN_SDK})
  list(APPEND CMAKE_PREFIX_PATH "$ENV{VULKAN_SDK}")
  list(APPEND CMAKE_PREFIX_PATH "$ENV{VULKAN_SDK}/cmake")
endif()
if(DEFINED ENV{SDL3_DIR})
  list(APPEND CMAKE_PREFIX_PATH "$ENV{SDL3_DIR}")
endif()
find_package(SDL3 REQUIRED)

target_link_libraries(facile_renderer
  PUBLIC
    facile_core
    Vulkan::Vulkan
    SDL3::SDL3
)

add_executable(facile_renderer_demo
  examples/renderer_demo.cpp
)
target_link_libraries(facile_renderer_demo PRIVATE facile_renderer)
