#include <Lighthouse/Backends/IO/OpenXR/OpenXRBackend.hpp>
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

#include <cstring>
#include <functional>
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
  const auto detail =
      instance && XR_SUCCEEDED(xrResultToString(instance, result, name))
          ? std::string(name)
          : std::to_string(result);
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
  XrGraphicsRequirementsVulkan2KHR m_requirements{
      XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR};
#endif
  bool vulkan{}, openGL{};
  XRSystemInfo properties;
  bool sessionActive{};
  bool available{};
  std::uint64_t identity{AllocateIOIdentity()};
  std::array<InputDeviceState, 3> input;
  std::vector<XRViewConfiguration> configurations;
  struct Device : IInputDevice
  {
    std::shared_ptr<Impl> owner;
    InputDeviceInfo info;
    bool closed{};
    Device(std::shared_ptr<Impl> owner, InputDeviceInfo info)
        : owner(std::move(owner)), info(std::move(info))
    {
    }
    const InputDeviceInfo& Info() const noexcept override
    {
      return info;
    }
    void Close() noexcept override
    {
      closed = true;
    }
    InputDeviceState ReadState() const override
    {
      return !closed && owner->available ? owner->input.at(info.id.device - 1)
                                         : InputDeviceState{};
    }
  };
  struct Display final : Device, IXRDisplayDevice
  {
    using Device::Device;
    const XRSystemInfo& SystemInfo() const noexcept override
    {
      return owner->properties;
    }
    std::vector<XRViewConfiguration> ViewConfigurations() const override
    {
      return owner->configurations;
    }
    std::unique_ptr<IXRSession> CreateSession(IRenderDevice&) override;
  };

  ~Impl() override
  {
    if (m_instance)
      xrDestroyInstance(m_instance);
  }

  bool SupportsGraphicsAPI(std::string_view api) const noexcept override
  {
    return (api == "Vulkan" && vulkan) || (api == "OpenGL" && openGL);
  }
  std::uintptr_t
  CreateNativeInstance(const NativeGraphicsRequest&) const override;
  std::uintptr_t SelectNativeAdapter(std::string_view,
                                     std::uintptr_t) const override;
  std::uintptr_t CreateNativeDevice(const NativeGraphicsRequest&,
                                    std::uintptr_t) const override;
};

OpenXRBackend::OpenXRBackend() : m_impl(std::make_shared<Impl>()) {}
OpenXRBackend::~OpenXRBackend()
{
  Shutdown();
}

const IGraphicsDeviceInterop* OpenXRBackend::GraphicsInterop() const noexcept
{
  return m_impl.get();
}

const XRSystemInfo& OpenXRBackend::SystemInfo() const noexcept
{
  return m_impl->properties;
}

bool OpenXRBackend::Initialize(const IOBackendContext& context,
                               std::string& diagnostic)
{
  try
  {
    Initialize(context.applicationName);
    diagnostic.clear();
    return true;
  }
  catch (const std::exception& e)
  {
    diagnostic = e.what();
    Shutdown();
    return false;
  }
}
bool OpenXRBackend::Initialize(WindowManager& windows, std::string& diagnostic)
{
  return Initialize({windows, "Lighthouse"}, diagnostic);
}
void OpenXRBackend::Shutdown() noexcept
{
  m_impl->available = false;
  for (auto& state : m_impl->input)
    state = {};
  // Existing sessions retain the instance until their teardown has completed.
}
std::vector<InputDeviceInfo> OpenXRBackend::Enumerate(InputDeviceType type)
{
  std::vector<InputDeviceInfo> result;
  if (!m_impl->available)
    return result;
  const auto group = "OpenXR:" + std::to_string(m_impl->identity);
  if (type == InputDeviceType::Headset)
  {
    InputDeviceInfo head{{m_impl->identity, 1},
                         type,
                         m_impl->properties.systemName,
                         IODeviceCapability::Input |
                             IODeviceCapability::XRDisplay |
                             IODeviceCapability::SpatialTracking,
                         group,
                         "head"};
    head.controls = {{InputControl::Pose(XRControl::HeadPose), "Head pose"}};
    result.push_back(std::move(head));
  }
  if (type == InputDeviceType::Controller)
    for (int hand = 0; hand < 2; ++hand)
    {
      InputDeviceInfo info{
          {m_impl->identity, std::uint64_t(hand + 2)},
          type,
          hand == 0 ? "OpenXR left controller" : "OpenXR right controller",
          IODeviceCapability::Input | IODeviceCapability::SpatialTracking,
          group,
          hand == 0 ? "left_hand" : "right_hand"};
      info.controls = {
          {InputControl::Pose(XRControl::GripPose), "Grip pose"},
          {InputControl::Pose(XRControl::AimPose), "Aim pose"},
          {InputControl::Axis(XRControl::Trigger), "Trigger"},
          {InputControl::Axis(XRControl::Squeeze), "Squeeze"},
          {InputControl::Axis2D(XRControl::Thumbstick), "Thumbstick"},
          {InputControl::Button(XRControl::ThumbstickClick),
           "Thumbstick click"},
          {InputControl::Button(XRControl::PrimaryButton), "Primary"},
          {InputControl::Button(XRControl::SecondaryButton), "Secondary"},
          {InputControl::Axis3D(XRControl::LinearVelocity),
           "Grip linear velocity"},
          {InputControl::Axis3D(XRControl::AngularVelocity),
           "Grip angular velocity"}};
      if (hand == 0)
        info.controls.push_back(
            {InputControl::Button(XRControl::Menu), "Menu"});
      result.push_back(std::move(info));
    }
  return result;
}
std::shared_ptr<IInputDevice> OpenXRBackend::OpenDevice(InputDeviceID id,
                                                        WindowHandle)
{
  for (auto& info : EnumerateDevices())
    if (info.id == id)
    {
      if (info.type == InputDeviceType::Headset)
        return std::make_shared<Impl::Display>(m_impl, std::move(info));
      return std::make_shared<Impl::Device>(m_impl, std::move(info));
    }
  throw std::invalid_argument("OpenXR device unavailable or foreign ID");
}

