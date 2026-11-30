#include "facile/renderer/renderer.hpp"

#include "facile/renderer/triangle_shaders.hpp"
#include "facile/renderer/ui_shaders.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>

namespace facile::renderer {
namespace {

constexpr const char* kSwapchainExtension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;

[[nodiscard]] bool check(VkResult r) { return r == VK_SUCCESS; }

[[nodiscard]] std::uint32_t find_graphics_family(VkPhysicalDevice dev) {
  std::uint32_t count = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(dev, &count, nullptr);
  std::vector<VkQueueFamilyProperties> props(count);
  vkGetPhysicalDeviceQueueFamilyProperties(dev, &count, props.data());
  for (std::uint32_t i = 0; i < count; ++i) {
    if (props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) return i;
  }
  return std::numeric_limits<std::uint32_t>::max();
}

[[nodiscard]] bool has_extension(VkPhysicalDevice dev, const char* name) {
  std::uint32_t count = 0;
  vkEnumerateDeviceExtensionProperties(dev, nullptr, &count, nullptr);
  std::vector<VkExtensionProperties> exts(count);
  vkEnumerateDeviceExtensionProperties(dev, nullptr, &count, exts.data());
  for (const auto& e : exts) if (std::strcmp(e.extensionName, name) == 0) return true;
  return false;
}

[[nodiscard]] VkSurfaceFormatKHR choose_format(const std::vector<VkSurfaceFormatKHR>& formats) {
  for (const auto& f : formats) {
    if (f.format == VK_FORMAT_B8G8R8A8_SRGB && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) return f;
  }
  return formats.empty() ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR} : formats[0];
}

[[nodiscard]] VkPresentModeKHR choose_present(const std::vector<VkPresentModeKHR>& modes, bool vsync) {
  if (vsync) return VK_PRESENT_MODE_FIFO_KHR; // guaranteed
  // prefer mailbox for low-latency non-vsync
  for (auto m : modes) if (m == VK_PRESENT_MODE_MAILBOX_KHR) return m;
  for (auto m : modes) if (m == VK_PRESENT_MODE_IMMEDIATE_KHR) return m;
  return VK_PRESENT_MODE_FIFO_KHR;
}

using Vertex = DrawVertex;

constexpr std::uint32_t kMaxVertices = 131072;
constexpr VkDeviceSize kVertexBufferSize = static_cast<VkDeviceSize>(kMaxVertices) * sizeof(Vertex);

constexpr std::uint32_t kMaxUiVertices = 32768;
constexpr VkDeviceSize kUiVertexBufferSize = static_cast<VkDeviceSize>(kMaxUiVertices) * sizeof(UiVertex);

constexpr Vertex kTriangleVertices[] = {
    {{0.0f, -0.6f, 0.0f}, {1.0f, 0.25f, 0.18f}},
    {{0.6f, 0.6f, 0.0f}, {0.18f, 1.0f, 0.45f}},
    {{-0.6f, 0.6f, 0.0f}, {0.18f, 0.45f, 1.0f}},
};

[[nodiscard]] std::uint32_t find_memory_type(VkPhysicalDevice dev, std::uint32_t type_filter, VkMemoryPropertyFlags properties) {
  VkPhysicalDeviceMemoryProperties memory{};
  vkGetPhysicalDeviceMemoryProperties(dev, &memory);
  for (std::uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
    if ((type_filter & (1u << i)) != 0 && (memory.memoryTypes[i].propertyFlags & properties) == properties) return i;
  }
  return std::numeric_limits<std::uint32_t>::max();
}

[[nodiscard]] bool create_shader_module(VkDevice device, const std::uint32_t* code, std::size_t words, VkShaderModule& out) {
  VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
  info.codeSize = words * sizeof(std::uint32_t);
  info.pCode = code;
  return check(vkCreateShaderModule(device, &info, nullptr, &out));
}

} // namespace

Renderer::Renderer(Config config) : config_(std::move(config)) {}

Renderer::~Renderer() { shutdown(); }

