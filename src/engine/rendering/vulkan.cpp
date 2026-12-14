#include "vulkan.hpp"

#include <cassert>
#include <cstdlib>
#include <cstring>

#include "../core/log.hpp"
#include "vulkan_mesh_pipeline.hpp"
#include "vulkan_scene_target.hpp"
#include "vulkan_ui_pipeline.hpp"

#include <SDL.h>
#include <SDL_vulkan.h>

#include "imgui_impl_sdl2.h"
#include "imgui_impl_vulkan.h"

namespace hades
{
  Vulkan_Window::Vulkan_Window()
  {
    std::memset((void *)this, 0, sizeof(*this));
    PresentMode = (VkPresentModeKHR)~0;
    ClearEnable = true;
  }

  void VulkanRenderer::destroy()
  {
    bool device_usable = true;
    if (g_Device != VK_NULL_HANDLE)
    {
      VkResult err = vkDeviceWaitIdle(g_Device);
      if (err != VK_SUCCESS)
      {
        hades::Log::warn_tagged("vulkan", "vkDeviceWaitIdle on shutdown returned %d; skipping GPU resource teardown", err);
        device_usable = false;
      }
    }

    if (device_usable)
    {
      if (scene_targets_initialized && scene_targets_)
      {
        scene_targets_->destroy();
        scene_targets_.reset();
        scene_targets_initialized = false;
      }

      shutdown_imgui_backend();

      if (mesh_pipeline_initialized && mesh_pipeline_)
      {
        mesh_pipeline_->destroy();
        mesh_pipeline_.reset();
        mesh_pipeline_initialized = false;
      }

      if (ui_pipeline_initialized && ui_pipeline_)
      {
        ui_pipeline_->destroy();
        ui_pipeline_.reset();
        ui_pipeline_initialized = false;
      }

      if (window_initialized)
      {
        CleanupVulkanWindow();
        window_initialized = false;
      }

      if (vulkan_initialized)
      {
        CleanupVulkan();
        vulkan_initialized = false;
      }
    }
    else
    {
      scene_targets_.reset();
      scene_targets_initialized = false;
      mesh_pipeline_.reset();
      mesh_pipeline_initialized = false;
      ui_pipeline_.reset();
      ui_pipeline_initialized = false;
      window_initialized = false;
      vulkan_initialized = false;
    }
  }

  VulkanRenderer::VulkanRenderer() = default;

  VulkanRenderer::VulkanRenderer(bool enableVsync) : vsync_(enableVsync) {}

  VulkanRenderer::~VulkanRenderer()
  {
    destroy();
  }

  void VulkanRenderer::check_vk_result(VkResult err)
  {
    if (err == 0)
    {
      return;
    }

    hades::Log::error_tagged("vulkan", "VkResult = %d", err);
    if (err < 0)
    {
      std::abort();
    }
  }

  VKAPI_ATTR VkBool32 VKAPI_CALL VulkanRenderer::debug_report(
      VkDebugReportFlagsEXT flags,
      VkDebugReportObjectTypeEXT objectType,
      uint64_t object,
      size_t location,
      int32_t messageCode,
      const char *pLayerPrefix,
      const char *pMessage,
      void *pUserData)
  {
    (void)flags;
    (void)object;
    (void)location;
    (void)messageCode;
    (void)pUserData;
    (void)pLayerPrefix;
    hades::Log::warn_tagged("vulkan", "Debug report from ObjectType: %i -- Message: %s", objectType, pMessage);
    return VK_FALSE;
  }

  bool VulkanRenderer::IsExtensionAvailable(const ImVector<VkExtensionProperties> &properties, const char *extension)
  {
    for (const VkExtensionProperties &p : properties)
    {
      if (std::strcmp(p.extensionName, extension) == 0)
      {
        return true;
      }
    }

    return false;
  }

  VkPhysicalDevice VulkanRenderer::SetupVulkan_SelectPhysicalDevice()
  {
    uint32_t gpu_count;
    VkResult err = vkEnumeratePhysicalDevices(g_Instance, &gpu_count, nullptr);
    check_vk_result(err);
    assert(gpu_count > 0);

    ImVector<VkPhysicalDevice> gpus;
    gpus.resize(gpu_count);
    err = vkEnumeratePhysicalDevices(g_Instance, &gpu_count, gpus.Data);
    check_vk_result(err);

    for (VkPhysicalDevice &device : gpus)
    {
      VkPhysicalDeviceProperties properties;
      vkGetPhysicalDeviceProperties(device, &properties);
      if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
      {
        return device;
      }
    }

    if (gpu_count > 0)
    {
      return gpus[0];
    }

    return VK_NULL_HANDLE;
  }

