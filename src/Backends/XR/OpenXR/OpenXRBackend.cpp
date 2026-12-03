#include <Lighthouse/Backends/XR/OpenXR/OpenXRBackend.hpp>
#include <Lighthouse/Engine/Rendering/IRenderDevice.hpp>
#include <spdlog/spdlog.h>
#ifdef XR_USE_GRAPHICS_API_VULKAN
#include <vulkan/vulkan.h>
#endif
#ifdef XR_USE_PLATFORM_EGL
#include <EGL/egl.h>
#include <GL/gl.h>
#endif
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <vector>

#include <algorithm>
#include <stdexcept>
#include <string>

namespace Lighthouse
{
namespace
{

void Check(XrInstance instance, XrResult result, const char* operation)
{
  if (XR_SUCCEEDED(result))
    return;
  char name[XR_MAX_RESULT_STRING_SIZE]{};
  const auto detail = instance && XR_SUCCEEDED(xrResultToString(instance, result, name))
      ? std::string(name) : std::to_string(result);
  throw std::runtime_error(std::string(operation) + " failed: " + detail);
}

template <typename Function>
Function Load(XrInstance instance, const char* name)
{
  PFN_xrVoidFunction function{};
  Check(instance, xrGetInstanceProcAddr(instance, name, &function), name);
  return reinterpret_cast<Function>(function);
}


#ifdef XR_USE_GRAPHICS_API_VULKAN
void CheckVulkan(VkResult result, const char* operation)
{
  if (result != VK_SUCCESS)
    throw std::runtime_error(std::string(operation) + " failed: VkResult " +
                             std::to_string(result));
}

#endif
} // namespace

struct OpenXRBackend::Impl final : IGraphicsDeviceInterop
{
  struct Session;
  XrInstance m_instance{};
  XrSystemId m_system{};
#ifdef XR_USE_GRAPHICS_API_VULKAN
  XrGraphicsRequirementsVulkan2KHR m_requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR};
#endif
  bool vulkan{}, openGL{};
  XRSystemInfo properties;
  bool sessionActive{};

  ~Impl() override
  {
    if (m_instance)
      xrDestroyInstance(m_instance);
  }

  bool SupportsGraphicsAPI(std::string_view api) const noexcept override
  {
    return (api == "Vulkan" && vulkan) || (api == "OpenGL" && openGL);
  }
  std::uintptr_t CreateNativeInstance(const NativeGraphicsRequest&) const override;
  std::uintptr_t SelectNativeAdapter(std::string_view, std::uintptr_t) const override;
  std::uintptr_t CreateNativeDevice(const NativeGraphicsRequest&, std::uintptr_t) const override;
};

OpenXRBackend::OpenXRBackend() : m_impl(std::make_unique<Impl>()) {}
OpenXRBackend::~OpenXRBackend() = default;

const IGraphicsDeviceInterop* OpenXRBackend::GraphicsInterop() const noexcept
{
  return m_impl.get();
}

const XRSystemInfo& OpenXRBackend::SystemInfo() const noexcept
{
  return m_impl->properties;
}