bool Renderer::init() {
  if (initialized_) return true;
  if (config_.width <= 0 || config_.height <= 0 || config_.max_frames_in_flight == 0) return false;
  if (!SDL_Init(SDL_INIT_VIDEO)) return false;

  width_ = static_cast<std::uint32_t>(config_.width);
  height_ = static_cast<std::uint32_t>(config_.height);

  window_ = SDL_CreateWindow(config_.title.c_str(), config_.width, config_.height, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
  if (!window_) { SDL_Quit(); return false; }

  if (!create_instance()) { shutdown(); return false; }
  if (!create_surface()) { shutdown(); return false; }
  if (!pick_physical_device()) { shutdown(); return false; }
  if (!create_device()) { shutdown(); return false; }
  if (!create_swapchain()) { shutdown(); return false; }
  if (!create_render_pass()) { shutdown(); return false; }
  if (!create_graphics_pipeline()) { shutdown(); return false; }
  if (!create_vertex_buffer()) { shutdown(); return false; }
  if (!create_ui_resources()) { shutdown(); return false; }
  if (!create_ui_pipeline()) { shutdown(); return false; }
  if (!create_framebuffers()) { shutdown(); return false; }
  if (!create_command_pool_and_buffers()) { shutdown(); return false; }
  if (!create_sync_objects()) { shutdown(); return false; }

  initialized_ = true;
  return true;
}

bool Renderer::create_instance() {
  Uint32 ext_count = 0;
  const char* const* sdl_exts = SDL_Vulkan_GetInstanceExtensions(&ext_count);
  std::vector<const char*> extensions;
  if (sdl_exts) {
    for (Uint32 i = 0; i < ext_count; ++i) extensions.push_back(sdl_exts[i]);
  }
  // ensure surface extension
  bool has_surface = false;
  for (auto* e : extensions) if (std::strcmp(e, VK_KHR_SURFACE_EXTENSION_NAME) == 0) has_surface = true;
  if (!has_surface) extensions.push_back(VK_KHR_SURFACE_EXTENSION_NAME);

  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "facile";
  app.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
  app.pEngineName = "facile";
  app.engineVersion = VK_MAKE_VERSION(0, 1, 0);
  app.apiVersion = VK_API_VERSION_1_2;

  VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  info.pApplicationInfo = &app;
  info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
  info.ppEnabledExtensionNames = extensions.data();

  std::vector<const char*> layers;
  if (config_.enable_validation) layers.push_back("VK_LAYER_KHRONOS_validation");
  info.enabledLayerCount = static_cast<std::uint32_t>(layers.size());
  info.ppEnabledLayerNames = layers.data();

  return check(vkCreateInstance(&info, nullptr, &instance_));
}

bool Renderer::create_surface() {
  return SDL_Vulkan_CreateSurface(window_, instance_, nullptr, &surface_);
}

bool Renderer::pick_physical_device() {
  std::uint32_t count = 0;
  vkEnumeratePhysicalDevices(instance_, &count, nullptr);
  if (count == 0) return false;
  std::vector<VkPhysicalDevice> devices(count);
  vkEnumeratePhysicalDevices(instance_, &count, devices.data());

  // Prefer discrete GPU with graphics + swapchain + present support.
  VkPhysicalDevice fallback = VK_NULL_HANDLE;
  for (auto dev : devices) {
    const auto gfx = find_graphics_family(dev);
    if (gfx == std::numeric_limits<std::uint32_t>::max()) continue;
    if (!has_extension(dev, kSwapchainExtension)) continue;
    if (!SDL_Vulkan_GetPresentationSupport(instance_, dev, gfx)) continue;
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(dev, &props);
    if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) { physical_device_ = dev; graphics_family_ = gfx; return true; }
    if (fallback == VK_NULL_HANDLE) { fallback = dev; graphics_family_ = gfx; }
  }
  if (fallback != VK_NULL_HANDLE) { physical_device_ = fallback; return true; }
  return false;
}

bool Renderer::create_device() {
  float prio = 1.0f;
  VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  q.queueFamilyIndex = graphics_family_;
  q.queueCount = 1;
  q.pQueuePriorities = &prio;

  const char* dev_exts[] = {kSwapchainExtension};
  VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  info.queueCreateInfoCount = 1;
  info.pQueueCreateInfos = &q;
  info.enabledExtensionCount = 1;
  info.ppEnabledExtensionNames = dev_exts;

  if (!check(vkCreateDevice(physical_device_, &info, nullptr, &device_))) return false;
  vkGetDeviceQueue(device_, graphics_family_, 0, &graphics_queue_);
  return true;
}