  void VulkanRenderer::setup_vulkan(SDL_Window *window)
  {
    ImVector<const char *> instance_extensions;
    uint32_t extensions_count = 0;
    SDL_Vulkan_GetInstanceExtensions(window, &extensions_count, nullptr);
    instance_extensions.resize(extensions_count);
    SDL_Vulkan_GetInstanceExtensions(window, &extensions_count, instance_extensions.Data);

    VkResult err;
#ifdef IMGUI_IMPL_VULKAN_USE_VOLK
    volkInitialize();
#endif

    {
      VkInstanceCreateInfo create_info = {};
      create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;

      uint32_t properties_count;
      ImVector<VkExtensionProperties> properties;
      vkEnumerateInstanceExtensionProperties(nullptr, &properties_count, nullptr);
      properties.resize(properties_count);
      err = vkEnumerateInstanceExtensionProperties(nullptr, &properties_count, properties.Data);
      check_vk_result(err);

      if (IsExtensionAvailable(properties, VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME))
      {
        instance_extensions.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
      }
#ifdef VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME
      if (IsExtensionAvailable(properties, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
      {
        instance_extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        create_info.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
      }
#endif

#ifdef APP_USE_VULKAN_DEBUG_REPORT
      {
        uint32_t layer_count;
        vkEnumerateInstanceLayerProperties(&layer_count, nullptr);
        ImVector<VkLayerProperties> available_layers;
        available_layers.resize(layer_count);
        vkEnumerateInstanceLayerProperties(&layer_count, available_layers.Data);
        bool validation_available = false;
        for (uint32_t i = 0; i < layer_count; i++)
        {
          if (std::strcmp(available_layers[i].layerName, "VK_LAYER_KHRONOS_validation") == 0)
          {
            validation_available = true;
            break;
          }
        }
        if (validation_available)
        {
          static const char *layers[] = {"VK_LAYER_KHRONOS_validation"};
          create_info.enabledLayerCount = 1;
          create_info.ppEnabledLayerNames = layers;
          instance_extensions.push_back("VK_EXT_debug_report");
        }
        else
        {
          hades::Log::warn_tagged("vulkan", "validation layer not available, skipping debug report");
        }
      }
#endif

      create_info.enabledExtensionCount = (uint32_t)instance_extensions.Size;
      create_info.ppEnabledExtensionNames = instance_extensions.Data;
      err = vkCreateInstance(&create_info, g_Allocator, &g_Instance);
      check_vk_result(err);
#ifdef IMGUI_IMPL_VULKAN_USE_VOLK
      volkLoadInstance(g_Instance);
#endif

#ifdef APP_USE_VULKAN_DEBUG_REPORT
      if (create_info.enabledLayerCount > 0)
      {
        auto f_vkCreateDebugReportCallbackEXT =
            (PFN_vkCreateDebugReportCallbackEXT)vkGetInstanceProcAddr(g_Instance, "vkCreateDebugReportCallbackEXT");
        assert(f_vkCreateDebugReportCallbackEXT != nullptr);
        VkDebugReportCallbackCreateInfoEXT debug_report_ci = {};
        debug_report_ci.sType = VK_STRUCTURE_TYPE_DEBUG_REPORT_CALLBACK_CREATE_INFO_EXT;
        debug_report_ci.flags = VK_DEBUG_REPORT_ERROR_BIT_EXT | VK_DEBUG_REPORT_WARNING_BIT_EXT |
                                VK_DEBUG_REPORT_PERFORMANCE_WARNING_BIT_EXT;
        debug_report_ci.pfnCallback = debug_report;
        debug_report_ci.pUserData = nullptr;
        err = f_vkCreateDebugReportCallbackEXT(g_Instance, &debug_report_ci, g_Allocator, &g_DebugReport);
        check_vk_result(err);
      }
#endif
    }

    g_PhysicalDevice = SetupVulkan_SelectPhysicalDevice();

    {
      uint32_t count;
      vkGetPhysicalDeviceQueueFamilyProperties(g_PhysicalDevice, &count, nullptr);
      auto *queues = (VkQueueFamilyProperties *)std::malloc(sizeof(VkQueueFamilyProperties) * count);
      vkGetPhysicalDeviceQueueFamilyProperties(g_PhysicalDevice, &count, queues);
      for (uint32_t i = 0; i < count; i++)
      {
        if (queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)
        {
          g_QueueFamily = i;
          break;
        }
      }
      std::free(queues);
      assert(g_QueueFamily != (uint32_t)-1);
    }

    {
      ImVector<const char *> device_extensions;
      device_extensions.push_back("VK_KHR_swapchain");

      uint32_t properties_count;
      ImVector<VkExtensionProperties> properties;
      vkEnumerateDeviceExtensionProperties(g_PhysicalDevice, nullptr, &properties_count, nullptr);
      properties.resize(properties_count);
      vkEnumerateDeviceExtensionProperties(g_PhysicalDevice, nullptr, &properties_count, properties.Data);
#ifdef VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME
      if (IsExtensionAvailable(properties, VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME))
      {
        device_extensions.push_back(VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME);
      }
#endif

      const float queue_priority[] = {1.0f};
      VkDeviceQueueCreateInfo queue_info[1] = {};
      queue_info[0].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
      queue_info[0].queueFamilyIndex = g_QueueFamily;
      queue_info[0].queueCount = 1;
      queue_info[0].pQueuePriorities = queue_priority;
      VkDeviceCreateInfo create_info = {};
      create_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
      create_info.queueCreateInfoCount = sizeof(queue_info) / sizeof(queue_info[0]);
      create_info.pQueueCreateInfos = queue_info;
      create_info.enabledExtensionCount = (uint32_t)device_extensions.Size;
      create_info.ppEnabledExtensionNames = device_extensions.Data;
      err = vkCreateDevice(g_PhysicalDevice, &create_info, g_Allocator, &g_Device);
      check_vk_result(err);
      vkGetDeviceQueue(g_Device, g_QueueFamily, 0, &g_Queue);
    }

    {
      // ImGui 1.92+ allocates from this pool for the font atlas plus every
      // ImGui_ImplVulkan_AddTexture call (scene viewport composite targets).
      VkDescriptorPoolSize pool_sizes[] = {
          {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 64},
      };
      VkDescriptorPoolCreateInfo pool_info = {};
      pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
      pool_info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
      pool_info.maxSets = 64;
      pool_info.poolSizeCount = (uint32_t)IM_ARRAYSIZE(pool_sizes);
      pool_info.pPoolSizes = pool_sizes;
      err = vkCreateDescriptorPool(g_Device, &pool_info, g_Allocator, &g_DescriptorPool);
      check_vk_result(err);
    }
  }

  VkSurfaceFormatKHR VulkanRenderer::VulkanH_SelectSurfaceFormat(
      VkPhysicalDevice physical_device,
      VkSurfaceKHR surface,
      const VkFormat *request_formats,
      int request_formats_count,
      VkColorSpaceKHR request_color_space)
  {
    assert(request_formats != nullptr);
    assert(request_formats_count > 0);

    uint32_t avail_count;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device, surface, &avail_count, nullptr);
    ImVector<VkSurfaceFormatKHR> avail_format;
    avail_format.resize((int)avail_count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device, surface, &avail_count, avail_format.Data);

    if (avail_count == 1)
    {
      if (avail_format[0].format == VK_FORMAT_UNDEFINED)
      {
        VkSurfaceFormatKHR ret;
        ret.format = request_formats[0];
        ret.colorSpace = request_color_space;
        return ret;
      }

      return avail_format[0];
    }

    for (int request_i = 0; request_i < request_formats_count; request_i++)
    {
      for (uint32_t avail_i = 0; avail_i < avail_count; avail_i++)
      {
        if (avail_format[avail_i].format == request_formats[request_i] &&
            avail_format[avail_i].colorSpace == request_color_space)
        {
          return avail_format[avail_i];
        }
      }
    }

    return avail_format[0];
  }

  VkPresentModeKHR VulkanRenderer::VulkanH_SelectPresentMode(
      VkPhysicalDevice physical_device,
      VkSurfaceKHR surface,
      const VkPresentModeKHR *request_modes,
      int request_modes_count)
  {
    assert(request_modes != nullptr);
    assert(request_modes_count > 0);

    uint32_t avail_count = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device, surface, &avail_count, nullptr);
    ImVector<VkPresentModeKHR> avail_modes;
    avail_modes.resize((int)avail_count);
    vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device, surface, &avail_count, avail_modes.Data);

    for (int request_i = 0; request_i < request_modes_count; request_i++)
    {
      for (uint32_t avail_i = 0; avail_i < avail_count; avail_i++)
      {
        if (request_modes[request_i] == avail_modes[avail_i])
        {
          return request_modes[request_i];
        }
      }
    }