void OpenXRBackend::Initialize(std::string_view applicationName)
{
  auto& m_instance = m_impl->m_instance;
  auto& m_system = m_impl->m_system;
  if (m_instance)
    throw std::logic_error("OpenXR backend is already initialized");

  std::uint32_t count{};
  Check(XR_NULL_HANDLE, xrEnumerateInstanceExtensionProperties(nullptr, 0, &count, nullptr),
        "xrEnumerateInstanceExtensionProperties");
  std::vector<XrExtensionProperties> supported(count, {XR_TYPE_EXTENSION_PROPERTIES});
  Check(XR_NULL_HANDLE, xrEnumerateInstanceExtensionProperties(nullptr, count, &count, supported.data()),
        "xrEnumerateInstanceExtensionProperties");
  const auto supports = [&](std::string_view name)
  {
    return std::ranges::any_of(supported, [&](const auto& property)
                             { return name == property.extensionName; });
  };
  std::vector<const char*> extensions;
#ifdef XR_USE_GRAPHICS_API_VULKAN
  if (supports(XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME))
  {
    extensions.push_back(XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME);
    m_impl->vulkan = true;
  }
#endif
#ifdef XR_USE_PLATFORM_EGL
  if (supports(XR_KHR_OPENGL_ENABLE_EXTENSION_NAME) && supports(XR_MNDX_EGL_ENABLE_EXTENSION_NAME))
  {
    extensions.push_back(XR_KHR_OPENGL_ENABLE_EXTENSION_NAME);
    extensions.push_back(XR_MNDX_EGL_ENABLE_EXTENSION_NAME);
    m_impl->openGL = true;
  }
#endif
  if (extensions.empty())
    throw std::runtime_error("OpenXR runtime has no supported graphics bindings");
  XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
  const auto length = std::min(applicationName.size(),
                               sizeof(info.applicationInfo.applicationName) - 1);
  if (length)
    std::copy_n(applicationName.data(), length, info.applicationInfo.applicationName);
  else
    std::copy_n("Lighthouse", 10, info.applicationInfo.applicationName);
  std::copy_n("Lighthouse", 10, info.applicationInfo.engineName);
  info.applicationInfo.apiVersion = XR_API_VERSION_1_0;
  info.enabledExtensionCount = extensions.size();
  info.enabledExtensionNames = extensions.data();
  Check(XR_NULL_HANDLE, xrCreateInstance(&info, &m_instance), "xrCreateInstance");
  XrInstanceProperties runtime{XR_TYPE_INSTANCE_PROPERTIES};
  Check(m_instance, xrGetInstanceProperties(m_instance, &runtime),
        "xrGetInstanceProperties");

  XrSystemGetInfo systemInfo{XR_TYPE_SYSTEM_GET_INFO};
  systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
  Check(m_instance, xrGetSystem(m_instance, &systemInfo, &m_system), "xrGetSystem");
  XrSystemProperties system{XR_TYPE_SYSTEM_PROPERTIES};
  Check(m_instance, xrGetSystemProperties(m_instance, m_system, &system),
        "xrGetSystemProperties");
#ifdef XR_USE_GRAPHICS_API_VULKAN
  if (m_impl->vulkan)
  {
    const auto requirements = Load<PFN_xrGetVulkanGraphicsRequirements2KHR>(
        m_instance, "xrGetVulkanGraphicsRequirements2KHR");
    Check(m_instance, requirements(m_instance, m_system, &m_impl->m_requirements),
          "xrGetVulkanGraphicsRequirements2KHR");
  }
#endif
  m_impl->properties = {runtime.runtimeName, system.systemName,
      system.trackingProperties.orientationTracking != 0,
      system.trackingProperties.positionTracking != 0,
      system.graphicsProperties.maxSwapchainImageWidth,
      system.graphicsProperties.maxSwapchainImageHeight,
      system.graphicsProperties.maxLayerCount};
}

std::uintptr_t OpenXRBackend::Impl::CreateNativeInstance(const NativeGraphicsRequest& request) const
{
#ifdef XR_USE_GRAPHICS_API_VULKAN
  const auto& vkInfo = *static_cast<const VkInstanceCreateInfo*>(request.parameters);
  const auto loader = reinterpret_cast<PFN_vkGetInstanceProcAddr>(request.loader);
  const auto api = vkInfo.pApplicationInfo->apiVersion;
  const auto version = XR_MAKE_VERSION(VK_API_VERSION_MAJOR(api), VK_API_VERSION_MINOR(api), 0);
  if (version < m_requirements.minApiVersionSupported ||
      version > m_requirements.maxApiVersionSupported)
    throw std::runtime_error("The OpenXR runtime's Vulkan version range does not include Lighthouse's Vulkan API version");

  const auto create = Load<PFN_xrCreateVulkanInstanceKHR>(m_instance, "xrCreateVulkanInstanceKHR");
  XrVulkanInstanceCreateInfoKHR info{XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR};
  info.systemId = m_system;
  info.pfnGetInstanceProcAddr = loader;
  info.vulkanCreateInfo = &vkInfo;
  VkInstance instance{};
  VkResult result{};
  Check(m_instance, create(m_instance, &info, &instance, &result), "xrCreateVulkanInstanceKHR");
  CheckVulkan(result, "xrCreateVulkanInstanceKHR");
  return reinterpret_cast<std::uintptr_t>(instance);
#else
  throw std::logic_error("No native instance creation provider");
#endif
}