void OpenXRBackend::Initialize(std::string_view applicationName)
{
  auto& m_instance = m_impl->m_instance;
  auto& m_system = m_impl->m_system;
  if (m_instance)
  {
    if (m_impl->available)
      throw std::logic_error("OpenXR backend is already initialized");
    m_impl = std::make_shared<Impl>();
    Initialize(applicationName);
    return;
  }

  std::uint32_t count{};
  Check(XR_NULL_HANDLE,
        xrEnumerateInstanceExtensionProperties(nullptr, 0, &count, nullptr),
        "xrEnumerateInstanceExtensionProperties");
  std::vector<XrExtensionProperties> supported(count,
                                               {XR_TYPE_EXTENSION_PROPERTIES});
  Check(XR_NULL_HANDLE,
        xrEnumerateInstanceExtensionProperties(nullptr, count, &count,
                                               supported.data()),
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
  if (supports(XR_KHR_OPENGL_ENABLE_EXTENSION_NAME) &&
      supports(XR_MNDX_EGL_ENABLE_EXTENSION_NAME))
  {
    extensions.push_back(XR_KHR_OPENGL_ENABLE_EXTENSION_NAME);
    extensions.push_back(XR_MNDX_EGL_ENABLE_EXTENSION_NAME);
    m_impl->openGL = true;
  }
#endif
  if (extensions.empty())
    throw std::runtime_error(
        "OpenXR runtime has no supported graphics bindings");
  XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
  const auto length = std::min(
      applicationName.size(), sizeof(info.applicationInfo.applicationName) - 1);
  if (length)
    std::copy_n(applicationName.data(), length,
                info.applicationInfo.applicationName);
  else
    std::copy_n("Lighthouse", 10, info.applicationInfo.applicationName);
  std::copy_n("Lighthouse", 10, info.applicationInfo.engineName);
  info.applicationInfo.apiVersion = XR_API_VERSION_1_0;
  info.enabledExtensionCount = extensions.size();
  info.enabledExtensionNames = extensions.data();
  Check(XR_NULL_HANDLE, xrCreateInstance(&info, &m_instance),
        "xrCreateInstance");
  XrInstanceProperties runtime{XR_TYPE_INSTANCE_PROPERTIES};
  Check(m_instance, xrGetInstanceProperties(m_instance, &runtime),
        "xrGetInstanceProperties");

  XrSystemGetInfo systemInfo{XR_TYPE_SYSTEM_GET_INFO};
  systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
  Check(m_instance, xrGetSystem(m_instance, &systemInfo, &m_system),
        "xrGetSystem");
  XrSystemProperties system{XR_TYPE_SYSTEM_PROPERTIES};
  Check(m_instance, xrGetSystemProperties(m_instance, m_system, &system),
        "xrGetSystemProperties");
#ifdef XR_USE_GRAPHICS_API_VULKAN
  if (m_impl->vulkan)
  {
    const auto requirements = Load<PFN_xrGetVulkanGraphicsRequirements2KHR>(
        m_instance, "xrGetVulkanGraphicsRequirements2KHR");
    Check(m_instance,
          requirements(m_instance, m_system, &m_impl->m_requirements),
          "xrGetVulkanGraphicsRequirements2KHR");
  }
#endif
  m_impl->properties = {runtime.runtimeName,
                        system.systemName,
                        system.trackingProperties.orientationTracking != 0,
                        system.trackingProperties.positionTracking != 0,
                        system.graphicsProperties.maxSwapchainImageWidth,
                        system.graphicsProperties.maxSwapchainImageHeight,
                        system.graphicsProperties.maxLayerCount};
  std::uint32_t configurationCount{};
  Check(m_instance,
        xrEnumerateViewConfigurations(m_instance, m_system, 0,
                                      &configurationCount, nullptr),
        "xrEnumerateViewConfigurations");
  std::vector<XrViewConfigurationType> types(configurationCount);
  Check(m_instance,
        xrEnumerateViewConfigurations(m_instance, m_system, configurationCount,
                                      &configurationCount, types.data()),
        "xrEnumerateViewConfigurations");
  for (auto type : types)
  {
    std::uint32_t n{};
    Check(m_instance,
          xrEnumerateViewConfigurationViews(m_instance, m_system, type, 0, &n,
                                            nullptr),
          "xrEnumerateViewConfigurationViews");
    std::vector<XrViewConfigurationView> native(
        n, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    Check(m_instance,
          xrEnumerateViewConfigurationViews(m_instance, m_system, type, n, &n,
                                            native.data()),
          "xrEnumerateViewConfigurationViews");
    XRViewConfiguration configuration{std::uint64_t(type)};
    for (const auto& view : native)
      configuration.views.push_back(
          {view.recommendedImageRectWidth, view.recommendedImageRectHeight});
    m_impl->configurations.push_back(std::move(configuration));
  }
  m_impl->available = true;
}

std::uintptr_t OpenXRBackend::Impl::CreateNativeInstance(
    const NativeGraphicsRequest& request) const
{
#ifdef XR_USE_GRAPHICS_API_VULKAN
  const auto& vkInfo =
      *static_cast<const VkInstanceCreateInfo*>(request.parameters);
  const auto loader =
      reinterpret_cast<PFN_vkGetInstanceProcAddr>(request.loader);
  const auto api = vkInfo.pApplicationInfo->apiVersion;
  const auto version =
      XR_MAKE_VERSION(VK_API_VERSION_MAJOR(api), VK_API_VERSION_MINOR(api), 0);
  if (version < m_requirements.minApiVersionSupported ||
      version > m_requirements.maxApiVersionSupported)
    throw std::runtime_error("The OpenXR runtime's Vulkan version range does "
                             "not include Lighthouse's Vulkan API version");

  const auto create = Load<PFN_xrCreateVulkanInstanceKHR>(
      m_instance, "xrCreateVulkanInstanceKHR");
  XrVulkanInstanceCreateInfoKHR info{XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR};
  info.systemId = m_system;
  info.pfnGetInstanceProcAddr = loader;
  info.vulkanCreateInfo = &vkInfo;
  VkInstance instance{};
  VkResult result{};
  Check(m_instance, create(m_instance, &info, &instance, &result),
        "xrCreateVulkanInstanceKHR");
  CheckVulkan(result, "xrCreateVulkanInstanceKHR");
  return reinterpret_cast<std::uintptr_t>(instance);
#else
  throw std::logic_error("No native instance creation provider");
#endif
}

std::uintptr_t
OpenXRBackend::Impl::SelectNativeAdapter(std::string_view,
                                         std::uintptr_t instance) const
{
#ifdef XR_USE_GRAPHICS_API_VULKAN
  const auto select = Load<PFN_xrGetVulkanGraphicsDevice2KHR>(
      m_instance, "xrGetVulkanGraphicsDevice2KHR");
  XrVulkanGraphicsDeviceGetInfoKHR info{
      XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR};
  info.systemId = m_system;
  info.vulkanInstance = reinterpret_cast<VkInstance>(instance);
  VkPhysicalDevice physical{};
  Check(m_instance, select(m_instance, &info, &physical),
        "xrGetVulkanGraphicsDevice2KHR");
  return reinterpret_cast<std::uintptr_t>(physical);
#else
  throw std::logic_error("No native adapter selection provider");
#endif
}

std::uintptr_t
OpenXRBackend::Impl::CreateNativeDevice(const NativeGraphicsRequest& request,
                                        std::uintptr_t physical) const
{
#ifdef XR_USE_GRAPHICS_API_VULKAN
  const auto& vkInfo =
      *static_cast<const VkDeviceCreateInfo*>(request.parameters);
  const auto loader =
      reinterpret_cast<PFN_vkGetInstanceProcAddr>(request.loader);
  const auto create =
      Load<PFN_xrCreateVulkanDeviceKHR>(m_instance, "xrCreateVulkanDeviceKHR");
  XrVulkanDeviceCreateInfoKHR info{XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR};
  info.systemId = m_system;
  info.pfnGetInstanceProcAddr = loader;
  info.vulkanPhysicalDevice = reinterpret_cast<VkPhysicalDevice>(physical);
  info.vulkanCreateInfo = &vkInfo;
  VkDevice device{};
  VkResult result{};
  Check(m_instance, create(m_instance, &info, &device, &result),
        "xrCreateVulkanDeviceKHR");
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

  std::shared_ptr<Impl> owner;
  Impl& backend;
  IRenderDevice& device;
  XrSession session{};
  XrSpace space{}, headSpace{};
  TrackingSpaceID spaceIdentity;
  XrActionSet actionSet{};
  struct ControlAction
  {
    XRControl control;
    XrActionType type;
    XrAction action{};
    std::array<XrSpace, 2> spaces{};
  };
  std::vector<ControlAction> actions;
  std::array<XrPath, 2> hands{};

  XrViewConfigurationType configuration{
      XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO};
  XrEnvironmentBlendMode blend{};
  XRSessionState state{XRSessionState::Idle};
  bool running{}, begun{};
  XrFrameState timing{XR_TYPE_FRAME_STATE};
  std::vector<Swapchain> swapchains;
  std::vector<XRProjectionTarget> targets;
  std::vector<XrView> located;
  std::vector<XRProjectionView> views;
  std::vector<XrCompositionLayerProjectionView> projection;

  Session(std::shared_ptr<Impl> owner, IRenderDevice& device)
      : owner(std::move(owner)), backend(*this->owner), device(device)
  {
    spaceIdentity = {backend.identity, AllocateIOIdentity()};
  }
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
        try
        {
          device.DestroyImportedImage(image.image);
        }
        catch (const std::exception& error)
        {
          spdlog::error("OpenXR swapchain image teardown: {}", error.what());
        }
      }
      if (swapchain.handle)
        xrDestroySwapchain(swapchain.handle);
    }
    for (const auto& action : actions)
      for (auto handle : action.spaces)
        if (handle)
          xrDestroySpace(handle);
    if (headSpace)
      xrDestroySpace(headSpace);
    if (space)
      xrDestroySpace(space);
    if (session)
      xrDestroySession(session);
    if (actionSet)
      xrDestroyActionSet(actionSet);
    for (auto& input : backend.input)
      input = {};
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
      throw std::runtime_error(
          "OpenXR runtime cannot bind the active graphics API");
    XrSessionCreateInfo create{XR_TYPE_SESSION_CREATE_INFO};
#ifdef XR_USE_GRAPHICS_API_VULKAN
    XrGraphicsBindingVulkan2KHR vulkan{XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR};
    if (binding.api == "Vulkan")
    {
      if (!binding.device ||
          backend.SelectNativeAdapter(binding.api, binding.instance) !=
              binding.adapter)
        throw std::runtime_error(
            "OpenXR requires a runtime-compatible Vulkan device");
      vulkan.instance = reinterpret_cast<VkInstance>(binding.instance);
      vulkan.physicalDevice =
          reinterpret_cast<VkPhysicalDevice>(binding.adapter);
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
      XrGraphicsRequirementsOpenGLKHR requirements{
          XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
      CheckResult(
          getRequirements(backend.m_instance, backend.m_system, &requirements),
          "xrGetOpenGLGraphicsRequirementsKHR");
      const auto version =
          XR_MAKE_VERSION(binding.apiMajor, binding.apiMinor, 0);
      if (version < requirements.minApiVersionSupported ||
          version > requirements.maxApiVersionSupported)
        throw std::runtime_error("OpenGL context version is outside the OpenXR "
                                 "runtime's supported range");
      egl.getProcAddress =
          reinterpret_cast<PFN_xrEglGetProcAddressMNDX>(binding.loader);
      egl.display = reinterpret_cast<EGLDisplay>(binding.display);
      egl.config = reinterpret_cast<EGLConfig>(binding.configuration);
      egl.context = reinterpret_cast<EGLContext>(binding.context);
      create.next = &egl;
    }
#endif
    create.systemId = backend.m_system;

    std::uint32_t count{};
    CheckResult(
        xrEnumerateViewConfigurationViews(backend.m_instance, backend.m_system,
                                          configuration, 0, &count, nullptr),
        "xrEnumerateViewConfigurationViews");
    if (!count)
      throw std::runtime_error("OpenXR returned no projection views");
    std::vector<XrViewConfigurationView> recommendations(
        count, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    CheckResult(xrEnumerateViewConfigurationViews(
                    backend.m_instance, backend.m_system, configuration, count,
                    &count, recommendations.data()),
                "xrEnumerateViewConfigurationViews");

    std::uint32_t blendCount{};
    CheckResult(xrEnumerateEnvironmentBlendModes(
                    backend.m_instance, backend.m_system, configuration, 0,
                    &blendCount, nullptr),
                "xrEnumerateEnvironmentBlendModes");
    if (!blendCount)
      throw std::runtime_error("OpenXR returned no environment blend modes");
    std::vector<XrEnvironmentBlendMode> modes(blendCount);
    CheckResult(xrEnumerateEnvironmentBlendModes(
                    backend.m_instance, backend.m_system, configuration,
                    blendCount, &blendCount, modes.data()),
                "xrEnumerateEnvironmentBlendModes");
    blend = modes.front();

    CheckResult(xrCreateSession(backend.m_instance, &create, &session),
                "xrCreateSession");
    XrReferenceSpaceCreateInfo reference{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    reference.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    reference.poseInReferenceSpace.orientation.w = 1.f;
    CheckResult(xrCreateReferenceSpace(session, &reference, &space),
                "xrCreateReferenceSpace");
    reference.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    CheckResult(xrCreateReferenceSpace(session, &reference, &headSpace),
                "xrCreateReferenceSpace(view)");
    InitializeInput();

    std::uint32_t formatCount{};
    CheckResult(xrEnumerateSwapchainFormats(session, 0, &formatCount, nullptr),
                "xrEnumerateSwapchainFormats");
    std::vector<std::int64_t> formats(formatCount);
    CheckResult(xrEnumerateSwapchainFormats(session, formatCount, &formatCount,
                                            formats.data()),
                "xrEnumerateSwapchainFormats");
    std::vector<std::pair<std::int64_t, ImageFormat>> preferred;
#ifdef XR_USE_GRAPHICS_API_VULKAN
    if (binding.api == "Vulkan")
      preferred = {{VK_FORMAT_R8G8B8A8_SRGB, ImageFormat::RGBA8Srgb},
                   {VK_FORMAT_B8G8R8A8_SRGB, ImageFormat::BGRA8Srgb},
                   {VK_FORMAT_R8G8B8A8_UNORM, ImageFormat::RGBA8},
                   { VK_FORMAT_B8G8R8A8_UNORM,
                     ImageFormat::BGRA8 }};
#endif
#ifdef XR_USE_PLATFORM_EGL
    if (binding.api == "OpenGL")
      preferred = {{GL_SRGB8_ALPHA8, ImageFormat::RGBA8Srgb},
                   { GL_RGBA8,
                     ImageFormat::RGBA8 }};
#endif
    const auto selected = std::ranges::find_if(
        preferred, [&](const auto& format)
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
      swap.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT |
                        XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
      swap.format = selected->first;
      swap.sampleCount = swap.faceCount = swap.arraySize = swap.mipCount = 1;
      swap.width = target.width;
      swap.height = target.height;
      CheckResult(xrCreateSwapchain(session, &swap, &swapchain.handle),
                  "xrCreateSwapchain");

      std::uint32_t imageCount{};
      CheckResult(
          xrEnumerateSwapchainImages(swapchain.handle, 0, &imageCount, nullptr),
          "xrEnumerateSwapchainImages");
      swapchain.images.reserve(imageCount);
      const auto registerImages = [&]<typename Native>(XrStructureType type)
      {
        std::vector<Native> native(imageCount, Native{type});
        CheckResult(
            xrEnumerateSwapchainImages(
                swapchain.handle, imageCount, &imageCount,
                reinterpret_cast<XrSwapchainImageBaseHeader*>(native.data())),
            "xrEnumerateSwapchainImages");
        for (std::uint32_t index = 0; index < imageCount; ++index)
        {
          const auto nativeHandle = []<typename Handle>(Handle handle)
          {
            if constexpr (std::is_pointer_v<Handle>)
              return reinterpret_cast<std::uintptr_t>(handle);
            else
              return static_cast<std::uintptr_t>(handle);
          }(native[index].image);
          const auto image = device.CreateImportedImage(
              {nativeHandle,
               {.width = target.width,
                .height = target.height,
                .format = target.format,
                .usage = ImageUsage::ColorAttachment | ImageUsage::TransferDestination}});
          auto& registered = swapchain.images.emplace_back();
          registered.image = image;
          registered.view = device.CreateImageView({.image = image});
        }
      };
#ifdef XR_USE_GRAPHICS_API_VULKAN
      if (binding.api == "Vulkan")
        registerImages.template operator()<XrSwapchainImageVulkan2KHR>(
            XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR);
#endif
#ifdef XR_USE_PLATFORM_EGL
      if (binding.api == "OpenGL")
        registerImages.template operator()<XrSwapchainImageOpenGLKHR>(
            XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR);
#endif
      projection[i].subImage.swapchain = swapchain.handle;
      projection[i].subImage.imageRect.extent = {
          static_cast<std::int32_t>(target.width),
          static_cast<std::int32_t>(target.height)};
    }
  }

  XrPath Path(const std::string& path)
  {
    XrPath result{};
    CheckResult(xrStringToPath(backend.m_instance, path.c_str(), &result),
                "xrStringToPath");
    return result;
  }
  void InitializeInput()
  {
    hands = {Path("/user/hand/left"), Path("/user/hand/right")};
    XrActionSetCreateInfo set{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::strcpy(set.actionSetName, "lighthouse_input");
    std::strcpy(set.localizedActionSetName, "Lighthouse input");
    CheckResult(xrCreateActionSet(backend.m_instance, &set, &actionSet),
                "xrCreateActionSet");
    std::vector<XrActionSuggestedBinding> bindings;
    auto create = [&](XRControl control, const char* name, XrActionType type,
                      const char* left, const char* right)
    {
      XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
      std::strcpy(info.actionName, name);
      std::strcpy(info.localizedActionName, name);
      info.actionType = type;
      info.countSubactionPaths = 2;
      info.subactionPaths = hands.data();
      auto& entry = actions.emplace_back(ControlAction{control, type});
      CheckResult(xrCreateAction(actionSet, &info, &entry.action),
                  "xrCreateAction");
      const char* components[]{left, right};
      for (int hand = 0; hand < 2; ++hand)
      {
        if (components[hand])
          bindings.push_back(
              {entry.action, Path(std::string(hand == 0 ? "/user/hand/left"
                                                        : "/user/hand/right") +
                                  components[hand])});
        if (type == XR_ACTION_TYPE_POSE_INPUT)
        {
          XrActionSpaceCreateInfo spaceInfo{XR_TYPE_ACTION_SPACE_CREATE_INFO};
          spaceInfo.action = entry.action;
          spaceInfo.subactionPath = hands[hand];
          spaceInfo.poseInActionSpace.orientation.w = 1;
          CheckResult(
              xrCreateActionSpace(session, &spaceInfo, &entry.spaces[hand]),
              "xrCreateActionSpace");
        }
      }
    };
    create(XRControl::GripPose, "grip_pose", XR_ACTION_TYPE_POSE_INPUT,
           "/input/grip/pose", "/input/grip/pose");
    create(XRControl::AimPose, "aim_pose", XR_ACTION_TYPE_POSE_INPUT,
           "/input/aim/pose", "/input/aim/pose");
    create(XRControl::Trigger, "trigger", XR_ACTION_TYPE_FLOAT_INPUT,
           "/input/trigger/value", "/input/trigger/value");
    create(XRControl::Squeeze, "squeeze", XR_ACTION_TYPE_FLOAT_INPUT,
           "/input/squeeze/value", "/input/squeeze/value");
    create(XRControl::Thumbstick, "thumbstick", XR_ACTION_TYPE_VECTOR2F_INPUT,
           "/input/thumbstick", "/input/thumbstick");
    create(XRControl::ThumbstickClick, "thumbstick_click",
           XR_ACTION_TYPE_BOOLEAN_INPUT, "/input/thumbstick/click",
           "/input/thumbstick/click");
    create(XRControl::PrimaryButton, "primary", XR_ACTION_TYPE_BOOLEAN_INPUT,
           "/input/x/click", "/input/a/click");
    create(XRControl::SecondaryButton, "secondary",
           XR_ACTION_TYPE_BOOLEAN_INPUT, "/input/y/click", "/input/b/click");
    create(XRControl::Menu, "menu", XR_ACTION_TYPE_BOOLEAN_INPUT,
           "/input/menu/click", nullptr);
    XrInteractionProfileSuggestedBinding suggested{
        XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    suggested.interactionProfile =
        Path("/interaction_profiles/oculus/touch_controller");
    suggested.countSuggestedBindings = bindings.size();
    suggested.suggestedBindings = bindings.data();
    CheckResult(
        xrSuggestInteractionProfileBindings(backend.m_instance, &suggested),
        "xrSuggestInteractionProfileBindings(touch)");
    XrSessionActionSetsAttachInfo attach{
        XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.countActionSets = 1;
    attach.actionSets = &actionSet;
    CheckResult(xrAttachSessionActionSets(session, &attach),
                "xrAttachSessionActionSets");
  }
  InputPose LocatePose(XrSpace source)
  {
    InputPose pose;
    pose.timestamp = timing.predictedDisplayTime;
    pose.space = spaceIdentity;
    XrSpaceVelocity velocity{XR_TYPE_SPACE_VELOCITY};
    XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
    location.next = &velocity;
    CheckResult(
        xrLocateSpace(source, space, timing.predictedDisplayTime, &location),
        "xrLocateSpace");
    pose.positionValid =
        location.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT;
    pose.orientationValid =
        location.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    pose.positionTracked =
        location.locationFlags & XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
    pose.orientationTracked =
        location.locationFlags & XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
    pose.linearVelocityValid =
        velocity.velocityFlags & XR_SPACE_VELOCITY_LINEAR_VALID_BIT;
    pose.angularVelocityValid =
        velocity.velocityFlags & XR_SPACE_VELOCITY_ANGULAR_VALID_BIT;
    if (pose.positionValid)
      pose.position = {location.pose.position.x, location.pose.position.y,
                       location.pose.position.z};
    if (pose.orientationValid)
      pose.orientation = {
          location.pose.orientation.w, location.pose.orientation.x,
          location.pose.orientation.y, location.pose.orientation.z};
    if (pose.linearVelocityValid)
      pose.linearVelocity = {velocity.linearVelocity.x,
                             velocity.linearVelocity.y,
                             velocity.linearVelocity.z};
    if (pose.angularVelocityValid)
      pose.angularVelocity = {velocity.angularVelocity.x,
                              velocity.angularVelocity.y,
                              velocity.angularVelocity.z};
    return pose;
  }
  void UpdateInput()
  {
    for (auto& input : backend.input)
      input = {};
    if (!backend.available || !running)
      return;
    backend.input[0].connected = true;
    backend.input[0].values.push_back(
        {InputControl::Pose(XRControl::HeadPose), LocatePose(headSpace)});
    XrActiveActionSet active{actionSet, XR_NULL_PATH};
    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets = 1;
    sync.activeActionSets = &active;
    const auto result = xrSyncActions(session, &sync);
    CheckResult(result, "xrSyncActions");
    if (result == XR_SESSION_NOT_FOCUSED || state != XRSessionState::Focused)
      return;
    for (int hand = 0; hand < 2; ++hand)
    {
      auto& input = backend.input[hand + 1];
      for (const auto& entry : actions)
      {
        XrActionStateGetInfo info{XR_TYPE_ACTION_STATE_GET_INFO};
        info.action = entry.action;
        info.subactionPath = hands[hand];
        if (entry.type == XR_ACTION_TYPE_POSE_INPUT)
        {
          XrActionStatePose value{XR_TYPE_ACTION_STATE_POSE};
          CheckResult(xrGetActionStatePose(session, &info, &value),
                      "xrGetActionStatePose");
          input.connected |= value.isActive;
          const auto pose =
              value.isActive ? LocatePose(entry.spaces[hand]) : InputPose{};
          input.values.push_back(
              {InputControl::Pose(entry.control), pose, value.isActive != 0});
          if (entry.control == XRControl::GripPose)
          {
            input.values.push_back(
                {InputControl::Axis3D(XRControl::LinearVelocity),
                 pose.linearVelocity, pose.linearVelocityValid});
            input.values.push_back(
                {InputControl::Axis3D(XRControl::AngularVelocity),
                 pose.angularVelocity, pose.angularVelocityValid});
          }
        }
        else if (entry.type == XR_ACTION_TYPE_FLOAT_INPUT)
        {
          XrActionStateFloat value{XR_TYPE_ACTION_STATE_FLOAT};
          CheckResult(xrGetActionStateFloat(session, &info, &value),
                      "xrGetActionStateFloat");
          input.connected |= value.isActive;
          input.values.push_back({InputControl::Axis(entry.control),
                                  value.currentState, value.isActive != 0});
        }
        else if (entry.type == XR_ACTION_TYPE_VECTOR2F_INPUT)
        {
          XrActionStateVector2f value{XR_TYPE_ACTION_STATE_VECTOR2F};
          CheckResult(xrGetActionStateVector2f(session, &info, &value),
                      "xrGetActionStateVector2f");
          input.connected |= value.isActive;
          input.values.push_back(
              {InputControl::Axis2D(entry.control),
               glm::vec2(value.currentState.x, value.currentState.y),
               value.isActive != 0});
        }
        else
        {
          XrActionStateBoolean value{XR_TYPE_ACTION_STATE_BOOLEAN};
          CheckResult(xrGetActionStateBoolean(session, &info, &value),
                      "xrGetActionStateBoolean");
          input.connected |= value.isActive;
          input.values.push_back({InputControl::Button(entry.control),
                                  value.currentState != 0,
                                  value.isActive != 0});
        }
      }
    }
  }
  std::int64_t PredictedDisplayTime() const noexcept override
  {
    return timing.predictedDisplayTime;
  }
  TrackingSpaceID ReferenceSpace() const noexcept override
  {
    return spaceIdentity;
  }

  std::span<const XRProjectionTarget> Targets() const noexcept override
  {
    return targets;
  }
  std::span<const XRProjectionView> Views() const noexcept override
  {
    return views;
  }
  XRSessionState State() const noexcept override
  {
    return state;
  }
  bool IsRunning() const noexcept override
  {
    return running;
  }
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
      const auto& change =
          reinterpret_cast<const XrEventDataSessionStateChanged&>(event);
      if (change.session != session)
        continue;
      switch (change.state)
      {
      case XR_SESSION_STATE_IDLE:
        state = XRSessionState::Idle;
        break;
      case XR_SESSION_STATE_READY:
      {
        state = XRSessionState::Ready;
        XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
        begin.primaryViewConfigurationType = configuration;
        CheckResult(xrBeginSession(session, &begin), "xrBeginSession");
        running = true;
        break;
      }
      case XR_SESSION_STATE_SYNCHRONIZED:
        state = XRSessionState::Synchronized;
        break;
      case XR_SESSION_STATE_VISIBLE:
        state = XRSessionState::Visible;
        break;
      case XR_SESSION_STATE_FOCUSED:
        state = XRSessionState::Focused;
        break;
      case XR_SESSION_STATE_STOPPING:
        state = XRSessionState::Stopping;
        CheckResult(xrEndSession(session), "xrEndSession");
        running = false;
        break;
      case XR_SESSION_STATE_EXITING:
        state = XRSessionState::Exiting;
        running = false;
        return;
      case XR_SESSION_STATE_LOSS_PENDING:
        state = XRSessionState::Lost;
        running = false;
        return;
      default:
        break;
      }
    }
  }

  std::optional<InputPose> TrackingPose(XRControl control, std::uint32_t hand) const override
  {
    if (!begun || !running || hand > 1)
      return {};
    const auto slot = control == XRControl::HeadPose ? 0u : hand + 1;
    const auto sample = backend.input[slot].GetValue(InputControl::Pose(control));
    if (sample)
      if (const auto* pose = std::get_if<InputPose>(&*sample))
        return *pose;
    return {};
  }

  void BeginFrame() override
  {
    // Frame pacing may block. Hold a current context only for calls that may
    // interact with the graphics binding.
    if (begun)
      throw std::logic_error(
          "End the previous OpenXR frame before starting another");
    PollEvents();
    if (!running)
    {
      for (auto& input : backend.input)
        input = {};
      return;
    }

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
      for (auto& input : backend.input)
        input = {};
      return;
    }
    UpdateInput();
    if (!timing.shouldRender)
      return;

    XrViewLocateInfo info{XR_TYPE_VIEW_LOCATE_INFO};
    info.viewConfigurationType = configuration;
    info.displayTime = timing.predictedDisplayTime;
    info.space = space;
    XrViewState tracking{XR_TYPE_VIEW_STATE};
    std::uint32_t count{};
    CheckResult(xrLocateViews(session, &info, &tracking, located.size(), &count,
                              located.data()),
                "xrLocateViews");
    constexpr auto valid =
        XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT;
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
      CheckResult(xrWaitSwapchainImage(swapchain.handle, &wait),
                  "xrWaitSwapchainImage");
      swapchain.waited = true;
      const auto& view = located[i];
      projection[i].pose = view.pose;
      projection[i].fov = view.fov;
      InputPose pose;
      pose.position = {view.pose.position.x, view.pose.position.y,
                       view.pose.position.z};
      pose.orientation = {view.pose.orientation.w, view.pose.orientation.x,
                          view.pose.orientation.y, view.pose.orientation.z};
      pose.positionValid = pose.orientationValid = true;
      pose.positionTracked =
          tracking.viewStateFlags & XR_VIEW_STATE_POSITION_TRACKED_BIT;
      pose.orientationTracked =
          tracking.viewStateFlags & XR_VIEW_STATE_ORIENTATION_TRACKED_BIT;
      pose.timestamp = timing.predictedDisplayTime;
      pose.space = spaceIdentity;
      views.push_back({swapchain.images.at(index),
                       {pose, view.fov.angleLeft, view.fov.angleRight,
                        view.fov.angleUp, view.fov.angleDown}});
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
    const auto* header =
        reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer);
    XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
    end.displayTime = timing.predictedDisplayTime;
    end.environmentBlendMode = blend;
    if (submitProjection && views.size() == targets.size() &&
        XR_SUCCEEDED(releaseResult))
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
  if (!m_impl->available || m_impl->sessionActive)
    throw std::logic_error("OpenXR requires an initialized backend and "
                           "supports one active session");
  auto session = std::make_unique<Impl::Session>(m_impl, device);
  session->Initialize();
  m_impl->sessionActive = true;
  return session;
}
std::unique_ptr<IXRSession>
OpenXRBackend::Impl::Display::CreateSession(IRenderDevice& device)
{
  if (closed || !owner->available || info.type != InputDeviceType::Headset ||
      owner->sessionActive)
    throw std::logic_error("XR session requires an opened headset and an "
                           "available runtime session");
  auto result = std::make_unique<Session>(owner, device);
  result->Initialize();
  owner->sessionActive = true;
  return result;
}
} // namespace Lighthouse