    return VK_PRESENT_MODE_FIFO_KHR;
  }

  bool VulkanRenderer::setup_window(SDL_Window *window)
  {
    int width, height;
    SDL_GetWindowSize(window, &width, &height);

    VkSurfaceKHR surface;
    VkResult err;
    if (SDL_Vulkan_CreateSurface(window, g_Instance, &surface) == 0)
    {
      hades::Log::error_tagged("vulkan", "Failed to create Vulkan surface: %s", SDL_GetError());
      return false;
    }

    g_MainWindowData.Surface = surface;

    VkBool32 res;
    vkGetPhysicalDeviceSurfaceSupportKHR(g_PhysicalDevice, g_QueueFamily, g_MainWindowData.Surface, &res);
    if (res != VK_TRUE)
    {
      hades::Log::error_tagged("vulkan", "no WSI support on physical device 0");
      return false;
    }

    const VkFormat requestSurfaceImageFormat[] = {
        VK_FORMAT_B8G8R8A8_UNORM,
        VK_FORMAT_R8G8B8A8_UNORM,
        VK_FORMAT_B8G8R8_UNORM,
        VK_FORMAT_R8G8B8_UNORM,
    };
    const VkColorSpaceKHR requestSurfaceColorSpace = VK_COLORSPACE_SRGB_NONLINEAR_KHR;
    g_MainWindowData.SurfaceFormat = VulkanH_SelectSurfaceFormat(
        g_PhysicalDevice,
        g_MainWindowData.Surface,
        requestSurfaceImageFormat,
        (size_t)IM_ARRAYSIZE(requestSurfaceImageFormat),
        requestSurfaceColorSpace);

    VkPresentModeKHR present_modes[] = {
        vsync_ ? VK_PRESENT_MODE_FIFO_KHR : VK_PRESENT_MODE_MAILBOX_KHR,
        vsync_ ? VK_PRESENT_MODE_FIFO_KHR : VK_PRESENT_MODE_IMMEDIATE_KHR,
        VK_PRESENT_MODE_FIFO_KHR,
    };
    g_MainWindowData.PresentMode = VulkanH_SelectPresentMode(
        g_PhysicalDevice,
        g_MainWindowData.Surface,
        &present_modes[0],
        IM_ARRAYSIZE(present_modes));

    assert(g_MinImageCount >= 2);
    VulkanH_CreateOrResizeWindow(
        g_Instance,
        g_PhysicalDevice,
        g_Device,
        g_QueueFamily,
        g_Allocator,
        width,
        height,
        g_MinImageCount);
    return true;
  }

  void VulkanRenderer::CleanupVulkan()
  {
    if (g_DescriptorPool != VK_NULL_HANDLE && g_Device != VK_NULL_HANDLE)
    {
      vkDestroyDescriptorPool(g_Device, g_DescriptorPool, g_Allocator);
    }
    g_DescriptorPool = VK_NULL_HANDLE;

#ifdef APP_USE_VULKAN_DEBUG_REPORT
    if (g_DebugReport != VK_NULL_HANDLE && g_Instance != VK_NULL_HANDLE)
    {
      auto f_vkDestroyDebugReportCallbackEXT =
          (PFN_vkDestroyDebugReportCallbackEXT)vkGetInstanceProcAddr(g_Instance, "vkDestroyDebugReportCallbackEXT");
      if (f_vkDestroyDebugReportCallbackEXT != nullptr)
      {
        f_vkDestroyDebugReportCallbackEXT(g_Instance, g_DebugReport, g_Allocator);
      }
    }
    g_DebugReport = VK_NULL_HANDLE;
#endif

    if (g_Device != VK_NULL_HANDLE)
    {
      vkDestroyDevice(g_Device, g_Allocator);
    }
    if (g_Instance != VK_NULL_HANDLE)
    {
      vkDestroyInstance(g_Instance, g_Allocator);
    }

    g_Instance = VK_NULL_HANDLE;
    g_PhysicalDevice = VK_NULL_HANDLE;
    g_Device = VK_NULL_HANDLE;
    g_QueueFamily = (uint32_t)-1;
    g_Queue = VK_NULL_HANDLE;
    g_PipelineCache = VK_NULL_HANDLE;
    g_SwapChainRebuild = false;
  }

  void VulkanRenderer::CleanupVulkanWindow()
  {
    if (g_Instance == VK_NULL_HANDLE || g_Device == VK_NULL_HANDLE)
    {
      return;
    }
    if (g_MainWindowData.Surface == VK_NULL_HANDLE && g_MainWindowData.Swapchain == VK_NULL_HANDLE)
    {
      return;
    }

    VulkanH_DestroyWindow(g_Instance, g_Device, g_Allocator);
  }

  void VulkanRenderer::FrameRender(ImDrawData *draw_data)
  {
    VkResult err;

    VkSemaphore image_acquired_semaphore =
        g_MainWindowData.FrameSemaphores[g_MainWindowData.SemaphoreIndex].ImageAcquiredSemaphore;
    VkSemaphore render_complete_semaphore =
        g_MainWindowData.FrameSemaphores[g_MainWindowData.SemaphoreIndex].RenderCompleteSemaphore;
    err = vkAcquireNextImageKHR(
        g_Device,
        g_MainWindowData.Swapchain,
        UINT64_MAX,
        image_acquired_semaphore,
        VK_NULL_HANDLE,
        &g_MainWindowData.FrameIndex);
    if (err == VK_ERROR_OUT_OF_DATE_KHR || err == VK_SUBOPTIMAL_KHR)
    {
      g_SwapChainRebuild = true;
      return;
    }
    check_vk_result(err);

    Vulkan_Frame *fd = &g_MainWindowData.Frames[g_MainWindowData.FrameIndex];
    {
      err = vkWaitForFences(g_Device, 1, &fd->Fence, VK_TRUE, UINT64_MAX);
      check_vk_result(err);

      err = vkResetFences(g_Device, 1, &fd->Fence);
      check_vk_result(err);
    }
    {
      err = vkResetCommandPool(g_Device, fd->CommandPool, 0);
      check_vk_result(err);
      VkCommandBufferBeginInfo info = {};
      info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
      info.flags |= VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
      err = vkBeginCommandBuffer(fd->CommandBuffer, &info);
      check_vk_result(err);
    }

    // Drain offscreen scene-target renders before opening the main render pass.
    if (mesh_pipeline_initialized && scene_targets_initialized &&
        !pending_target_renders_.empty())
    {
      for (const auto &p : pending_target_renders_)
      {
        scene_targets_->recordRender(
            fd->CommandBuffer, p.handle, p.list, *mesh_pipeline_, uiPipelineForRecording(),
            frame_counter_ % mesh_pipeline_->framesInFlight());
      }
      pending_target_renders_.clear();
    }

    {
      VkClearValue clearValues[2] = {};
      clearValues[0] = g_MainWindowData.ClearValue;
      clearValues[1].depthStencil = {1.0f, 0};
      VkRenderPassBeginInfo info = {};
      info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
      info.renderPass = g_MainWindowData.RenderPass;
      info.framebuffer = fd->Framebuffer;
      info.renderArea.extent.width = g_MainWindowData.Width;
      info.renderArea.extent.height = g_MainWindowData.Height;
      info.clearValueCount = 2;
      info.pClearValues = clearValues;
      vkCmdBeginRenderPass(fd->CommandBuffer, &info, VK_SUBPASS_CONTENTS_INLINE);
    }

    // Draw main scene (game runtime / detached play) before ImGui overlay.
    if (has_pending_main_scene_ && mesh_pipeline_initialized)
    {
      VkExtent2D ext{static_cast<uint32_t>(g_MainWindowData.Width),
                     static_cast<uint32_t>(g_MainWindowData.Height)};
      const uint32_t frameSlot = frame_counter_ % mesh_pipeline_->framesInFlight();
      mesh_pipeline_->drawRenderList(
          fd->CommandBuffer, g_MainWindowData.RenderPass,
          pending_main_scene_, ext, frameSlot);
      if (VulkanUiPipeline *ui = uiPipelineForRecording())
      {
        ui->drawUi(fd->CommandBuffer, g_MainWindowData.RenderPass,
                   pending_main_scene_, ext, frameSlot);
      }
      has_pending_main_scene_ = false;
    }

    ImGui_ImplVulkan_RenderDrawData(draw_data, fd->CommandBuffer);

    vkCmdEndRenderPass(fd->CommandBuffer);
    ++frame_counter_;
    {
      VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
      VkSubmitInfo info = {};
      info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
      info.waitSemaphoreCount = 1;
      info.pWaitSemaphores = &image_acquired_semaphore;
      info.pWaitDstStageMask = &wait_stage;
      info.commandBufferCount = 1;
      info.pCommandBuffers = &fd->CommandBuffer;
      info.signalSemaphoreCount = 1;
      info.pSignalSemaphores = &render_complete_semaphore;

      err = vkEndCommandBuffer(fd->CommandBuffer);
      check_vk_result(err);
      err = vkQueueSubmit(g_Queue, 1, &info, fd->Fence);
      check_vk_result(err);
    }

    if (!pending_capture_paths_.empty())
    {
      capture_backbuffer(fd);
    }
  }

  void VulkanRenderer::request_frame_capture(const std::string &path)
  {
    pending_capture_paths_.push_back(path);
  }

  void VulkanRenderer::capture_backbuffer(Vulkan_Frame *frame)
  {
    const std::vector<std::string> paths = std::move(pending_capture_paths_);
    pending_capture_paths_.clear();
    if (!swapchain_supports_capture_)
    {
      Log::warn_tagged("renderer", "frame capture skipped: the swapchain cannot be read back");
      return;
    }

    const auto width = static_cast<uint32_t>(g_MainWindowData.Width);
    const auto height = static_cast<uint32_t>(g_MainWindowData.Height);
    const VkDeviceSize size = static_cast<VkDeviceSize>(width) * height * 4;

    // The capture runs once per saved frame, so a blocking copy through a
    // throwaway buffer keeps it simple and leaves the frame loop untouched.
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    {
      VkBufferCreateInfo info = {};
      info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
      info.size = size;
      info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
      info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
      check_vk_result(vkCreateBuffer(g_Device, &info, g_Allocator, &buffer));

      VkMemoryRequirements requirements;
      vkGetBufferMemoryRequirements(g_Device, buffer, &requirements);
      VkPhysicalDeviceMemoryProperties properties;
      vkGetPhysicalDeviceMemoryProperties(g_PhysicalDevice, &properties);
      const VkMemoryPropertyFlags wanted =
          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
      uint32_t typeIndex = UINT32_MAX;
      for (uint32_t i = 0; i < properties.memoryTypeCount; ++i)
      {
        if ((requirements.memoryTypeBits & (1u << i)) != 0 &&
            (properties.memoryTypes[i].propertyFlags & wanted) == wanted)
        {
          typeIndex = i;
          break;
        }
      }
      if (typeIndex == UINT32_MAX)
      {
        vkDestroyBuffer(g_Device, buffer, g_Allocator);
        Log::warn_tagged("renderer", "frame capture skipped: no host-visible memory type");
        return;
      }

      VkMemoryAllocateInfo allocInfo = {};
      allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
      allocInfo.allocationSize = requirements.size;
      allocInfo.memoryTypeIndex = typeIndex;
      check_vk_result(vkAllocateMemory(g_Device, &allocInfo, g_Allocator, &memory));
      check_vk_result(vkBindBufferMemory(g_Device, buffer, memory, 0));
    }

    // The frame was submitted with its fence, so wait for it and reuse its
    // command pool for the copy before the next frame resets it anyway.
    check_vk_result(vkWaitForFences(g_Device, 1, &frame->Fence, VK_TRUE, UINT64_MAX));

    VkCommandBufferAllocateInfo allocInfo = {};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.commandPool = frame->CommandPool;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    check_vk_result(vkAllocateCommandBuffers(g_Device, &allocInfo, &cmd));

    VkCommandBufferBeginInfo beginInfo = {};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check_vk_result(vkBeginCommandBuffer(cmd, &beginInfo));

    VkImageMemoryBarrier barrier = {};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = frame->Backbuffer;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(
        cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, nullptr, 0, nullptr, 1, &barrier);

    VkBufferImageCopy region = {};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {width, height, 1};
    vkCmdCopyImageToBuffer(cmd, frame->Backbuffer, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);

    barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.dstAccessMask = 0;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vkCmdPipelineBarrier(
        cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        0, 0, nullptr, 0, nullptr, 1, &barrier);
    check_vk_result(vkEndCommandBuffer(cmd));

    VkSubmitInfo submit = {};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    check_vk_result(vkQueueSubmit(g_Queue, 1, &submit, VK_NULL_HANDLE));
    check_vk_result(vkQueueWaitIdle(g_Queue));
    vkFreeCommandBuffers(g_Device, frame->CommandPool, 1, &cmd);

    void *mapped = nullptr;
    check_vk_result(vkMapMemory(g_Device, memory, 0, size, 0, &mapped));
    const bool bgra = g_MainWindowData.SurfaceFormat.format == VK_FORMAT_B8G8R8A8_UNORM ||
                      g_MainWindowData.SurfaceFormat.format == VK_FORMAT_B8G8R8A8_SRGB;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(
        0, static_cast<int>(width), static_cast<int>(height), 24, SDL_PIXELFORMAT_RGB24);
    if (surface != nullptr)
    {
      const auto *source = static_cast<const unsigned char *>(mapped);
      for (uint32_t y = 0; y < height; ++y)
      {
        auto *row = static_cast<unsigned char *>(surface->pixels) + static_cast<size_t>(y) * surface->pitch;
        for (uint32_t x = 0; x < width; ++x)
        {
          const unsigned char *pixel = source + (static_cast<size_t>(y) * width + x) * 4;
          row[x * 3 + 0] = bgra ? pixel[2] : pixel[0];
          row[x * 3 + 1] = pixel[1];
          row[x * 3 + 2] = bgra ? pixel[0] : pixel[2];
        }
      }
      for (const std::string &path : paths)
      {
        if (SDL_SaveBMP(surface, path.c_str()) != 0)
        {
          Log::warn_tagged("renderer", "frame capture could not write %s: %s", path.c_str(), SDL_GetError());
        }
      }
      SDL_FreeSurface(surface);
    }
    vkUnmapMemory(g_Device, memory);
    vkDestroyBuffer(g_Device, buffer, g_Allocator);
    vkFreeMemory(g_Device, memory, g_Allocator);
  }

  void VulkanRenderer::FramePresent()
  {
    if (g_SwapChainRebuild)
    {
      return;
    }

    VkSemaphore render_complete_semaphore =
        g_MainWindowData.FrameSemaphores[g_MainWindowData.SemaphoreIndex].RenderCompleteSemaphore;
    VkPresentInfoKHR info = {};
    info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &render_complete_semaphore;
    info.swapchainCount = 1;
    info.pSwapchains = &g_MainWindowData.Swapchain;
    info.pImageIndices = &g_MainWindowData.FrameIndex;
    VkResult err = vkQueuePresentKHR(g_Queue, &info);
    if (err == VK_ERROR_OUT_OF_DATE_KHR || err == VK_SUBOPTIMAL_KHR)
    {
      g_SwapChainRebuild = true;
      return;
    }
    check_vk_result(err);
    g_MainWindowData.SemaphoreIndex =
        (g_MainWindowData.SemaphoreIndex + 1) % g_MainWindowData.SemaphoreCount;
  }

  void VulkanRenderer::VulkanH_CreateWindowCommandBuffers(
      VkPhysicalDevice physical_device,
      VkDevice device,
      uint32_t queue_family,
      const VkAllocationCallbacks *allocator)
  {
    assert(physical_device != VK_NULL_HANDLE && device != VK_NULL_HANDLE);
    IM_UNUSED(physical_device);

    VkResult err;
    for (uint32_t i = 0; i < g_MainWindowData.ImageCount; i++)
    {
      Vulkan_Frame *fd = &g_MainWindowData.Frames[i];
      {
        VkCommandPoolCreateInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        info.flags = 0;
        info.queueFamilyIndex = queue_family;
        err = vkCreateCommandPool(device, &info, allocator, &fd->CommandPool);
        check_vk_result(err);
      }
      {
        VkCommandBufferAllocateInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        info.commandPool = fd->CommandPool;
        info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        info.commandBufferCount = 1;
        err = vkAllocateCommandBuffers(device, &info, &fd->CommandBuffer);
        check_vk_result(err);
      }
      {
        VkFenceCreateInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        err = vkCreateFence(device, &info, allocator, &fd->Fence);
        check_vk_result(err);
      }
    }

    for (uint32_t i = 0; i < g_MainWindowData.SemaphoreCount; i++)
    {
      Vulkan_FrameSemaphores *fsd = &g_MainWindowData.FrameSemaphores[i];
      VkSemaphoreCreateInfo info = {};
      info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
      err = vkCreateSemaphore(device, &info, allocator, &fsd->ImageAcquiredSemaphore);
      check_vk_result(err);
      err = vkCreateSemaphore(device, &info, allocator, &fsd->RenderCompleteSemaphore);
      check_vk_result(err);
    }
  }

  int VulkanRenderer::VulkanH_GetMinImageCountFromPresentMode(VkPresentModeKHR present_mode)
  {
    if (present_mode == VK_PRESENT_MODE_MAILBOX_KHR)
    {
      return 3;
    }
    if (present_mode == VK_PRESENT_MODE_FIFO_KHR || present_mode == VK_PRESENT_MODE_FIFO_RELAXED_KHR)
    {
      return 2;
    }
    if (present_mode == VK_PRESENT_MODE_IMMEDIATE_KHR)
    {
      return 1;
    }

    assert(0);
    return 1;
  }

  void VulkanRenderer::VulkanH_CreateWindowSwapChain(
      VkPhysicalDevice physical_device,
      VkDevice device,
      const VkAllocationCallbacks *allocator,
      int w,
      int h,
      uint32_t min_image_count)
  {
    VkResult err;
    VkSwapchainKHR old_swapchain = g_MainWindowData.Swapchain;
    g_MainWindowData.Swapchain = VK_NULL_HANDLE;
    err = vkDeviceWaitIdle(device);
    check_vk_result(err);

    for (uint32_t i = 0; i < g_MainWindowData.ImageCount; i++)
    {
      VulkanH_DestroyFrame(device, &g_MainWindowData.Frames[i], allocator);
    }
    for (uint32_t i = 0; i < g_MainWindowData.SemaphoreCount; i++)
    {
      VulkanH_DestroyFrameSemaphores(device, &g_MainWindowData.FrameSemaphores[i], allocator);
    }
    IM_FREE(g_MainWindowData.Frames);
    IM_FREE(g_MainWindowData.FrameSemaphores);
    g_MainWindowData.Frames = nullptr;
    g_MainWindowData.FrameSemaphores = nullptr;
    g_MainWindowData.ImageCount = 0;
    if (g_MainWindowData.RenderPass)
    {
      vkDestroyRenderPass(device, g_MainWindowData.RenderPass, allocator);
    }
    if (g_MainWindowData.Pipeline)
    {
      vkDestroyPipeline(device, g_MainWindowData.Pipeline, allocator);
    }

    if (min_image_count == 0)
    {
      min_image_count = VulkanH_GetMinImageCountFromPresentMode(g_MainWindowData.PresentMode);
    }

    {
      VkSwapchainCreateInfoKHR info = {};
      info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
      info.surface = g_MainWindowData.Surface;
      info.minImageCount = min_image_count;
      info.imageFormat = g_MainWindowData.SurfaceFormat.format;
      info.imageColorSpace = g_MainWindowData.SurfaceFormat.colorSpace;
      info.imageArrayLayers = 1;
      info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
      info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
      info.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
      info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
      info.presentMode = g_MainWindowData.PresentMode;
      info.clipped = VK_TRUE;
      info.oldSwapchain = old_swapchain;
      VkSurfaceCapabilitiesKHR cap;
      err = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device, g_MainWindowData.Surface, &cap);
      check_vk_result(err);
      // Frame capture copies the backbuffer out, which needs transfer-source
      // usage. Surfaces almost always allow it, and capture is skipped if not.
      swapchain_supports_capture_ = (cap.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
      if (swapchain_supports_capture_)
      {
        info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
      }
      if (info.minImageCount < cap.minImageCount)
      {
        info.minImageCount = cap.minImageCount;
      }
      else if (cap.maxImageCount != 0 && info.minImageCount > cap.maxImageCount)
      {
        info.minImageCount = cap.maxImageCount;
      }

      if (cap.currentExtent.width == 0xffffffff)
      {
        info.imageExtent.width = g_MainWindowData.Width = w;
        info.imageExtent.height = g_MainWindowData.Height = h;
      }
      else
      {
        info.imageExtent.width = g_MainWindowData.Width = cap.currentExtent.width;
        info.imageExtent.height = g_MainWindowData.Height = cap.currentExtent.height;
      }
      err = vkCreateSwapchainKHR(device, &info, allocator, &g_MainWindowData.Swapchain);
      check_vk_result(err);
      err = vkGetSwapchainImagesKHR(device, g_MainWindowData.Swapchain, &g_MainWindowData.ImageCount, nullptr);
      check_vk_result(err);
      VkImage backbuffers[16] = {};
      assert(g_MainWindowData.ImageCount >= min_image_count);
      err = vkGetSwapchainImagesKHR(device, g_MainWindowData.Swapchain, &g_MainWindowData.ImageCount, backbuffers);
      check_vk_result(err);

      assert(g_MainWindowData.Frames == nullptr && g_MainWindowData.FrameSemaphores == nullptr);
      g_MainWindowData.SemaphoreCount = g_MainWindowData.ImageCount + 1;
      g_MainWindowData.Frames =
          (Vulkan_Frame *)IM_ALLOC(sizeof(Vulkan_Frame) * g_MainWindowData.ImageCount);
      g_MainWindowData.FrameSemaphores =
          (Vulkan_FrameSemaphores *)IM_ALLOC(sizeof(Vulkan_FrameSemaphores) * g_MainWindowData.SemaphoreCount);
      std::memset(
          g_MainWindowData.Frames,
          0,
          sizeof(g_MainWindowData.Frames[0]) * g_MainWindowData.ImageCount);
      std::memset(
          g_MainWindowData.FrameSemaphores,
          0,
          sizeof(g_MainWindowData.FrameSemaphores[0]) * g_MainWindowData.SemaphoreCount);
      for (uint32_t i = 0; i < g_MainWindowData.ImageCount; i++)
      {
        g_MainWindowData.Frames[i].Backbuffer = backbuffers[i];
      }
    }
    if (old_swapchain)
    {
      vkDestroySwapchainKHR(device, old_swapchain, allocator);
    }

    if (g_MainWindowData.UseDynamicRendering == false)
    {
      VkFormat depthFormat = selectDepthFormat();
      VkAttachmentDescription attachments[2] = {};
      attachments[0].format = g_MainWindowData.SurfaceFormat.format;
      attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
      attachments[0].loadOp =
          g_MainWindowData.ClearEnable ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
      attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
      attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
      attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
      attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
      attachments[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

      attachments[1].format = depthFormat;
      attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
      attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
      attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
      attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
      attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
      attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
      attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

      VkAttachmentReference color_attachment = {};
      color_attachment.attachment = 0;
      color_attachment.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
      VkAttachmentReference depth_attachment = {};
      depth_attachment.attachment = 1;
      depth_attachment.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
      VkSubpassDescription subpass = {};
      subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
      subpass.colorAttachmentCount = 1;
      subpass.pColorAttachments = &color_attachment;
      subpass.pDepthStencilAttachment = &depth_attachment;
      VkSubpassDependency dependency = {};
      dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
      dependency.dstSubpass = 0;
      dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
      dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
      dependency.srcAccessMask = 0;
      dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                  VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
      VkRenderPassCreateInfo info = {};
      info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
      info.attachmentCount = 2;
      info.pAttachments = attachments;
      info.subpassCount = 1;
      info.pSubpasses = &subpass;
      info.dependencyCount = 1;
      info.pDependencies = &dependency;
      err = vkCreateRenderPass(device, &info, allocator, &g_MainWindowData.RenderPass);
      check_vk_result(err);
    }

    {
      VkImageViewCreateInfo info = {};
      info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
      info.viewType = VK_IMAGE_VIEW_TYPE_2D;
      info.format = g_MainWindowData.SurfaceFormat.format;
      info.components.r = VK_COMPONENT_SWIZZLE_R;
      info.components.g = VK_COMPONENT_SWIZZLE_G;
      info.components.b = VK_COMPONENT_SWIZZLE_B;
      info.components.a = VK_COMPONENT_SWIZZLE_A;
      VkImageSubresourceRange image_range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
      info.subresourceRange = image_range;
      for (uint32_t i = 0; i < g_MainWindowData.ImageCount; i++)
      {
        Vulkan_Frame *fd = &g_MainWindowData.Frames[i];
        info.image = fd->Backbuffer;
        err = vkCreateImageView(device, &info, allocator, &fd->BackbufferView);
        check_vk_result(err);
      }
    }

    if (g_MainWindowData.UseDynamicRendering == false)
    {
      for (uint32_t i = 0; i < g_MainWindowData.ImageCount; i++)
      {
        Vulkan_Frame *fd = &g_MainWindowData.Frames[i];
        if (!createDepthResources(fd, g_MainWindowData.Width, g_MainWindowData.Height))
        {
          hades::Log::error_tagged("vulkan", "failed to create depth resources for frame %u", i);
        }
      }

      VkImageView attachments[2];
      VkFramebufferCreateInfo info = {};
      info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
      info.renderPass = g_MainWindowData.RenderPass;
      info.attachmentCount = 2;
      info.pAttachments = attachments;
      info.width = g_MainWindowData.Width;
      info.height = g_MainWindowData.Height;
      info.layers = 1;
      for (uint32_t i = 0; i < g_MainWindowData.ImageCount; i++)
      {
        Vulkan_Frame *fd = &g_MainWindowData.Frames[i];
        attachments[0] = fd->BackbufferView;
        attachments[1] = fd->DepthView;
        err = vkCreateFramebuffer(device, &info, allocator, &fd->Framebuffer);
        check_vk_result(err);
      }
    }
  }

  void VulkanRenderer::VulkanH_CreateOrResizeWindow(
      VkInstance instance,
      VkPhysicalDevice physical_device,
      VkDevice device,
      uint32_t queue_family,
      const VkAllocationCallbacks *allocator,
      int width,
      int height,
      uint32_t min_image_count)
  {
    (void)instance;
    VulkanH_CreateWindowSwapChain(physical_device, device, allocator, width, height, min_image_count);
    VulkanH_CreateWindowCommandBuffers(physical_device, device, queue_family, allocator);
  }

  void VulkanRenderer::VulkanH_DestroyWindow(
      VkInstance instance,
      VkDevice device,
      const VkAllocationCallbacks *allocator)
  {
    vkDeviceWaitIdle(device);
    vkQueueWaitIdle(g_Queue);

    for (uint32_t i = 0; i < g_MainWindowData.ImageCount; i++)
    {
      VulkanH_DestroyFrame(device, &g_MainWindowData.Frames[i], allocator);
    }
    for (uint32_t i = 0; i < g_MainWindowData.SemaphoreCount; i++)
    {
      VulkanH_DestroyFrameSemaphores(device, &g_MainWindowData.FrameSemaphores[i], allocator);
    }
    IM_FREE(g_MainWindowData.Frames);
    IM_FREE(g_MainWindowData.FrameSemaphores);
    g_MainWindowData.Frames = nullptr;
    g_MainWindowData.FrameSemaphores = nullptr;
    vkDestroyPipeline(device, g_MainWindowData.Pipeline, allocator);
    vkDestroyRenderPass(device, g_MainWindowData.RenderPass, allocator);
    vkDestroySwapchainKHR(device, g_MainWindowData.Swapchain, allocator);
    vkDestroySurfaceKHR(instance, g_MainWindowData.Surface, allocator);

    g_MainWindowData = Vulkan_Window();
  }

  void VulkanRenderer::VulkanH_DestroyFrame(
      VkDevice device,
      Vulkan_Frame *fd,
      const VkAllocationCallbacks *allocator)
  {
    vkDestroyFence(device, fd->Fence, allocator);
    vkFreeCommandBuffers(device, fd->CommandPool, 1, &fd->CommandBuffer);
    vkDestroyCommandPool(device, fd->CommandPool, allocator);
    fd->Fence = VK_NULL_HANDLE;
    fd->CommandBuffer = VK_NULL_HANDLE;
    fd->CommandPool = VK_NULL_HANDLE;

    vkDestroyImageView(device, fd->BackbufferView, allocator);
    vkDestroyFramebuffer(device, fd->Framebuffer, allocator);
    destroyDepthResources(fd);
  }

  void VulkanRenderer::VulkanH_DestroyFrameSemaphores(
      VkDevice device,
      Vulkan_FrameSemaphores *fsd,
      const VkAllocationCallbacks *allocator)
  {
    vkDestroySemaphore(device, fsd->ImageAcquiredSemaphore, allocator);
    vkDestroySemaphore(device, fsd->RenderCompleteSemaphore, allocator);
    fsd->ImageAcquiredSemaphore = fsd->RenderCompleteSemaphore = VK_NULL_HANDLE;
  }

  bool VulkanRenderer::init(SDL_Window *window)
  {
    setup_vulkan(window);
    vulkan_initialized = true;

    if (!setup_window(window))
    {
      CleanupVulkan();
      vulkan_initialized = false;
      return false;
    }

    window_initialized = true;
    ensureMeshPipelineInitialized();
    return true;
  }

  void VulkanRenderer::init_imgui_backend()
  {
    if (imgui_backend_initialized)
    {
      return;
    }

    ImGui_ImplVulkan_InitInfo init_info = {};
    init_info.Instance = g_Instance;
    init_info.PhysicalDevice = g_PhysicalDevice;
    init_info.Device = g_Device;
    init_info.QueueFamily = g_QueueFamily;
    init_info.Queue = g_Queue;
    init_info.PipelineCache = g_PipelineCache;
    init_info.DescriptorPool = g_DescriptorPool;
    init_info.PipelineInfoMain.RenderPass = g_MainWindowData.RenderPass;
    init_info.PipelineInfoMain.Subpass = 0;
    init_info.MinImageCount = g_MinImageCount;
    init_info.ImageCount = g_MainWindowData.ImageCount;
    init_info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    init_info.Allocator = g_Allocator;
    init_info.CheckVkResultFn = check_vk_result;
    ImGui_ImplVulkan_Init(&init_info);
    imgui_backend_initialized = true;
    ensureSceneTargetsInitialized();
  }

  void VulkanRenderer::start_imgui_frame()
  {
    if (imgui_backend_initialized)
    {
      ImGui_ImplVulkan_NewFrame();
    }
  }

  void VulkanRenderer::render_frame(SDL_Window *window)
  {
    int fb_width, fb_height;
    SDL_GetWindowSize(window, &fb_width, &fb_height);

    if (fb_width > 0 && fb_height > 0 &&
        (g_SwapChainRebuild || g_MainWindowData.Width != fb_width || g_MainWindowData.Height != fb_height))
    {
      if (imgui_backend_initialized)
      {
        ImGui_ImplVulkan_SetMinImageCount(g_MinImageCount);
      }
      VulkanH_CreateOrResizeWindow(
          g_Instance,
          g_PhysicalDevice,
          g_Device,
          g_QueueFamily,
          g_Allocator,
          fb_width,
          fb_height,
          g_MinImageCount);
      g_MainWindowData.FrameIndex = 0;
      g_SwapChainRebuild = false;
    }
  }

  void VulkanRenderer::render_imgui(ImDrawData *draw_data)
  {
    ImVec4 clear_color = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);

    g_MainWindowData.ClearValue.color.float32[0] = clear_color.x * clear_color.w;
    g_MainWindowData.ClearValue.color.float32[1] = clear_color.y * clear_color.w;
    g_MainWindowData.ClearValue.color.float32[2] = clear_color.z * clear_color.w;
    g_MainWindowData.ClearValue.color.float32[3] = clear_color.w;
    FrameRender(draw_data);
    FramePresent();
  }

  void VulkanRenderer::shutdown_imgui_backend()
  {
    if (!imgui_backend_initialized)
    {
      return;
    }

    // Scene targets hold descriptor sets owned by the ImGui Vulkan backend, so
    // they have to go first: tearing them down afterwards would call
    // ImGui_ImplVulkan_RemoveTexture() with no backend data behind it. The
    // editor shuts the backend down before ~VulkanRenderer runs, so this is
    // where the targets actually die.
    if (scene_targets_)
    {
      scene_targets_->destroy();
      scene_targets_.reset();
    }
    scene_targets_initialized = false;

    ImGui_ImplVulkan_Shutdown();
    imgui_backend_initialized = false;
  }

  void VulkanRenderer::present_frame()
  {
    ImVec4 clear_color = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);

    g_MainWindowData.ClearValue.color.float32[0] = clear_color.x * clear_color.w;
    g_MainWindowData.ClearValue.color.float32[1] = clear_color.y * clear_color.w;
    g_MainWindowData.ClearValue.color.float32[2] = clear_color.z * clear_color.w;
    g_MainWindowData.ClearValue.color.float32[3] = clear_color.w;

    VkResult err;

    VkSemaphore image_acquired_semaphore =
        g_MainWindowData.FrameSemaphores[g_MainWindowData.SemaphoreIndex].ImageAcquiredSemaphore;
    VkSemaphore render_complete_semaphore =
        g_MainWindowData.FrameSemaphores[g_MainWindowData.SemaphoreIndex].RenderCompleteSemaphore;
    err = vkAcquireNextImageKHR(
        g_Device,
        g_MainWindowData.Swapchain,
        UINT64_MAX,
        image_acquired_semaphore,
        VK_NULL_HANDLE,
        &g_MainWindowData.FrameIndex);
    if (err == VK_ERROR_OUT_OF_DATE_KHR || err == VK_SUBOPTIMAL_KHR)
    {
      g_SwapChainRebuild = true;
      return;
    }
    check_vk_result(err);

    Vulkan_Frame *fd = &g_MainWindowData.Frames[g_MainWindowData.FrameIndex];
    {
      err = vkWaitForFences(g_Device, 1, &fd->Fence, VK_TRUE, UINT64_MAX);
      check_vk_result(err);
      err = vkResetFences(g_Device, 1, &fd->Fence);
      check_vk_result(err);
    }
    {
      err = vkResetCommandPool(g_Device, fd->CommandPool, 0);
      check_vk_result(err);
      VkCommandBufferBeginInfo info = {};
      info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
      info.flags |= VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
      err = vkBeginCommandBuffer(fd->CommandBuffer, &info);
      check_vk_result(err);
    }

    // Drain offscreen scene-target renders before opening the main render pass.
    if (mesh_pipeline_initialized && scene_targets_initialized &&
        !pending_target_renders_.empty())
    {
      for (const auto &p : pending_target_renders_)
      {
        scene_targets_->recordRender(
            fd->CommandBuffer, p.handle, p.list, *mesh_pipeline_, uiPipelineForRecording(),
            frame_counter_ % mesh_pipeline_->framesInFlight());
      }
      pending_target_renders_.clear();
    }

    {
      VkClearValue clearValues[2] = {};
      clearValues[0] = g_MainWindowData.ClearValue;
      clearValues[1].depthStencil = {1.0f, 0};
      VkRenderPassBeginInfo info = {};
      info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
      info.renderPass = g_MainWindowData.RenderPass;
      info.framebuffer = fd->Framebuffer;
      info.renderArea.extent.width = g_MainWindowData.Width;
      info.renderArea.extent.height = g_MainWindowData.Height;
      info.clearValueCount = 2;
      info.pClearValues = clearValues;
      vkCmdBeginRenderPass(fd->CommandBuffer, &info, VK_SUBPASS_CONTENTS_INLINE);
    }

    if (has_pending_main_scene_ && mesh_pipeline_initialized)
    {
      VkExtent2D ext{static_cast<uint32_t>(g_MainWindowData.Width),
                     static_cast<uint32_t>(g_MainWindowData.Height)};
      const uint32_t frameSlot = frame_counter_ % mesh_pipeline_->framesInFlight();
      mesh_pipeline_->drawRenderList(
          fd->CommandBuffer, g_MainWindowData.RenderPass,
          pending_main_scene_, ext, frameSlot);
      if (VulkanUiPipeline *ui = uiPipelineForRecording())
      {
        ui->drawUi(fd->CommandBuffer, g_MainWindowData.RenderPass,
                   pending_main_scene_, ext, frameSlot);
      }
      has_pending_main_scene_ = false;
    }

    vkCmdEndRenderPass(fd->CommandBuffer);
    ++frame_counter_;

    {
      VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
      VkSubmitInfo info = {};
      info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
      info.waitSemaphoreCount = 1;
      info.pWaitSemaphores = &image_acquired_semaphore;
      info.pWaitDstStageMask = &wait_stage;
      info.commandBufferCount = 1;
      info.pCommandBuffers = &fd->CommandBuffer;
      info.signalSemaphoreCount = 1;
      info.pSignalSemaphores = &render_complete_semaphore;
      err = vkEndCommandBuffer(fd->CommandBuffer);
      check_vk_result(err);
      err = vkQueueSubmit(g_Queue, 1, &info, fd->Fence);
      check_vk_result(err);
    }

    FramePresent();
  }

  // ---------------------------------------------------------------------------
  // Mesh pipeline + scene target glue
  // ---------------------------------------------------------------------------

  VkFormat VulkanRenderer::selectDepthFormat() const
  {
    const VkFormat candidates[] = {
        VK_FORMAT_D32_SFLOAT,
        VK_FORMAT_D32_SFLOAT_S8_UINT,
        VK_FORMAT_D24_UNORM_S8_UINT,
    };
    for (VkFormat f : candidates)
    {
      VkFormatProperties props{};
      vkGetPhysicalDeviceFormatProperties(g_PhysicalDevice, f, &props);
      if (props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)
        return f;
    }
    return VK_FORMAT_D32_SFLOAT;
  }

  bool VulkanRenderer::createDepthResources(Vulkan_Frame *frame, uint32_t width, uint32_t height)
  {
    if (!frame || width == 0 || height == 0) return false;

    VkFormat depthFormat = selectDepthFormat();

    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = depthFormat;
    ii.extent = {width, height, 1};
    ii.mipLevels = 1;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(g_Device, &ii, g_Allocator, &frame->DepthImage) != VK_SUCCESS)
      return false;

    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(g_Device, frame->DepthImage, &req);
    VkPhysicalDeviceMemoryProperties mp{};
    vkGetPhysicalDeviceMemoryProperties(g_PhysicalDevice, &mp);
    uint32_t typeIndex = UINT32_MAX;
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i)
    {
      if ((req.memoryTypeBits & (1u << i)) &&
          (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
      {
        typeIndex = i;
        break;
      }
    }
    if (typeIndex == UINT32_MAX) return false;

    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = typeIndex;
    if (vkAllocateMemory(g_Device, &ai, g_Allocator, &frame->DepthMemory) != VK_SUCCESS)
      return false;
    if (vkBindImageMemory(g_Device, frame->DepthImage, frame->DepthMemory, 0) != VK_SUCCESS)
      return false;

    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = frame->DepthImage;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = depthFormat;
    vi.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(g_Device, &vi, g_Allocator, &frame->DepthView) != VK_SUCCESS)
      return false;
    return true;
  }

  void VulkanRenderer::destroyDepthResources(Vulkan_Frame *frame)
  {
    if (!frame) return;
    if (frame->DepthView)   vkDestroyImageView(g_Device, frame->DepthView, g_Allocator);
    if (frame->DepthImage)  vkDestroyImage(g_Device, frame->DepthImage, g_Allocator);
    if (frame->DepthMemory) vkFreeMemory(g_Device, frame->DepthMemory, g_Allocator);
    frame->DepthView = VK_NULL_HANDLE;
    frame->DepthImage = VK_NULL_HANDLE;
    frame->DepthMemory = VK_NULL_HANDLE;
  }

  void VulkanRenderer::ensureMeshPipelineInitialized()
  {
    if (mesh_pipeline_initialized) return;
    if (g_Device == VK_NULL_HANDLE) return;
    mesh_pipeline_ = std::make_unique<VulkanMeshPipeline>();
    VulkanMeshPipeline::InitInfo info{};
    info.device = g_Device;
    info.physicalDevice = g_PhysicalDevice;
    info.queue = g_Queue;
    info.queueFamily = g_QueueFamily;
    info.framesInFlight = g_MainWindowData.ImageCount > 0 ? g_MainWindowData.ImageCount : 2;
    info.allocator = g_Allocator;
    if (!mesh_pipeline_->init(info))
    {
      hades::Log::warn_tagged("vulkan", "mesh pipeline init failed; scene rendering disabled");
      mesh_pipeline_.reset();
      return;
    }
    mesh_pipeline_initialized = true;

    // The UI pipeline records into the same render passes right after the
    // scene; failure only disables UI drawing, never the scene itself.
    ui_pipeline_ = std::make_unique<VulkanUiPipeline>();
    VulkanUiPipeline::InitInfo uiInfo{};
    uiInfo.device = g_Device;
    uiInfo.physicalDevice = g_PhysicalDevice;
    uiInfo.framesInFlight = info.framesInFlight;
    uiInfo.allocator = g_Allocator;
    if (!ui_pipeline_->init(uiInfo))
    {
      hades::Log::warn_tagged("vulkan", "UI pipeline init failed; in-game UI disabled");
      ui_pipeline_.reset();
      return;
    }
    ui_pipeline_initialized = true;
  }

  VulkanUiPipeline *VulkanRenderer::uiPipelineForRecording()
  {
    return ui_pipeline_initialized ? ui_pipeline_.get() : nullptr;
  }

  void VulkanRenderer::ensureSceneTargetsInitialized()
  {
    if (scene_targets_initialized) return;
    if (!imgui_backend_initialized || g_Device == VK_NULL_HANDLE) return;
    scene_targets_ = std::make_unique<VulkanSceneTargets>();
    VulkanSceneTargets::InitInfo info{};
    info.device = g_Device;
    info.physicalDevice = g_PhysicalDevice;
    info.queue = g_Queue;
    info.queueFamily = g_QueueFamily;
    info.colorFormat = g_MainWindowData.SurfaceFormat.format;
    info.depthFormat = selectDepthFormat();
    info.allocator = g_Allocator;
    if (!scene_targets_->init(info))
    {
      hades::Log::warn_tagged("vulkan", "scene targets init failed");
      scene_targets_.reset();
      return;
    }
    scene_targets_initialized = true;
  }

  void VulkanRenderer::render_scene_to_main(const RenderList &list)
  {
    if (!mesh_pipeline_initialized) return;
    pending_main_scene_ = list;
    has_pending_main_scene_ = true;
  }

  SceneTargetHandle VulkanRenderer::acquire_scene_target(int width, int height)
  {
    if (!scene_targets_initialized) return kInvalidSceneTarget;
    return scene_targets_->acquire(width, height);
  }

  bool VulkanRenderer::resize_scene_target(SceneTargetHandle target, int width, int height)
  {
    if (!scene_targets_initialized) return false;
    return scene_targets_->resize(target, width, height);
  }

  void *VulkanRenderer::render_scene_to_target(SceneTargetHandle target, const RenderList &list)
  {
    if (!scene_targets_initialized || !mesh_pipeline_initialized) return nullptr;
    if (target == kInvalidSceneTarget) return nullptr;
    // Queue for recording at frame begin; return the ImGui texture id now —
    // it is stable across renders of the same target.
    PendingTargetRender p;
    p.handle = target;
    p.list = list;
    pending_target_renders_.push_back(std::move(p));
    return scene_targets_->imguiSetFor(target);
  }

  void VulkanRenderer::release_scene_target(SceneTargetHandle target)
  {
    if (!scene_targets_initialized) return;
    scene_targets_->release(target);
  }
}