std::uintptr_t OpenXRBackend::Impl::SelectNativeAdapter(std::string_view, std::uintptr_t instance) const
{
#ifdef XR_USE_GRAPHICS_API_VULKAN
  const auto select = Load<PFN_xrGetVulkanGraphicsDevice2KHR>(
      m_instance, "xrGetVulkanGraphicsDevice2KHR");
  XrVulkanGraphicsDeviceGetInfoKHR info{XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR};
  info.systemId = m_system;
  info.vulkanInstance = reinterpret_cast<VkInstance>(instance);
  VkPhysicalDevice physical{};
  Check(m_instance, select(m_instance, &info, &physical), "xrGetVulkanGraphicsDevice2KHR");
  return reinterpret_cast<std::uintptr_t>(physical);
#else
  throw std::logic_error("No native adapter selection provider");
#endif
}

std::uintptr_t OpenXRBackend::Impl::CreateNativeDevice(
    const NativeGraphicsRequest& request, std::uintptr_t physical) const
{
#ifdef XR_USE_GRAPHICS_API_VULKAN
  const auto& vkInfo = *static_cast<const VkDeviceCreateInfo*>(request.parameters);
  const auto loader = reinterpret_cast<PFN_vkGetInstanceProcAddr>(request.loader);
  const auto create = Load<PFN_xrCreateVulkanDeviceKHR>(m_instance, "xrCreateVulkanDeviceKHR");
  XrVulkanDeviceCreateInfoKHR info{XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR};
  info.systemId = m_system;
  info.pfnGetInstanceProcAddr = loader;
  info.vulkanPhysicalDevice = reinterpret_cast<VkPhysicalDevice>(physical);
  info.vulkanCreateInfo = &vkInfo;
  VkDevice device{};
  VkResult result{};
  Check(m_instance, create(m_instance, &info, &device, &result), "xrCreateVulkanDeviceKHR");
  CheckVulkan(result, "xrCreateVulkanDeviceKHR");
  return reinterpret_cast<std::uintptr_t>(device);
#else
  throw std::logic_error("No native device creation provider");
#endif
}

struct OpenXRBackend::Impl::Session final : IXRSession
{
  struct Swapchain
  {
    XrSwapchain handle{};
    std::vector<AcquiredSwapchainImage> images;
    bool waited{};
  };

  Impl& backend;
  IRenderDevice& device;
  XrSession session{};
  XrSpace space{};
  XrViewConfigurationType configuration{XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO};
  XrEnvironmentBlendMode blend{};
  XRSessionState state{XRSessionState::Idle};
  bool running{}, begun{};
  XrFrameState timing{XR_TYPE_FRAME_STATE};
  std::vector<Swapchain> swapchains;
  std::vector<XRProjectionTarget> targets;
  std::vector<XrView> located;
  std::vector<XRProjectionView> views;
  std::vector<XrCompositionLayerProjectionView> projection;

