#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "facile/renderer/draw_list.hpp"

#include <vulkan/vulkan.h>

struct SDL_Window;

namespace facile::renderer {

struct UiVertex {
  float position[2]; // clip space
  float uv[2];       // texture space, v = 0 at the top row
  float color[4];
};

struct UiBatch {
  std::uint32_t texture_id = 0;
  std::uint32_t first_vertex = 0;
  std::uint32_t vertex_count = 0;
};

struct UiDrawList {
  std::vector<UiVertex> vertices;
  std::vector<UiBatch> batches;
};

// Optimized Vulkan + SDL3 renderer scaffold.
// Ownership/lifetime: Renderer is non-copyable; shutdown() destroys GPU objects in reverse order.
class Renderer {
public:
  struct Config {
    std::string title = "facile";
    int width = 1280;
    int height = 720;
    bool vsync = true;
    bool enable_validation = false;
    std::uint32_t max_frames_in_flight = 2;
    // Debug draw used to validate the graphics pipeline; off by default so game frames stay clean.
    bool draw_test_triangle = false;
    // Horizon controller-core integration target: render extraction/consumes snapshots; this renderer owns GPU thread affinity.
  };

  explicit Renderer(Config config = {});
  ~Renderer();

  Renderer(const Renderer&) = delete;
  Renderer& operator=(const Renderer&) = delete;

  bool init();
  void shutdown();

  // Poll SDL events; returns false on quit. `out_resized` set when window size changes.
  bool poll_events(bool& out_resized);

  // Clear + present. Returns false if swapchain needs recreate.
  bool render_clear(float r, float g, float b, float a, bool draw_test_geometry = false);

  // Clear + present the embedded triangle pipeline. Intended for smoke tests and demos.
  bool render_triangle();

  // Upload a presentation-built draw list and present it with the same pipeline.
  bool upload_vertices(const std::vector<DrawVertex>& vertices);
  bool render_draw_list(const DrawList& list);

  // Textured UI path used by the main menu. Slots are stable across resizes.
  bool upload_rgba_texture(std::uint32_t slot, const std::uint8_t* rgba,
                           std::uint32_t width, std::uint32_t height);
  bool render_ui(const UiDrawList& list);
  bool render_world_ui(const DrawList& world, const UiDrawList& ui, const Mat4& mvp);

  // Recreate swapchain after resize.
  bool recreate_swapchain();

  [[nodiscard]] bool initialized() const { return initialized_; }
  [[nodiscard]] SDL_Window* window() const { return window_; }
  [[nodiscard]] const Config& config() const { return config_; }
  [[nodiscard]] std::uint32_t width() const { return width_; }
  [[nodiscard]] std::uint32_t height() const { return height_; }

  // Accessors for future optimized draw path.
  [[nodiscard]] VkDevice device() const { return device_; }
  [[nodiscard]] VkPhysicalDevice physical_device() const { return physical_device_; }
  [[nodiscard]] VkQueue graphics_queue() const { return graphics_queue_; }
  [[nodiscard]] VkRenderPass render_pass() const { return render_pass_; }
  [[nodiscard]] VkCommandPool command_pool() const { return command_pool_; }

private:
  bool create_instance();
  bool create_surface();
  bool pick_physical_device();
  bool create_device();
  bool create_swapchain();
  void destroy_swapchain();
  bool create_render_pass();
  bool create_graphics_pipeline();
  void destroy_graphics_pipeline();
  bool create_vertex_buffer();
  void destroy_vertex_buffer();
  bool render_frame(float r, float g, float b, float a, bool draw_test_geometry,
                    const UiDrawList* ui, const Mat4& mvp);
  bool create_ui_resources();
  bool create_ui_pipeline();
  void destroy_ui_pipeline();
  void destroy_ui_resources();
  bool upload_ui_vertices(const UiDrawList& list);
  bool create_framebuffers();
  bool create_command_pool_and_buffers();
  bool create_sync_objects();
  void cleanup_swapchain();

  Config config_;
  SDL_Window* window_ = nullptr;
  bool initialized_ = false;

  std::uint32_t width_ = 0;
  std::uint32_t height_ = 0;

  VkInstance instance_ = VK_NULL_HANDLE;
  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
  VkDevice device_ = VK_NULL_HANDLE;
  VkQueue graphics_queue_ = VK_NULL_HANDLE;
  std::uint32_t graphics_family_ = 0;

  VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
  VkFormat swapchain_format_ = VK_FORMAT_UNDEFINED;
  VkExtent2D swapchain_extent_{};
  std::vector<VkImage> swapchain_images_;
  std::vector<VkImageView> swapchain_image_views_;
  std::vector<VkFramebuffer> framebuffers_;
  VkRenderPass render_pass_ = VK_NULL_HANDLE;
  VkImage depth_image_ = VK_NULL_HANDLE;
  VkDeviceMemory depth_memory_ = VK_NULL_HANDLE;
  VkImageView depth_view_ = VK_NULL_HANDLE;
  VkFormat depth_format_ = VK_FORMAT_D32_SFLOAT;

  VkShaderModule vertex_shader_ = VK_NULL_HANDLE;
  VkShaderModule fragment_shader_ = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
  VkPipeline graphics_pipeline_ = VK_NULL_HANDLE;
  VkBuffer vertex_buffer_ = VK_NULL_HANDLE;
  VkDeviceMemory vertex_memory_ = VK_NULL_HANDLE;
  std::uint32_t vertex_count_ = 0;

  struct BoundTexture {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
  };
  static constexpr std::uint32_t kMaxUiTextures = 16;
  std::vector<BoundTexture> ui_textures_;
  std::vector<VkDescriptorSet> ui_descriptor_sets_;
  VkDescriptorSetLayout ui_descriptor_layout_ = VK_NULL_HANDLE;
  VkDescriptorPool ui_descriptor_pool_ = VK_NULL_HANDLE;
  VkSampler ui_sampler_ = VK_NULL_HANDLE;
  VkShaderModule ui_vertex_shader_ = VK_NULL_HANDLE;
  VkShaderModule ui_fragment_shader_ = VK_NULL_HANDLE;
  VkPipelineLayout ui_pipeline_layout_ = VK_NULL_HANDLE;
  VkPipeline ui_pipeline_ = VK_NULL_HANDLE;
  VkBuffer ui_vertex_buffer_ = VK_NULL_HANDLE;
  VkDeviceMemory ui_vertex_memory_ = VK_NULL_HANDLE;

  VkCommandPool command_pool_ = VK_NULL_HANDLE;
  std::vector<VkCommandBuffer> command_buffers_;

  std::vector<VkSemaphore> image_available_;
  std::vector<VkSemaphore> render_finished_;
  std::vector<VkFence> in_flight_;
  std::uint32_t current_frame_ = 0;
};

} // namespace facile::renderer
