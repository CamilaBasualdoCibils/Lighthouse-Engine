#include "VulkanDeviceState.hpp"
namespace Lighthouse
{
#ifdef LIGHTHOUSE_IMGUI
void VulkanRenderDevice::InitializeImGui(WindowManager& windows)
{
  auto& d = *m_impl;
  auto* context = ImGui::GetCurrentContext();
  if (d.gui.contains(context))
    return;
  Require(d.swapchainEnabled, "ImGui viewports need presentation support");
  windows.Initialize();
  glfwDefaultWindowHints();
  glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
  glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
  glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
  auto* host = glfwCreateWindow(1280, 720, "Lighthouse ImGui host", nullptr, nullptr);
  Require(host, "Failed to create ImGui host");
  bool platform = false, renderer = false;
  try
  {
    Require(ImGui_ImplGlfw_InitForVulkan(host, true),
            "ImGui GLFW initialization failed");
    platform = true;
    d.InitializeImGuiRenderer(vk::Format::eR8G8B8A8Unorm, 3);
    renderer = true;
    d.gui.emplace(context, Impl::Gui{host});
  }
  catch (...)
  {
    if (renderer)
      ImGui_ImplVulkan_Shutdown();
    if (platform)
      ImGui_ImplGlfw_Shutdown();
    glfwDestroyWindow(host);
    glfwDefaultWindowHints();
    throw;
  }
  glfwDefaultWindowHints();
}
void VulkanRenderDevice::Impl::InitializeImGuiRenderer(vk::Format format, std::uint32_t imageCount)
{
  ImGui_ImplVulkan_InitInfo info{};
  info.ApiVersion = vk::ApiVersion14;
  info.Instance = static_cast<vk::Instance::CType>(instance);
  info.PhysicalDevice = static_cast<vk::PhysicalDevice::CType>(physical);
  info.Device = static_cast<vk::Device::CType>(device);
  info.QueueFamily = family;
  info.Queue = static_cast<vk::Queue::CType>(queue);
  info.DescriptorPoolSize = 1024;
  info.MinImageCount = 2;
  info.ImageCount = std::max(2u, imageCount);
  info.UseDynamicRendering = true;
  vk::PipelineRenderingCreateInfo rendering;
  rendering.setColorAttachmentFormats(format);
  info.PipelineInfoMain.MSAASamples =
      static_cast<decltype(info.PipelineInfoMain.MSAASamples)>(
          vk::SampleCountFlagBits::e1);
  info.PipelineInfoForViewports.MSAASamples =
      info.PipelineInfoMain.MSAASamples;
  info.PipelineInfoMain.PipelineRenderingCreateInfo = *reinterpret_cast<
      const decltype(info.PipelineInfoMain.PipelineRenderingCreateInfo)*>(
      &rendering);
  Require(ImGui_ImplVulkan_Init(&info),
          "ImGui Vulkan renderer initialization failed");
}
void VulkanRenderDevice::InitializeImGuiTargets(ImageFormat format, std::uint32_t count)
{
  auto& d = *m_impl;
  d.InitializeImGuiRenderer(Format(format), std::max(3u, count));
  try
  {
    d.gui.emplace(ImGui::GetCurrentContext(), Impl::Gui{});
  }
  catch (...)
  {
    ImGui_ImplVulkan_Shutdown();
    throw;
  }
}
void VulkanRenderDevice::ShutdownImGui() noexcept
{
  auto& d = *m_impl;
  auto it = d.gui.find(ImGui::GetCurrentContext());
  if (it == d.gui.end())
    return;
  try
  {
    if (it->second.host)
      WaitIdle();
    if (it->second.host)
    {
      ImGui::DestroyPlatformWindows();
      Detail::RemoveImGuiGlfwCallbacks(ImGui::GetCurrentContext());
    }
    ImGui_ImplVulkan_Shutdown();
    if (it->second.host)
    {
      ImGui_ImplGlfw_Shutdown();
      glfwDestroyWindow(it->second.host);
    }
    d.gui.erase(it);
  }
  catch (...)
  {
  }
}
void VulkanRenderDevice::BeginImGuiFrame()
{
  ImGui_ImplVulkan_NewFrame();
  if (m_impl->gui.at(ImGui::GetCurrentContext()).host)
    ImGui_ImplGlfw_NewFrame();
}
void VulkanRenderDevice::RecordImGuiDraw(IRenderCommandList& commands)
{
  auto* native = dynamic_cast<VulkanCommandList*>(&commands);
  Require(native, "ImGui requires a Vulkan command list");
  ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), static_cast<VkCommandBuffer>(native->Native()));
}
void VulkanRenderDevice::RenderImGuiViewports()
{
  // ImGui's GLFW adapter inherits CLIENT_API rather than setting it for
  // secondary windows. Defaults request OpenGL, whose windows cannot acquire
  // Vulkan surfaces. Reapply this before every update (other views can change
  // the process-wide GLFW hints between frames).
  glfwDefaultWindowHints();
  glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
  try
  {
    ImGui::UpdatePlatformWindows();
    Detail::RouteImGuiGlfwCallbacks();
    ImGui::RenderPlatformWindowsDefault();
  }
  catch (...)
  {
    glfwDefaultWindowHints();
    throw;
  }
  glfwDefaultWindowHints();
}
void VulkanRenderDevice::EndImGuiFrame() noexcept {}
#endif
} // namespace Lighthouse