  Session(Impl& backend, IRenderDevice& device) : backend(backend), device(device) {}
  ~Session() override
  {
    try
    {
      EndFrame(false);
      if (session)
        RetireRuntimeWork();
    }
    catch (const std::exception& error)
    {
      spdlog::error("OpenXR session teardown: {}", error.what());
    }
    for (const auto& swapchain : swapchains)
    {
      for (const auto& image : swapchain.images)
      {
        try { device.DestroyImportedImage(image.image); }
        catch (const std::exception& error)
        {
          spdlog::error("OpenXR swapchain image teardown: {}", error.what());
        }
      }
      if (swapchain.handle)
        xrDestroySwapchain(swapchain.handle);
    }
    if (space)
      xrDestroySpace(space);
    if (session)
      xrDestroySession(session);
    backend.sessionActive = false;
  }

  void RetireRuntimeWork()
  {
    // The runtime can enqueue its own work during frame submission. Queue 0
    // is the binding used by the session and the graph. Retire that work
    // before destroying runtime-owned swapchains, including their commands.
    const auto fence = device.CreateFence();
    try
    {
      device.GetQueue(0)->Submit(QueueSubmitInfo{}, fence);
      if (!device.WaitForFence(fence))
        throw std::runtime_error("OpenXR graphics queue did not retire");
    }
    catch (...)
    {
      device.DestroyFence(fence);
      throw;
    }
    device.DestroyFence(fence);
  }

  void CheckResult(XrResult result, const char* operation) const
  {
    Check(backend.m_instance, result, operation);
  }