bool Renderer::create_swapchain() {
  VkSurfaceCapabilitiesKHR caps;
  vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device_, surface_, &caps);

  std::uint32_t fmt_count = 0;
  vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_, &fmt_count, nullptr);
  std::vector<VkSurfaceFormatKHR> formats(fmt_count);
  vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_, &fmt_count, formats.data());
  const auto surface_format = choose_format(formats);

  std::uint32_t pm_count = 0;
  vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_, &pm_count, nullptr);
  std::vector<VkPresentModeKHR> present_modes(pm_count);
  vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_, &pm_count, present_modes.data());
  const auto present_mode = choose_present(present_modes, config_.vsync);

  VkExtent2D extent;
  if (caps.currentExtent.width != std::numeric_limits<std::uint32_t>::max()) {
    extent = caps.currentExtent;
  } else {
    extent.width = std::clamp(width_, caps.minImageExtent.width, caps.maxImageExtent.width);
    extent.height = std::clamp(height_, caps.minImageExtent.height, caps.maxImageExtent.height);
  }
  width_ = extent.width; height_ = extent.height; swapchain_extent_ = extent;

  std::uint32_t image_count = caps.minImageCount + 1;
  if (caps.maxImageCount > 0 && image_count > caps.maxImageCount) image_count = caps.maxImageCount;

  VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
  info.surface = surface_;
  info.minImageCount = image_count;
  info.imageFormat = surface_format.format;
  info.imageColorSpace = surface_format.colorSpace;
  info.imageExtent = extent;
  info.imageArrayLayers = 1;
  info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  info.preTransform = caps.currentTransform;
  info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  info.presentMode = present_mode;
  info.clipped = VK_TRUE;
  info.oldSwapchain = VK_NULL_HANDLE;

  swapchain_format_ = surface_format.format;
  if (!check(vkCreateSwapchainKHR(device_, &info, nullptr, &swapchain_))) return false;

  std::uint32_t img_count = 0;
  vkGetSwapchainImagesKHR(device_, swapchain_, &img_count, nullptr);
  swapchain_images_.resize(img_count);
  vkGetSwapchainImagesKHR(device_, swapchain_, &img_count, swapchain_images_.data());

  swapchain_image_views_.resize(img_count);
  for (std::size_t i = 0; i < img_count; ++i) {
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = swapchain_images_[i];
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = swapchain_format_;
    vi.components = {VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY};
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (!check(vkCreateImageView(device_, &vi, nullptr, &swapchain_image_views_[i]))) return false;
  }

  // Depth buffer for GPU 3D rendering.
  VkImageCreateInfo di{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  di.imageType = VK_IMAGE_TYPE_2D;
  di.format = depth_format_;
  di.extent = {swapchain_extent_.width, swapchain_extent_.height, 1};
  di.mipLevels = 1;
  di.arrayLayers = 1;
  di.samples = VK_SAMPLE_COUNT_1_BIT;
  di.tiling = VK_IMAGE_TILING_OPTIMAL;
  di.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
  di.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  di.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  if (!check(vkCreateImage(device_, &di, nullptr, &depth_image_))) return false;
  VkMemoryRequirements dreq{};
  vkGetImageMemoryRequirements(device_, depth_image_, &dreq);
  const auto dtype = find_memory_type(physical_device_, dreq.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  if (dtype == std::numeric_limits<std::uint32_t>::max()) return false;
  VkMemoryAllocateInfo dall{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  dall.allocationSize = dreq.size;
  dall.memoryTypeIndex = dtype;
  if (!check(vkAllocateMemory(device_, &dall, nullptr, &depth_memory_))) return false;
  if (!check(vkBindImageMemory(device_, depth_image_, depth_memory_, 0))) return false;
  VkImageViewCreateInfo dvi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  dvi.image = depth_image_;
  dvi.viewType = VK_IMAGE_VIEW_TYPE_2D;
  dvi.format = depth_format_;
  dvi.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
  if (!check(vkCreateImageView(device_, &dvi, nullptr, &depth_view_))) return false;
  return true;
}

void Renderer::destroy_swapchain() {
  for (auto fb : framebuffers_) if (fb) vkDestroyFramebuffer(device_, fb, nullptr);
  framebuffers_.clear();
  if (depth_view_) { vkDestroyImageView(device_, depth_view_, nullptr); depth_view_ = VK_NULL_HANDLE; }
  if (depth_image_) { vkDestroyImage(device_, depth_image_, nullptr); depth_image_ = VK_NULL_HANDLE; }
  if (depth_memory_) { vkFreeMemory(device_, depth_memory_, nullptr); depth_memory_ = VK_NULL_HANDLE; }
  for (auto v : swapchain_image_views_) if (v) vkDestroyImageView(device_, v, nullptr);
  swapchain_image_views_.clear();
  swapchain_images_.clear();
  if (swapchain_) { vkDestroySwapchainKHR(device_, swapchain_, nullptr); swapchain_ = VK_NULL_HANDLE; }
}

void Renderer::cleanup_swapchain() { destroy_swapchain(); }

bool Renderer::recreate_swapchain() {
  if (!initialized_) return false;
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(window_, &w, &h);
  if (w == 0 || h == 0) return true; // minimized; skip
  width_ = static_cast<std::uint32_t>(w); height_ = static_cast<std::uint32_t>(h);
  vkDeviceWaitIdle(device_);
  destroy_swapchain();
  if (render_pass_) { vkDestroyRenderPass(device_, render_pass_, nullptr); render_pass_ = VK_NULL_HANDLE; }
  destroy_graphics_pipeline();
  destroy_ui_pipeline();
  if (!create_swapchain()) return false;
  if (!create_render_pass()) return false;
  if (!create_graphics_pipeline()) return false;
  if (!create_ui_pipeline()) return false;
  if (!create_framebuffers()) return false;
  return true;
}

bool Renderer::create_render_pass() {
  VkAttachmentDescription attachments[2]{};
  attachments[0].format = swapchain_format_;
  attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
  attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  attachments[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

  attachments[1].format = depth_format_;
  attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
  attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

  VkAttachmentReference color_ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkAttachmentReference depth_ref{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
  VkSubpassDescription sub{};
  sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  sub.colorAttachmentCount = 1;
  sub.pColorAttachments = &color_ref;
  sub.pDepthStencilAttachment = &depth_ref;

  VkSubpassDependency dep{};
  dep.srcSubpass = VK_SUBPASS_EXTERNAL;
  dep.dstSubpass = 0;
  dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
  dep.srcAccessMask = 0;
  dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
  dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

  VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  info.attachmentCount = 2;
  info.pAttachments = attachments;
  info.subpassCount = 1;
  info.pSubpasses = &sub;
  info.dependencyCount = 1;
  info.pDependencies = &dep;

  return check(vkCreateRenderPass(device_, &info, nullptr, &render_pass_));
}

bool Renderer::create_graphics_pipeline() {
  if (!create_shader_module(device_, shaders::kTriangleVertSpv, shaders::kTriangleVertSpv_words, vertex_shader_)) return false;
  if (!create_shader_module(device_, shaders::kTriangleFragSpv, shaders::kTriangleFragSpv_words, fragment_shader_)) return false;

  VkPipelineShaderStageCreateInfo stages[2]{};
  stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = vertex_shader_;
  stages[0].pName = "main";
  stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = fragment_shader_;
  stages[1].pName = "main";

  VkVertexInputBindingDescription binding{};
  binding.binding = 0;
  binding.stride = sizeof(Vertex);
  binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

  VkVertexInputAttributeDescription attributes[2]{};
  attributes[0].location = 0;
  attributes[0].binding = 0;
  attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
  attributes[0].offset = offsetof(Vertex, position);
  attributes[1].location = 1;
  attributes[1].binding = 0;
  attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
  attributes[1].offset = offsetof(Vertex, color);

  VkPipelineVertexInputStateCreateInfo vertex_input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  vertex_input.vertexBindingDescriptionCount = 1;
  vertex_input.pVertexBindingDescriptions = &binding;
  vertex_input.vertexAttributeDescriptionCount = 2;
  vertex_input.pVertexAttributeDescriptions = attributes;

  VkPipelineInputAssemblyStateCreateInfo input_assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  input_assembly.primitiveRestartEnable = VK_FALSE;

  VkPipelineViewportStateCreateInfo viewport_state{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  viewport_state.viewportCount = 1;
  viewport_state.scissorCount = 1;

  VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.depthClampEnable = VK_FALSE;
  raster.rasterizerDiscardEnable = VK_FALSE;
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  raster.cullMode = VK_CULL_MODE_NONE;
  raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  raster.depthBiasEnable = VK_FALSE;
  raster.lineWidth = 1.0f;

  VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

  VkPipelineColorBlendAttachmentState blend_attachment{};
  blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  blend_attachment.blendEnable = VK_FALSE;

  VkPipelineColorBlendStateCreateInfo color_blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  color_blend.attachmentCount = 1;
  color_blend.pAttachments = &blend_attachment;

  VkDynamicState dynamic_states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dynamic.dynamicStateCount = 2;
  dynamic.pDynamicStates = dynamic_states;

  VkPushConstantRange push{};
  push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
  push.offset = 0;
  push.size = sizeof(float) * 16;
  VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  layout.pushConstantRangeCount = 1;
  layout.pPushConstantRanges = &push;
  if (!check(vkCreatePipelineLayout(device_, &layout, nullptr, &pipeline_layout_))) return false;

  VkPipelineDepthStencilStateCreateInfo depth_stencil{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  depth_stencil.depthTestEnable = VK_TRUE;
  depth_stencil.depthWriteEnable = VK_TRUE;
  depth_stencil.depthCompareOp = VK_COMPARE_OP_LESS;
  depth_stencil.depthBoundsTestEnable = VK_FALSE;
  depth_stencil.stencilTestEnable = VK_FALSE;

  VkGraphicsPipelineCreateInfo pipeline{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  pipeline.stageCount = 2;
  pipeline.pStages = stages;
  pipeline.pVertexInputState = &vertex_input;
  pipeline.pInputAssemblyState = &input_assembly;
  pipeline.pViewportState = &viewport_state;
  pipeline.pRasterizationState = &raster;
  pipeline.pMultisampleState = &multisample;
  pipeline.pDepthStencilState = &depth_stencil;
  pipeline.pColorBlendState = &color_blend;
  pipeline.pDynamicState = &dynamic;
  pipeline.layout = pipeline_layout_;
  pipeline.renderPass = render_pass_;
  pipeline.subpass = 0;
  return check(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr, &graphics_pipeline_));
}

void Renderer::destroy_graphics_pipeline() {
  if (device_) {
    if (graphics_pipeline_) vkDestroyPipeline(device_, graphics_pipeline_, nullptr);
    if (pipeline_layout_) vkDestroyPipelineLayout(device_, pipeline_layout_, nullptr);
    if (vertex_shader_) vkDestroyShaderModule(device_, vertex_shader_, nullptr);
    if (fragment_shader_) vkDestroyShaderModule(device_, fragment_shader_, nullptr);
  }
  graphics_pipeline_ = VK_NULL_HANDLE;
  pipeline_layout_ = VK_NULL_HANDLE;
  vertex_shader_ = VK_NULL_HANDLE;
  fragment_shader_ = VK_NULL_HANDLE;
}

bool Renderer::create_vertex_buffer() {
  vertex_count_ = static_cast<std::uint32_t>(std::size(kTriangleVertices));
  VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  buffer.size = kVertexBufferSize;
  buffer.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
  buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (!check(vkCreateBuffer(device_, &buffer, nullptr, &vertex_buffer_))) return false;

  VkMemoryRequirements requirements{};
  vkGetBufferMemoryRequirements(device_, vertex_buffer_, &requirements);
  const auto memory_type = find_memory_type(physical_device_, requirements.memoryTypeBits,
                                            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  if (memory_type == std::numeric_limits<std::uint32_t>::max()) return false;

  VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  alloc.allocationSize = requirements.size;
  alloc.memoryTypeIndex = memory_type;
  if (!check(vkAllocateMemory(device_, &alloc, nullptr, &vertex_memory_))) return false;
  if (!check(vkBindBufferMemory(device_, vertex_buffer_, vertex_memory_, 0))) return false;

  void* mapped = nullptr;
  if (!check(vkMapMemory(device_, vertex_memory_, 0, kVertexBufferSize, 0, &mapped))) return false;
  std::memcpy(mapped, kTriangleVertices, sizeof(kTriangleVertices));
  vkUnmapMemory(device_, vertex_memory_);
  return true;
}

void Renderer::destroy_vertex_buffer() {
  if (device_) {
    if (vertex_buffer_) vkDestroyBuffer(device_, vertex_buffer_, nullptr);
    if (vertex_memory_) vkFreeMemory(device_, vertex_memory_, nullptr);
  }
  vertex_buffer_ = VK_NULL_HANDLE;
  vertex_memory_ = VK_NULL_HANDLE;
  vertex_count_ = 0;
}

bool Renderer::create_ui_resources() {
  VkDescriptorSetLayoutBinding binding{};
  binding.binding = 0;
  binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  binding.descriptorCount = 1;
  binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

  VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  layout.bindingCount = 1;
  layout.pBindings = &binding;
  if (!check(vkCreateDescriptorSetLayout(device_, &layout, nullptr, &ui_descriptor_layout_))) return false;

  VkDescriptorPoolSize pool_size{};
  pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  pool_size.descriptorCount = kMaxUiTextures;
  VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pool.maxSets = kMaxUiTextures;
  pool.poolSizeCount = 1;
  pool.pPoolSizes = &pool_size;
  if (!check(vkCreateDescriptorPool(device_, &pool, nullptr, &ui_descriptor_pool_))) return false;

  ui_descriptor_sets_.resize(kMaxUiTextures);
  const std::vector<VkDescriptorSetLayout> layouts(kMaxUiTextures, ui_descriptor_layout_);
  VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  alloc.descriptorPool = ui_descriptor_pool_;
  alloc.descriptorSetCount = kMaxUiTextures;
  alloc.pSetLayouts = layouts.data();
  if (!check(vkAllocateDescriptorSets(device_, &alloc, ui_descriptor_sets_.data()))) return false;

  VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sampler.magFilter = VK_FILTER_NEAREST;
  sampler.minFilter = VK_FILTER_NEAREST;
  sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
  sampler.unnormalizedCoordinates = VK_FALSE;
  sampler.compareEnable = VK_FALSE;
  sampler.compareOp = VK_COMPARE_OP_ALWAYS;
  sampler.mipLodBias = 0.0f;
  sampler.minLod = 0.0f;
  sampler.maxLod = 0.0f;
  if (!check(vkCreateSampler(device_, &sampler, nullptr, &ui_sampler_))) return false;

  ui_textures_.resize(kMaxUiTextures);

  VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  buffer.size = kUiVertexBufferSize;
  buffer.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
  buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (!check(vkCreateBuffer(device_, &buffer, nullptr, &ui_vertex_buffer_))) return false;

  VkMemoryRequirements requirements{};
  vkGetBufferMemoryRequirements(device_, ui_vertex_buffer_, &requirements);
  const auto memory_type = find_memory_type(physical_device_, requirements.memoryTypeBits,
                                            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  if (memory_type == std::numeric_limits<std::uint32_t>::max()) return false;
  VkMemoryAllocateInfo alloc_memory{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  alloc_memory.allocationSize = requirements.size;
  alloc_memory.memoryTypeIndex = memory_type;
  if (!check(vkAllocateMemory(device_, &alloc_memory, nullptr, &ui_vertex_memory_))) return false;
  if (!check(vkBindBufferMemory(device_, ui_vertex_buffer_, ui_vertex_memory_, 0))) return false;
  return true;
}

bool Renderer::create_ui_pipeline() {
  if (!create_shader_module(device_, shaders::kUiVertSpv, shaders::kUiVertSpv_words, ui_vertex_shader_)) return false;
  if (!create_shader_module(device_, shaders::kUiFragSpv, shaders::kUiFragSpv_words, ui_fragment_shader_)) return false;

  VkPipelineShaderStageCreateInfo stages[2]{};
  stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = ui_vertex_shader_;
  stages[0].pName = "main";
  stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = ui_fragment_shader_;
  stages[1].pName = "main";

  VkVertexInputBindingDescription binding{};
  binding.binding = 0;
  binding.stride = sizeof(UiVertex);
  binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

  VkVertexInputAttributeDescription attributes[3]{};
  attributes[0] = {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(UiVertex, position)};
  attributes[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(UiVertex, uv)};
  attributes[2] = {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(UiVertex, color)};

  VkPipelineVertexInputStateCreateInfo vertex_input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  vertex_input.vertexBindingDescriptionCount = 1;
  vertex_input.pVertexBindingDescriptions = &binding;
  vertex_input.vertexAttributeDescriptionCount = 3;
  vertex_input.pVertexAttributeDescriptions = attributes;

  VkPipelineInputAssemblyStateCreateInfo input_assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

  VkPipelineViewportStateCreateInfo viewport_state{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  viewport_state.viewportCount = 1;
  viewport_state.scissorCount = 1;

  VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  raster.cullMode = VK_CULL_MODE_NONE;
  raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  raster.lineWidth = 1.0f;

  VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

  VkPipelineColorBlendAttachmentState blend{};
  blend.blendEnable = VK_TRUE;
  blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
  blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  blend.colorBlendOp = VK_BLEND_OP_ADD;
  blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
  blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  blend.alphaBlendOp = VK_BLEND_OP_ADD;
  blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                         VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

  VkPipelineColorBlendStateCreateInfo color_blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  color_blend.attachmentCount = 1;
  color_blend.pAttachments = &blend;

  VkDynamicState dynamic_states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dynamic.dynamicStateCount = 2;
  dynamic.pDynamicStates = dynamic_states;

  VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  layout.setLayoutCount = 1;
  layout.pSetLayouts = &ui_descriptor_layout_;
  if (!check(vkCreatePipelineLayout(device_, &layout, nullptr, &ui_pipeline_layout_))) return false;

  VkPipelineDepthStencilStateCreateInfo depth_stencil{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  depth_stencil.depthTestEnable = VK_FALSE;
  depth_stencil.depthWriteEnable = VK_FALSE;
  depth_stencil.depthCompareOp = VK_COMPARE_OP_ALWAYS;

  VkGraphicsPipelineCreateInfo pipeline{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  pipeline.stageCount = 2;
  pipeline.pStages = stages;
  pipeline.pVertexInputState = &vertex_input;
  pipeline.pInputAssemblyState = &input_assembly;
  pipeline.pViewportState = &viewport_state;
  pipeline.pRasterizationState = &raster;
  pipeline.pMultisampleState = &multisample;
  pipeline.pDepthStencilState = &depth_stencil;
  pipeline.pColorBlendState = &color_blend;
  pipeline.pDynamicState = &dynamic;
  pipeline.layout = ui_pipeline_layout_;
  pipeline.renderPass = render_pass_;
  pipeline.subpass = 0;
  return check(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr, &ui_pipeline_));
}

void Renderer::destroy_ui_pipeline() {
  if (device_) {
    if (ui_pipeline_) vkDestroyPipeline(device_, ui_pipeline_, nullptr);
    if (ui_pipeline_layout_) vkDestroyPipelineLayout(device_, ui_pipeline_layout_, nullptr);
    if (ui_vertex_shader_) vkDestroyShaderModule(device_, ui_vertex_shader_, nullptr);
    if (ui_fragment_shader_) vkDestroyShaderModule(device_, ui_fragment_shader_, nullptr);
  }
  ui_pipeline_ = VK_NULL_HANDLE;
  ui_pipeline_layout_ = VK_NULL_HANDLE;
  ui_vertex_shader_ = VK_NULL_HANDLE;
  ui_fragment_shader_ = VK_NULL_HANDLE;
}

void Renderer::destroy_ui_resources() {
  if (device_) {
    for (auto& texture : ui_textures_) {
      if (texture.view) vkDestroyImageView(device_, texture.view, nullptr);
      if (texture.image) vkDestroyImage(device_, texture.image, nullptr);
      if (texture.memory) vkFreeMemory(device_, texture.memory, nullptr);
      texture = {};
    }
    if (ui_vertex_buffer_) vkDestroyBuffer(device_, ui_vertex_buffer_, nullptr);
    if (ui_vertex_memory_) vkFreeMemory(device_, ui_vertex_memory_, nullptr);
    if (ui_sampler_) vkDestroySampler(device_, ui_sampler_, nullptr);
    if (ui_descriptor_pool_) vkDestroyDescriptorPool(device_, ui_descriptor_pool_, nullptr);
    if (ui_descriptor_layout_) vkDestroyDescriptorSetLayout(device_, ui_descriptor_layout_, nullptr);
  }
  ui_textures_.clear();
  ui_descriptor_sets_.clear();
  ui_vertex_buffer_ = VK_NULL_HANDLE;
  ui_vertex_memory_ = VK_NULL_HANDLE;
  ui_sampler_ = VK_NULL_HANDLE;
  ui_descriptor_pool_ = VK_NULL_HANDLE;
  ui_descriptor_layout_ = VK_NULL_HANDLE;
}

bool Renderer::upload_rgba_texture(std::uint32_t slot, const std::uint8_t* rgba,
                                   std::uint32_t width, std::uint32_t height) {
  if (!initialized_ || slot >= kMaxUiTextures || rgba == nullptr || width == 0 || height == 0) return false;

  auto& texture = ui_textures_[slot];
  if (texture.view) vkDestroyImageView(device_, texture.view, nullptr);
  if (texture.image) vkDestroyImage(device_, texture.image, nullptr);
  if (texture.memory) vkFreeMemory(device_, texture.memory, nullptr);
  texture = {};

  VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  image.imageType = VK_IMAGE_TYPE_2D;
  image.format = VK_FORMAT_R8G8B8A8_SRGB;
  image.extent = {width, height, 1};
  image.mipLevels = 1;
  image.arrayLayers = 1;
  image.samples = VK_SAMPLE_COUNT_1_BIT;
  image.tiling = VK_IMAGE_TILING_OPTIMAL;
  image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  if (!check(vkCreateImage(device_, &image, nullptr, &texture.image))) return false;

  VkMemoryRequirements requirements{};
  vkGetImageMemoryRequirements(device_, texture.image, &requirements);
  const auto memory_type = find_memory_type(physical_device_, requirements.memoryTypeBits,
                                            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  if (memory_type == std::numeric_limits<std::uint32_t>::max()) return false;
  VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  alloc.allocationSize = requirements.size;
  alloc.memoryTypeIndex = memory_type;
  if (!check(vkAllocateMemory(device_, &alloc, nullptr, &texture.memory))) return false;
  if (!check(vkBindImageMemory(device_, texture.image, texture.memory, 0))) return false;

  VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  view.image = texture.image;
  view.viewType = VK_IMAGE_VIEW_TYPE_2D;
  view.format = image.format;
  view.components = {VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                     VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY};
  view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  if (!check(vkCreateImageView(device_, &view, nullptr, &texture.view))) return false;

  const VkDeviceSize image_bytes = static_cast<VkDeviceSize>(width) * height * 4U;
  VkBuffer staging_buffer = VK_NULL_HANDLE;
  VkDeviceMemory staging_memory = VK_NULL_HANDLE;
  VkBufferCreateInfo staging_info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  staging_info.size = image_bytes;
  staging_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
  staging_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (!check(vkCreateBuffer(device_, &staging_info, nullptr, &staging_buffer))) return false;
  vkGetBufferMemoryRequirements(device_, staging_buffer, &requirements);
  const auto staging_type = find_memory_type(physical_device_, requirements.memoryTypeBits,
                                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  if (staging_type == std::numeric_limits<std::uint32_t>::max()) {
    vkDestroyBuffer(device_, staging_buffer, nullptr);
    return false;
  }
  alloc.allocationSize = requirements.size;
  alloc.memoryTypeIndex = staging_type;
  if (!check(vkAllocateMemory(device_, &alloc, nullptr, &staging_memory))) {
    vkDestroyBuffer(device_, staging_buffer, nullptr);
    return false;
  }
  void* mapped = nullptr;
  if (!check(vkMapMemory(device_, staging_memory, 0, image_bytes, 0, &mapped))) {
    vkFreeMemory(device_, staging_memory, nullptr);
    vkDestroyBuffer(device_, staging_buffer, nullptr);
    return false;
  }
  std::memcpy(mapped, rgba, static_cast<std::size_t>(image_bytes));
  vkUnmapMemory(device_, staging_memory);
  if (!check(vkBindBufferMemory(device_, staging_buffer, staging_memory, 0))) {
    vkFreeMemory(device_, staging_memory, nullptr);
    vkDestroyBuffer(device_, staging_buffer, nullptr);
    return false;
  }

  VkCommandBufferAllocateInfo cmd_alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  cmd_alloc.commandPool = command_pool_;
  cmd_alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc.commandBufferCount = 1;
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  if (!check(vkAllocateCommandBuffers(device_, &cmd_alloc, &cmd))) {
    vkFreeMemory(device_, staging_memory, nullptr);
    vkDestroyBuffer(device_, staging_buffer, nullptr);
    return false;
  }
  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cmd, &begin);

  VkImageMemoryBarrier to_transfer{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  to_transfer.srcAccessMask = 0;
  to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  to_transfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  to_transfer.image = texture.image;
  to_transfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       0, 0, nullptr, 0, nullptr, 1, &to_transfer);

  VkBufferImageCopy copy{};
  copy.bufferOffset = 0;
  copy.bufferRowLength = 0;
  copy.bufferImageHeight = 0;
  copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  copy.imageOffset = {0, 0, 0};
  copy.imageExtent = {width, height, 1};
  vkCmdCopyBufferToImage(cmd, staging_buffer, texture.image,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

  VkImageMemoryBarrier to_shader{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  to_shader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  to_shader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
  to_shader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  to_shader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  to_shader.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  to_shader.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  to_shader.image = texture.image;
  to_shader.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                       0, 0, nullptr, 0, nullptr, 1, &to_shader);

  vkEndCommandBuffer(cmd);
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submit.commandBufferCount = 1;
  submit.pCommandBuffers = &cmd;
  if (!check(vkQueueSubmit(graphics_queue_, 1, &submit, VK_NULL_HANDLE))) {
    vkFreeCommandBuffers(device_, command_pool_, 1, &cmd);
    vkFreeMemory(device_, staging_memory, nullptr);
    vkDestroyBuffer(device_, staging_buffer, nullptr);
    return false;
  }
  vkQueueWaitIdle(graphics_queue_);
  vkFreeCommandBuffers(device_, command_pool_, 1, &cmd);
  vkFreeMemory(device_, staging_memory, nullptr);
  vkDestroyBuffer(device_, staging_buffer, nullptr);

  VkDescriptorImageInfo image_info{};
  image_info.sampler = ui_sampler_;
  image_info.imageView = texture.view;
  image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  write.dstSet = ui_descriptor_sets_[slot];
  write.dstBinding = 0;
  write.descriptorCount = 1;
  write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  write.pImageInfo = &image_info;
  vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
  return true;
}

bool Renderer::upload_ui_vertices(const UiDrawList& list) {
  if (!initialized_ || list.vertices.size() > kMaxUiVertices) return false;
  if (list.vertices.empty()) return true;
  vkDeviceWaitIdle(device_);
  void* mapped = nullptr;
  if (!check(vkMapMemory(device_, ui_vertex_memory_, 0, kUiVertexBufferSize, 0, &mapped))) return false;
  std::memcpy(mapped, list.vertices.data(), list.vertices.size() * sizeof(UiVertex));
  vkUnmapMemory(device_, ui_vertex_memory_);
  return true;
}

bool Renderer::create_framebuffers() {
  framebuffers_.resize(swapchain_image_views_.size());
  for (std::size_t i = 0; i < swapchain_image_views_.size(); ++i) {
    VkImageView attachments[] = {swapchain_image_views_[i], depth_view_};
    VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    info.renderPass = render_pass_;
    info.attachmentCount = 2;
    info.pAttachments = attachments;
    info.width = swapchain_extent_.width;
    info.height = swapchain_extent_.height;
    info.layers = 1;
    if (!check(vkCreateFramebuffer(device_, &info, nullptr, &framebuffers_[i]))) return false;
  }
  return true;
}

bool Renderer::create_command_pool_and_buffers() {
  VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pi.queueFamilyIndex = graphics_family_;
  pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  if (!check(vkCreateCommandPool(device_, &pi, nullptr, &command_pool_))) return false;

  command_buffers_.resize(config_.max_frames_in_flight);
  VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  ai.commandPool = command_pool_;
  ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  ai.commandBufferCount = static_cast<std::uint32_t>(command_buffers_.size());
  return check(vkAllocateCommandBuffers(device_, &ai, command_buffers_.data()));
}

bool Renderer::create_sync_objects() {
  const auto n = config_.max_frames_in_flight;
  image_available_.resize(n);
  render_finished_.resize(n);
  in_flight_.resize(n);
  VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
  for (std::uint32_t i = 0; i < n; ++i) {
    if (!check(vkCreateSemaphore(device_, &si, nullptr, &image_available_[i]))) return false;
    if (!check(vkCreateSemaphore(device_, &si, nullptr, &render_finished_[i]))) return false;
    if (!check(vkCreateFence(device_, &fi, nullptr, &in_flight_[i]))) return false;
  }
  return true;
}

bool Renderer::poll_events(bool& out_resized) {
  out_resized = false;
  SDL_Event ev;
  while (SDL_PollEvent(&ev)) {
    if (ev.type == SDL_EVENT_QUIT) return false;
    if (ev.type == SDL_EVENT_WINDOW_RESIZED || ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) out_resized = true;
  }
  return true;
}

bool Renderer::render_clear(float r, float g, float b, float a, bool draw_test_geometry) {
  return render_frame(r, g, b, a, draw_test_geometry, nullptr, identity_mat4());
}

bool Renderer::render_frame(float r, float g, float b, float a, bool draw_test_geometry,
                            const UiDrawList* ui, const Mat4& mvp) {
  if (!initialized_) return false;
  const auto frame = current_frame_ % config_.max_frames_in_flight;
  vkWaitForFences(device_, 1, &in_flight_[frame], VK_TRUE, UINT64_MAX);

  std::uint32_t image_index = 0;
  VkResult acq = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, image_available_[frame], VK_NULL_HANDLE, &image_index);
  if (acq == VK_ERROR_OUT_OF_DATE_KHR) { recreate_swapchain(); return false; }
  if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) return false;

  vkResetFences(device_, 1, &in_flight_[frame]);
  VkCommandBuffer cmd = command_buffers_[frame];
  vkResetCommandBuffer(cmd, 0);

  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  vkBeginCommandBuffer(cmd, &bi);

  VkClearValue clears[2]{};
  clears[0].color = {{r, g, b, a}};
  clears[1].depthStencil = {1.0f, 0};
  VkRenderPassBeginInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  rp.renderPass = render_pass_;
  rp.framebuffer = framebuffers_[image_index];
  rp.renderArea = {{0, 0}, swapchain_extent_};
  rp.clearValueCount = 2;
  rp.pClearValues = clears;
  vkCmdBeginRenderPass(cmd, &rp, VK_SUBPASS_CONTENTS_INLINE);
  VkViewport viewport{0.0f, 0.0f, static_cast<float>(swapchain_extent_.width), static_cast<float>(swapchain_extent_.height), 0.0f, 1.0f};
  VkRect2D scissor{{0, 0}, swapchain_extent_};
  vkCmdSetViewport(cmd, 0, 1, &viewport);
  vkCmdSetScissor(cmd, 0, 1, &scissor);

  VkDeviceSize offset = 0;
  if (draw_test_geometry || config_.draw_test_triangle) {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, graphics_pipeline_);
    vkCmdPushConstants(cmd, pipeline_layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(float) * 16, mvp.m);
    vkCmdBindVertexBuffers(cmd, 0, 1, &vertex_buffer_, &offset);
    vkCmdDraw(cmd, vertex_count_, 1, 0, 0);
  }
  if (ui != nullptr && ui_pipeline_ != VK_NULL_HANDLE) {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, ui_pipeline_);
    vkCmdBindVertexBuffers(cmd, 0, 1, &ui_vertex_buffer_, &offset);
    for (const UiBatch& batch : ui->batches) {
      if (batch.texture_id >= ui_descriptor_sets_.size() || batch.vertex_count == 0) continue;
      vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, ui_pipeline_layout_,
                              0, 1, &ui_descriptor_sets_[batch.texture_id], 0, nullptr);
      vkCmdDraw(cmd, batch.vertex_count, 1, batch.first_vertex, 0);
    }
  }
  vkCmdEndRenderPass(cmd);
  vkEndCommandBuffer(cmd);

  VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submit.waitSemaphoreCount = 1; submit.pWaitSemaphores = &image_available_[frame]; submit.pWaitDstStageMask = &wait_stage;
  submit.commandBufferCount = 1; submit.pCommandBuffers = &cmd;
  submit.signalSemaphoreCount = 1; submit.pSignalSemaphores = &render_finished_[frame];
  if (!check(vkQueueSubmit(graphics_queue_, 1, &submit, in_flight_[frame]))) return false;

  VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
  present.waitSemaphoreCount = 1; present.pWaitSemaphores = &render_finished_[frame];
  present.swapchainCount = 1; present.pSwapchains = &swapchain_; present.pImageIndices = &image_index;
  VkResult pres = vkQueuePresentKHR(graphics_queue_, &present);

  current_frame_ = (current_frame_ + 1) % config_.max_frames_in_flight;
  if (pres == VK_ERROR_OUT_OF_DATE_KHR || pres == VK_SUBOPTIMAL_KHR) { recreate_swapchain(); return false; }
  return check(pres);
}

bool Renderer::render_triangle() { return render_clear(0.02f, 0.03f, 0.05f, 1.0f, true); }

bool Renderer::upload_vertices(const std::vector<DrawVertex>& vertices) {
  if (!initialized_ || vertices.size() > kMaxVertices) return false;
  if (vertices.empty()) {
    vertex_count_ = 0;
    return true;
  }

  // The scaffold uses one shared dynamic buffer; idle the device before mapping
  // so an in-flight frame cannot read vertices while they are rewritten.
  vkDeviceWaitIdle(device_);
  void* mapped = nullptr;
  if (!check(vkMapMemory(device_, vertex_memory_, 0, kVertexBufferSize, 0, &mapped))) return false;
  std::memcpy(mapped, vertices.data(), vertices.size() * sizeof(Vertex));
  vkUnmapMemory(device_, vertex_memory_);
  vertex_count_ = static_cast<std::uint32_t>(vertices.size());
  return true;
}

bool Renderer::render_draw_list(const DrawList& list) {
  if (!upload_vertices(list.vertices)) return false;
  return render_frame(0.02f, 0.03f, 0.05f, 1.0f, true, nullptr, identity_mat4());
}

bool Renderer::render_ui(const UiDrawList& list) {
  if (!upload_ui_vertices(list)) return false;
  return render_frame(0.02f, 0.03f, 0.05f, 1.0f, false, &list, identity_mat4());
}

bool Renderer::render_world_ui(const DrawList& world, const UiDrawList& ui, const Mat4& mvp) {
  if (!upload_vertices(world.vertices)) return false;
  if (!upload_ui_vertices(ui)) return false;
  return render_frame(0.45f, 0.70f, 0.95f, 1.0f, true, &ui, mvp);
}

void Renderer::shutdown() {
  if (device_) vkDeviceWaitIdle(device_);

  if (device_) {
    for (auto s : image_available_) if (s) vkDestroySemaphore(device_, s, nullptr);
    for (auto s : render_finished_) if (s) vkDestroySemaphore(device_, s, nullptr);
    for (auto f : in_flight_) if (f) vkDestroyFence(device_, f, nullptr);
    image_available_.clear(); render_finished_.clear(); in_flight_.clear();

    if (command_pool_) { vkDestroyCommandPool(device_, command_pool_, nullptr); command_pool_ = VK_NULL_HANDLE; }
    destroy_vertex_buffer();
    destroy_ui_pipeline();
    destroy_ui_resources();
    destroy_swapchain();
    destroy_graphics_pipeline();
    if (render_pass_) { vkDestroyRenderPass(device_, render_pass_, nullptr); render_pass_ = VK_NULL_HANDLE; }
    vkDestroyDevice(device_, nullptr); device_ = VK_NULL_HANDLE;
  }

  if (instance_) {
    if (surface_) { SDL_Vulkan_DestroySurface(instance_, surface_, nullptr); surface_ = VK_NULL_HANDLE; }
    vkDestroyInstance(instance_, nullptr); instance_ = VK_NULL_HANDLE;
  }

  if (window_) { SDL_DestroyWindow(window_); window_ = nullptr; }
  SDL_Quit();
  initialized_ = false;
}

} // namespace facile::renderer
