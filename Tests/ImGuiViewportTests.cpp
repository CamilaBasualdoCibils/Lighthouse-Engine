#if defined(LIGHTHOUSE_IMGUI) && defined(__linux__)
#include <Lighthouse/Engine/Rendering/ImGuiView.hpp>
#include <Lighthouse/Engine/Rendering/ImGuiRenderTargetView.hpp>
#include <Lighthouse/Engine/Rendering/ImGuiWindowInputProvider.hpp>
#include <Lighthouse/Engine/Rendering/RenderGraphComposer.hpp>
#include <Lighthouse/Backends/Render/OpenGL/OpenGLBackend.hpp>
#include <Lighthouse/Backends/Render/Vulkan/VulkanBackend.hpp>
#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>
#define GLFW_INCLUDE_NONE
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#include <X11/Xutil.h>

using namespace Lighthouse;
namespace
{
class ImGuiViewportPixels : public testing::TestWithParam<bool>
{
};
TEST(ImGuiWindowInputProviderTests, RoutesDesktopEventsAndMapsLogicalWindowRegion)
{
  if (!std::getenv("DISPLAY")) GTEST_SKIP() << "X11 display required";
  WindowManager windows;
  const auto window = windows.CreateWindow({.title = "ImGui input test", .visible = false});
  auto* native = static_cast<GLFWwindow*>(windows.GetWindow(window)->NativeHandle());
  ImGuiWindowInputProvider provider(windows, window);

  // Dispatch through the actual registered window/backend callbacks, without
  // depending on the window manager granting focus to a test window.
  const auto focus = glfwSetWindowFocusCallback(native, nullptr);
  ASSERT_NE(focus, nullptr);
  glfwSetWindowFocusCallback(native, focus);
  focus(native, GLFW_TRUE);

  double x{}, y{};
  glfwGetCursorPos(native, &x, &y);
  provider.SetRegion(ImGuiWindowInputRegion{
      {static_cast<float>(x) - 50.f, static_cast<float>(y) - 25.f}, {100.f, 50.f}});
  const auto key = glfwSetKeyCallback(native, nullptr);
  const auto text = glfwSetCharCallback(native, nullptr);
  const auto button = glfwSetMouseButtonCallback(native, nullptr);
  const auto scroll = glfwSetScrollCallback(native, nullptr);
  ASSERT_TRUE(key && text && button && scroll);
  glfwSetKeyCallback(native, key);
  glfwSetCharCallback(native, text);
  glfwSetMouseButtonCallback(native, button);
  glfwSetScrollCallback(native, scroll);
  key(native, GLFW_KEY_A, 0, GLFW_PRESS, 0);
  text(native, 'a');
  button(native, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
  scroll(native, 0, 1);

  const std::unique_ptr<ImGuiContext, decltype(&ImGui::DestroyContext)> gui(
      ImGui::CreateContext(), ImGui::DestroyContext);
  ImGuiInputContext input{ImGui::GetIO(), {200, 100}, 1.f / 60.f};
  provider.Update(input);
  const auto& events = gui->InputEventsQueue;
  const auto has = [&](auto predicate)
  {
    return std::any_of(events.begin(), events.end(), predicate);
  };
  EXPECT_TRUE(has([](const ImGuiInputEvent& e)
      { return e.Type == ImGuiInputEventType_MousePos && e.MousePos.PosX == 100 && e.MousePos.PosY == 50; }));
  EXPECT_TRUE(has([](const ImGuiInputEvent& e)
      { return e.Type == ImGuiInputEventType_MouseButton && e.MouseButton.Button == 0 && e.MouseButton.Down; }));
  EXPECT_TRUE(has([](const ImGuiInputEvent& e)
      { return e.Type == ImGuiInputEventType_MouseWheel && e.MouseWheel.WheelY == 1; }));
  EXPECT_TRUE(has([](const ImGuiInputEvent& e)
      { return e.Type == ImGuiInputEventType_Key && e.Key.Key == ImGuiKey_A && e.Key.Down; }));
  EXPECT_TRUE(has([](const ImGuiInputEvent& e)
      { return e.Type == ImGuiInputEventType_Text && e.Text.Char == 'a'; }));
  focus(native, GLFW_FALSE);
  provider.Update(input);
  EXPECT_TRUE(has([](const ImGuiInputEvent& e)
      { return e.Type == ImGuiInputEventType_Focus && !e.AppFocused.Focused; }));
}

TEST_P(ImGuiViewportPixels, SecondaryViewportContainsRenderedPixels)
{
  if (!std::getenv("DISPLAY"))
    GTEST_SKIP() << "X11 display required";
  WindowManager windows;
  std::unique_ptr<IGraphicsBackend> backend;
  if (GetParam())
    backend = std::make_unique<VulkanBackend>();
  else
    backend = std::make_unique<OpenGLBackend>();
  std::string diagnostic;
  ASSERT_TRUE(backend->Initialize(diagnostic)) << diagnostic;
  RenderGraphComposer renderer(
      backend->CreateDevice(
          {.queues = {{.capabilities =
                           Lighthouse::RenderQueueCapability::Graphics |
                           Lighthouse::RenderQueueCapability::Compute |
                           Lighthouse::RenderQueueCapability::Transfer,
                       .minCount = 1}}}),
      &windows);
  ImGuiContext* context{};
  ImGuiViewport* viewport{};
  ImVec2 windowSize{320, 200};
  renderer.CreateView<ImGuiView>(
      [&]
      {
        context = ImGui::GetCurrentContext();
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::SetNextWindowPos({80, 80}, ImGuiCond_Always);
        ImGui::SetNextWindowSize(windowSize, ImGuiCond_Always);
        ImGui::Begin("Backend ImGui pixel regression", nullptr,
                     ImGuiWindowFlags_NoSavedSettings);
        ImGui::TextUnformatted("Visible text and geometry");
        auto p = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled({p.x + 10, p.y + 10},
                                                  {p.x + 110, p.y + 70},
                                                  IM_COL32(255, 0, 255, 255));
        viewport = ImGui::GetWindowViewport();
        ImGui::End();
      });
  renderer.Compile();
  for (int frame = 0; frame < 8; ++frame)
  {
    windows.PollEvents();
    renderer.Render();
    renderer.GetRenderDevice()->WaitIdle();
    glfwWaitEventsTimeout(.02);
  }
  ASSERT_NE(context, nullptr);
  ASSERT_NE(viewport, nullptr);
  ASSERT_NE(viewport->PlatformHandle, nullptr);
  ImGui::SetCurrentContext(context);
  EXPECT_NE(viewport, ImGui::GetMainViewport());
  EXPECT_TRUE(ImGui::GetIO().ConfigViewportsNoAutoMerge);
  EXPECT_TRUE(ImGui::GetIO().ConfigViewportsNoDefaultParent);
  EXPECT_TRUE(ImGui::GetIO().BackendFlags &
              ImGuiBackendFlags_RendererHasViewports);
  ASSERT_NE(viewport->DrawData, nullptr);
  EXPECT_GT(viewport->DrawData->TotalVtxCount, 0);
  std::cout << "ImGui draw size " << viewport->DrawData->DisplaySize.x << "x"
            << viewport->DrawData->DisplaySize.y << " scale "
            << viewport->DrawData->FramebufferScale.x << ","
            << viewport->DrawData->FramebufferScale.y << "\n";
  ImGui::SetCurrentContext(nullptr);
  auto* native = static_cast<GLFWwindow*>(viewport->PlatformHandle);
  ASSERT_TRUE(glfwGetWindowAttrib(native, GLFW_VISIBLE));
  EXPECT_EQ(glfwGetWindowAttrib(native, GLFW_CLIENT_API),
            GetParam() ? GLFW_NO_API : GLFW_OPENGL_API);
  if (GetParam())
    ASSERT_NE(viewport->RendererUserData, nullptr);
  windowSize = {420, 280};
  glfwSetWindowSize(native, 420, 280);
  for (int frame = 0; frame < 4; ++frame)
  {
    windows.PollEvents();
    renderer.Render();
    renderer.GetRenderDevice()->WaitIdle();
    glfwWaitEventsTimeout(.02);
  }
  int width{}, height{};
  glfwGetFramebufferSize(native, &width, &height);
  EXPECT_EQ(width, 420);
  EXPECT_EQ(height, 280);
  auto* display = glfwGetX11Display();
  XSync(display, False);
  auto* pixels = XGetImage(display, glfwGetX11Window(native), 0, 0, width,
                           height, AllPlanes, ZPixmap);
  ASSERT_NE(pixels, nullptr);
  unsigned colored = 0;
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x)
    {
      auto value = XGetPixel(pixels, x, y);
      if ((value & pixels->red_mask) && !(value & pixels->green_mask) &&
          (value & pixels->blue_mask))
        ++colored;
    }
  XDestroyImage(pixels);
  EXPECT_GT(colored, 3000u)
      << "ImGui platform window has no rendered magenta rectangle";
}
TEST_P(ImGuiViewportPixels, OffscreenImageRendersOnceAndSurvivesResizeWithNativeContext)
{
  if (!std::getenv("DISPLAY")) GTEST_SKIP() << "X11 display required";
  WindowManager windows;
  std::unique_ptr<IGraphicsBackend> backend;
  if (GetParam()) backend = std::make_unique<VulkanBackend>();
  else backend = std::make_unique<OpenGLBackend>();
  std::string diagnostic;
  ASSERT_TRUE(backend->Initialize(diagnostic)) << diagnostic;
  RenderGraphComposer composer(backend->CreateDevice({.queues = {{.capabilities =
      RenderQueueCapability::Graphics | RenderQueueCapability::Compute |
      RenderQueueCapability::Transfer, .minCount = 1}}}), &windows);
  ImGuiContext* nativeContext{};
  ImGuiContext* targetContext{};
  int draws = 0, inputUpdates = 0;
  composer.CreateView<ImGuiView>([&] { nativeContext = ImGui::GetCurrentContext(); });
  const auto offscreen = composer.CreateView<ImGuiRenderTargetView>(
      ImGuiRenderTargetDesc{.resolution = {64, 64}}, [&]
      {
        ++draws;
        targetContext = ImGui::GetCurrentContext();
        ImGui::GetBackgroundDrawList()->AddRectFilled({4, 4}, {60, 60},
                                                      IM_COL32(255, 0, 0, 255));
      });
  auto* view = composer.GetView<ImGuiRenderTargetView>(offscreen);
  view->SetInputProvider([&](ImGuiInputContext& input)
  {
    ++inputUpdates;
    EXPECT_EQ(&ImGui::GetIO(), &input.io);
    EXPECT_EQ(input.resolution, view->GetResolution());
  });
  ImageHandle rendered;
  composer.AddLambdaTechnique([&](TechniqueBuildContext& context)
  {
    struct Pass { RenderGraphResource image; };
    for (int consumer = 0; consumer < 2; ++consumer)
      context.graph.AddPass<Pass>("Read shared ImGui image",
          [&](RenderGraph::Builder& builder, Pass& pass)
          {
            pass.image = builder.Read(view->GetRenderTarget());
            builder.SetSideEffect();
          },
          [&](const Pass& pass, FrameGraphPassResources& resources,
              RenderGraphExecutePassContext&)
          {
            rendered = resources.get<RenderGraphImage>(pass.image).handle;
          });
  });
  composer.Compile();
  composer.Render();
  auto pixels = composer.GetRenderDevice()->ReadImage(rendered);
  ASSERT_EQ(pixels.size(), 64u * 64 * 4);
  EXPECT_EQ(pixels[(32 * 64 + 32) * 4], std::byte{255});
  EXPECT_EQ(pixels[(32 * 64 + 32) * 4 + 1], std::byte{0});
  EXPECT_EQ(draws, 1);
  EXPECT_EQ(inputUpdates, 1);
  ASSERT_NE(nativeContext, nullptr);
  ASSERT_NE(targetContext, nullptr);
  EXPECT_NE(nativeContext, targetContext);
  EXPECT_EQ(ImGui::GetCurrentContext(), nullptr);

  view->SetResolution({96, 64});
  composer.Compile();
  composer.Render();
  pixels = composer.GetRenderDevice()->ReadImage(rendered);
  EXPECT_EQ(pixels.size(), 96u * 64 * 4);
  EXPECT_EQ(draws, 2);
  EXPECT_EQ(inputUpdates, 2);
}

TEST_P(ImGuiViewportPixels, NativeViewportsSurviveEngineWindowRemoval)
{
  if (!std::getenv("DISPLAY")) GTEST_SKIP() << "X11 display required";
  WindowManager windows;
  std::unique_ptr<IGraphicsBackend> backend;
  if (GetParam()) backend = std::make_unique<VulkanBackend>();
  else backend = std::make_unique<OpenGLBackend>();
  std::string diagnostic;
  ASSERT_TRUE(backend->Initialize(diagnostic)) << diagnostic;
  RenderGraphComposer composer(backend->CreateDevice({.queues = {{.capabilities =
      RenderQueueCapability::Graphics | RenderQueueCapability::Compute |
      RenderQueueCapability::Transfer, .minCount = 1}}}), &windows);
  const auto root = composer.CreateWindowView({.title = "Independent engine window",
      .width = 400, .height = 300});
  const auto window = composer.GetView<WindowView>(root)->window;
  // Preserve coverage of the user's existing descriptor constructor/demo flags.
  composer.CreateView<ImGuiView>(ImGuiViewDesc{.showImguiDemo = true, .showImplotDemo = true});
  composer.Compile();
  for (int frame = 0; frame < 4; ++frame) {
    windows.PollEvents(); composer.Render();
  }
  ASSERT_TRUE(composer.DestroyView(root));
  EXPECT_EQ(windows.GetWindow(window), nullptr);
  composer.Compile();
  for (int frame = 0; frame < 4; ++frame) {
    windows.PollEvents(); composer.Render();
  }
}

INSTANTIATE_TEST_SUITE_P(Backends, ImGuiViewportPixels,
                         testing::Values(false, true), [](const auto& info)
                         { return info.param ? "Vulkan14" : "OpenGL"; });
} // namespace
#endif