  void Initialize()
  {
    const auto binding = device.GetNativeGraphicsBinding(0);
    if (!backend.SupportsGraphicsAPI(binding.api))
      throw std::runtime_error("OpenXR runtime cannot bind the active graphics API");
    XrSessionCreateInfo create{XR_TYPE_SESSION_CREATE_INFO};
#ifdef XR_USE_GRAPHICS_API_VULKAN
    XrGraphicsBindingVulkan2KHR vulkan{XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR};
    if (binding.api == "Vulkan")
    {
      if (!binding.device || backend.SelectNativeAdapter(binding.api, binding.instance) != binding.adapter)
        throw std::runtime_error("OpenXR requires a runtime-compatible Vulkan device");
      vulkan.instance = reinterpret_cast<VkInstance>(binding.instance);
      vulkan.physicalDevice = reinterpret_cast<VkPhysicalDevice>(binding.adapter);
      vulkan.device = reinterpret_cast<VkDevice>(binding.device);
      vulkan.queueFamilyIndex = binding.queueFamily;
      vulkan.queueIndex = binding.queueIndex;
      create.next = &vulkan;
    }
#endif
#ifdef XR_USE_PLATFORM_EGL
    XrGraphicsBindingEGLMNDX egl{XR_TYPE_GRAPHICS_BINDING_EGL_MNDX};
    if (binding.api == "OpenGL")
    {
      if (!binding.context || !binding.display || !binding.loader)
        throw std::runtime_error("OpenXR requires a valid OpenGL EGL binding");
      const auto getRequirements = Load<PFN_xrGetOpenGLGraphicsRequirementsKHR>(
          backend.m_instance, "xrGetOpenGLGraphicsRequirementsKHR");
      XrGraphicsRequirementsOpenGLKHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
      CheckResult(getRequirements(backend.m_instance, backend.m_system, &requirements),
                  "xrGetOpenGLGraphicsRequirementsKHR");
      const auto version = XR_MAKE_VERSION(binding.apiMajor, binding.apiMinor, 0);
      if (version < requirements.minApiVersionSupported ||
          version > requirements.maxApiVersionSupported)
        throw std::runtime_error("OpenGL context version is outside the OpenXR runtime's supported range");
      egl.getProcAddress = reinterpret_cast<PFN_xrEglGetProcAddressMNDX>(binding.loader);
      egl.display = reinterpret_cast<EGLDisplay>(binding.display);
      egl.config = reinterpret_cast<EGLConfig>(binding.configuration);
      egl.context = reinterpret_cast<EGLContext>(binding.context);
      create.next = &egl;
    }
#endif
    create.systemId = backend.m_system;

    std::uint32_t count{};
    CheckResult(xrEnumerateViewConfigurationViews(backend.m_instance, backend.m_system,
        configuration, 0, &count, nullptr), "xrEnumerateViewConfigurationViews");
    if (!count)
      throw std::runtime_error("OpenXR returned no projection views");
    std::vector<XrViewConfigurationView> recommendations(count, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    CheckResult(xrEnumerateViewConfigurationViews(backend.m_instance, backend.m_system,
        configuration, count, &count, recommendations.data()), "xrEnumerateViewConfigurationViews");

    std::uint32_t blendCount{};
    CheckResult(xrEnumerateEnvironmentBlendModes(backend.m_instance, backend.m_system,
        configuration, 0, &blendCount, nullptr), "xrEnumerateEnvironmentBlendModes");
    if (!blendCount)
      throw std::runtime_error("OpenXR returned no environment blend modes");
    std::vector<XrEnvironmentBlendMode> modes(blendCount);
    CheckResult(xrEnumerateEnvironmentBlendModes(backend.m_instance, backend.m_system,
        configuration, blendCount, &blendCount, modes.data()), "xrEnumerateEnvironmentBlendModes");
    blend = modes.front();

    CheckResult(xrCreateSession(backend.m_instance, &create, &session), "xrCreateSession");
    XrReferenceSpaceCreateInfo reference{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    reference.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    reference.poseInReferenceSpace.orientation.w = 1.f;
    CheckResult(xrCreateReferenceSpace(session, &reference, &space), "xrCreateReferenceSpace");

    std::uint32_t formatCount{};
    CheckResult(xrEnumerateSwapchainFormats(session, 0, &formatCount, nullptr), "xrEnumerateSwapchainFormats");
    std::vector<std::int64_t> formats(formatCount);
    CheckResult(xrEnumerateSwapchainFormats(session, formatCount, &formatCount, formats.data()),
                "xrEnumerateSwapchainFormats");
    std::vector<std::pair<std::int64_t, ImageFormat>> preferred;
#ifdef XR_USE_GRAPHICS_API_VULKAN
    if (binding.api == "Vulkan")
      preferred = {{VK_FORMAT_R8G8B8A8_SRGB, ImageFormat::RGBA8Srgb},
                   {VK_FORMAT_B8G8R8A8_SRGB, ImageFormat::BGRA8Srgb},
                   {VK_FORMAT_R8G8B8A8_UNORM, ImageFormat::RGBA8},
                   {VK_FORMAT_B8G8R8A8_UNORM, ImageFormat::BGRA8}};
#endif
#ifdef XR_USE_PLATFORM_EGL
    if (binding.api == "OpenGL")
      preferred = {{GL_SRGB8_ALPHA8, ImageFormat::RGBA8Srgb}, {GL_RGBA8, ImageFormat::RGBA8}};
#endif
    const auto selected = std::ranges::find_if(preferred, [&](const auto& format)
        { return std::ranges::find(formats, format.first) != formats.end(); });
    if (selected == std::end(preferred))
      throw std::runtime_error("OpenXR returned no supported color format");

    swapchains.resize(count);
    targets.resize(count);
    located.resize(count, {XR_TYPE_VIEW});
    projection.resize(count, {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW});
    views.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
      auto& swapchain = swapchains[i];
      const auto& recommendation = recommendations[i];
      auto& target = targets[i];
      target = {recommendation.recommendedImageRectWidth,
                recommendation.recommendedImageRectHeight, selected->second};
      XrSwapchainCreateInfo swap{XR_TYPE_SWAPCHAIN_CREATE_INFO};
      swap.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
      swap.format = selected->first;
      swap.sampleCount = swap.faceCount = swap.arraySize = swap.mipCount = 1;
      swap.width = target.width;
      swap.height = target.height;
      CheckResult(xrCreateSwapchain(session, &swap, &swapchain.handle), "xrCreateSwapchain");

      std::uint32_t imageCount{};
      CheckResult(xrEnumerateSwapchainImages(swapchain.handle, 0, &imageCount, nullptr),
                  "xrEnumerateSwapchainImages");
      swapchain.images.reserve(imageCount);
      const auto registerImages = [&]<typename Native>(XrStructureType type)
      {
        std::vector<Native> native(imageCount, Native{type});
        CheckResult(xrEnumerateSwapchainImages(swapchain.handle, imageCount, &imageCount,
            reinterpret_cast<XrSwapchainImageBaseHeader*>(native.data())), "xrEnumerateSwapchainImages");
        for (std::uint32_t index = 0; index < imageCount; ++index)
        {
          const auto nativeHandle = []<typename Handle>(Handle handle)
          {
            if constexpr (std::is_pointer_v<Handle>)
              return reinterpret_cast<std::uintptr_t>(handle);
            else
              return static_cast<std::uintptr_t>(handle);
          }(native[index].image);
          const auto image = device.CreateImportedImage({
              nativeHandle, {.width = target.width, .height = target.height, .format = target.format,
                             .usage = ImageUsage::ColorAttachment}});
          auto& registered = swapchain.images.emplace_back();
          registered.image = image;
          registered.view = device.CreateImageView({.image = image});
        }
      };
#ifdef XR_USE_GRAPHICS_API_VULKAN
      if (binding.api == "Vulkan")
        registerImages.template operator()<XrSwapchainImageVulkan2KHR>(XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR);
#endif
#ifdef XR_USE_PLATFORM_EGL
      if (binding.api == "OpenGL")
        registerImages.template operator()<XrSwapchainImageOpenGLKHR>(XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR);
#endif
      projection[i].subImage.swapchain = swapchain.handle;
      projection[i].subImage.imageRect.extent = {static_cast<std::int32_t>(target.width),
                                                 static_cast<std::int32_t>(target.height)};
    }
  }

  std::span<const XRProjectionTarget> Targets() const noexcept override { return targets; }
  std::span<const XRProjectionView> Views() const noexcept override { return views; }
  XRSessionState State() const noexcept override { return state; }
  bool IsRunning() const noexcept override { return running; }
  std::chrono::nanoseconds PredictedDisplayPeriod() const noexcept override
  {
    return std::chrono::nanoseconds(timing.predictedDisplayPeriod);
  }

  void PollEvents()
  {
    for (;;)
    {
      XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
      const auto result = xrPollEvent(backend.m_instance, &event);
      if (result == XR_EVENT_UNAVAILABLE)
        return;
      CheckResult(result, "xrPollEvent");
      if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING)
      {
        state = XRSessionState::Lost;
        running = false;
        return;
      }
      if (event.type != XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)
        continue;
      const auto& change = reinterpret_cast<const XrEventDataSessionStateChanged&>(event);
      if (change.session != session)
        continue;
      switch (change.state)
      {
      case XR_SESSION_STATE_IDLE: state = XRSessionState::Idle; break;
      case XR_SESSION_STATE_READY: {
        state = XRSessionState::Ready;
        XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
        begin.primaryViewConfigurationType = configuration;
        CheckResult(xrBeginSession(session, &begin), "xrBeginSession");
        running = true;
        break;
      }
      case XR_SESSION_STATE_SYNCHRONIZED: state = XRSessionState::Synchronized; break;
      case XR_SESSION_STATE_VISIBLE: state = XRSessionState::Visible; break;
      case XR_SESSION_STATE_FOCUSED: state = XRSessionState::Focused; break;
      case XR_SESSION_STATE_STOPPING:
        state = XRSessionState::Stopping;
        CheckResult(xrEndSession(session), "xrEndSession");
        running = false;
        break;
      case XR_SESSION_STATE_EXITING: state = XRSessionState::Exiting; running = false; return;
      case XR_SESSION_STATE_LOSS_PENDING: state = XRSessionState::Lost; running = false; return;
      default: break;
      }
    }
  }

