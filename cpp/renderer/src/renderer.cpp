#include "facile/renderer/renderer.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cstring>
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

} // namespace

Renderer::Renderer(Config config) : config_(std::move(config)) {}

Renderer::~Renderer() { shutdown(); }

bool Renderer::init() {
  if (initialized_) return true;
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
  return true;
}

void Renderer::destroy_swapchain() {
  for (auto fb : framebuffers_) if (fb) vkDestroyFramebuffer(device_, fb, nullptr);
  framebuffers_.clear();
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
  if (!create_swapchain()) return false;
  if (!create_framebuffers()) return false;
  return true;
}

bool Renderer::create_render_pass() {
  VkAttachmentDescription color{};
  color.format = swapchain_format_;
  color.samples = VK_SAMPLE_COUNT_1_BIT;
  color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

  VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription sub{};
  sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  sub.colorAttachmentCount = 1;
  sub.pColorAttachments = &ref;

  VkSubpassDependency dep{};
  dep.srcSubpass = VK_SUBPASS_EXTERNAL;
  dep.dstSubpass = 0;
  dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dep.srcAccessMask = 0;
  dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

  VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  info.attachmentCount = 1; info.pAttachments = &color;
  info.subpassCount = 1; info.pSubpasses = &sub;
  info.dependencyCount = 1; info.pDependencies = &dep;

  return check(vkCreateRenderPass(device_, &info, nullptr, &render_pass_));
}

bool Renderer::create_framebuffers() {
  framebuffers_.resize(swapchain_image_views_.size());
  for (std::size_t i = 0; i < swapchain_image_views_.size(); ++i) {
    VkImageView attachments[] = {swapchain_image_views_[i]};
    VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    info.renderPass = render_pass_;
    info.attachmentCount = 1; info.pAttachments = attachments;
    info.width = swapchain_extent_.width; info.height = swapchain_extent_.height; info.layers = 1;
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

bool Renderer::render_clear(float r, float g, float b, float a) {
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

  VkClearValue clear{};
  clear.color = {{r, g, b, a}};
  VkRenderPassBeginInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  rp.renderPass = render_pass_;
  rp.framebuffer = framebuffers_[image_index];
  rp.renderArea = {{0, 0}, swapchain_extent_};
  rp.clearValueCount = 1; rp.pClearValues = &clear;
  vkCmdBeginRenderPass(cmd, &rp, VK_SUBPASS_CONTENTS_INLINE);
  // optimized clear-only frame; draw pipeline can submit into this render pass.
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

void Renderer::shutdown() {
  if (device_) vkDeviceWaitIdle(device_);

  if (device_) {
    for (auto s : image_available_) if (s) vkDestroySemaphore(device_, s, nullptr);
    for (auto s : render_finished_) if (s) vkDestroySemaphore(device_, s, nullptr);
    for (auto f : in_flight_) if (f) vkDestroyFence(device_, f, nullptr);
    image_available_.clear(); render_finished_.clear(); in_flight_.clear();

    if (command_pool_) { vkDestroyCommandPool(device_, command_pool_, nullptr); command_pool_ = VK_NULL_HANDLE; }
    destroy_swapchain();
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