  void BeginFrame() override
  {
    // Frame pacing may block. Hold a current context only for calls that may
    // interact with the graphics binding.
    if (begun)
      throw std::logic_error("End the previous OpenXR frame before starting another");
    PollEvents();
    if (!running)
      return;

    const auto waited = xrWaitFrame(session, nullptr, &timing);
    CheckResult(waited, "xrWaitFrame");
    device.WithNativeGraphicsContext([&] { AcquireFrame(waited); });
  }

  void AcquireFrame(XrResult waited)
  {
    const auto begin = xrBeginFrame(session, nullptr);
    CheckResult(begin, "xrBeginFrame");
    begun = true;
    if (waited == XR_SESSION_LOSS_PENDING || begin == XR_SESSION_LOSS_PENDING)
    {
      state = XRSessionState::Lost;
      running = false;
      return;
    }
    if (!timing.shouldRender)
      return;

    XrViewLocateInfo info{XR_TYPE_VIEW_LOCATE_INFO};
    info.viewConfigurationType = configuration;
    info.displayTime = timing.predictedDisplayTime;
    info.space = space;
    XrViewState tracking{XR_TYPE_VIEW_STATE};
    std::uint32_t count{};
    CheckResult(xrLocateViews(session, &info, &tracking, located.size(), &count, located.data()),
                "xrLocateViews");
    constexpr auto valid = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT;
    if ((tracking.viewStateFlags & valid) != valid || count != targets.size())
      return;

    for (std::size_t i = 0; i < count; ++i)
    {
      auto& swapchain = swapchains[i];
      std::uint32_t index{};
      CheckResult(xrAcquireSwapchainImage(swapchain.handle, nullptr, &index),
                  "xrAcquireSwapchainImage");
      XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
      wait.timeout = XR_INFINITE_DURATION;
      CheckResult(xrWaitSwapchainImage(swapchain.handle, &wait), "xrWaitSwapchainImage");
      swapchain.waited = true;
      const auto& view = located[i];
      projection[i].pose = view.pose;
      projection[i].fov = view.fov;
      views.push_back({swapchain.images.at(index),
                       {view.pose.position.x, view.pose.position.y, view.pose.position.z},
                       {view.pose.orientation.x, view.pose.orientation.y,
                        view.pose.orientation.z, view.pose.orientation.w},
                       view.fov.angleLeft, view.fov.angleRight,
                       view.fov.angleUp, view.fov.angleDown});
    }
  }

  void EndFrame(bool submitProjection) override
  {
    if (begun)
      device.WithNativeGraphicsContext([&] { ReleaseFrame(submitProjection); });
  }

  void ReleaseFrame(bool submitProjection)
  {
    XrResult releaseResult = XR_SUCCESS;
    for (auto& swapchain : swapchains)
    {
      if (!swapchain.waited)
        continue;
      const auto result = xrReleaseSwapchainImage(swapchain.handle, nullptr);
      if (XR_FAILED(result))
        releaseResult = result;
      swapchain.waited = false;
    }
    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    layer.space = space;
    layer.viewCount = projection.size();
    layer.views = projection.data();
    const auto* header = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer);
    XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
    end.displayTime = timing.predictedDisplayTime;
    end.environmentBlendMode = blend;
    if (submitProjection && views.size() == targets.size() && XR_SUCCEEDED(releaseResult))
    {
      end.layerCount = 1;
      end.layers = &header;
    }
    views.clear();
    begun = false;
    const auto result = xrEndFrame(session, &end);
    CheckResult(releaseResult, "xrReleaseSwapchainImage");
    CheckResult(result, "xrEndFrame");
  }
};

std::unique_ptr<IXRSession> OpenXRBackend::CreateSession(IRenderDevice& device)
{
  if (!m_impl->m_instance || m_impl->sessionActive)
    throw std::logic_error("OpenXR requires an initialized backend and supports one active session");
  auto session = std::make_unique<Impl::Session>(*m_impl, device);
  session->Initialize();
  m_impl->sessionActive = true;
  return session;
}
} // namespace Lighthouse
