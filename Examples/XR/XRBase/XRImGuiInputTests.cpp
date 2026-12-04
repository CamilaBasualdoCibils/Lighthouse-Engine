#include "XRImGuiInputProvider.hpp"
#include <Lighthouse/Engine/Window/WindowManager.hpp>
#include <gtest/gtest.h>
#include <imgui.h>

namespace XRBaseExample
{
using namespace Lighthouse;
namespace
{
InputPose Aim(glm::vec3 position = {0, 0, 1})
{
  InputPose pose;
  pose.position = position;
  pose.positionValid = pose.orientationValid = true;
  pose.timestamp = 123;
  pose.space = {1, 2};
  return pose;
}
TEST(XRPanel, MapsRayToTopDownPixelsAndRejectsInvalidIntersections)
{
  const auto center = IntersectPanel(Aim(), glm::mat4(1), {1000, 700});
  ASSERT_TRUE(center);
  EXPECT_TRUE(center->inside);
  EXPECT_EQ(center->pixel, glm::vec2(500, 350));
  const auto corner =
      IntersectPanel(Aim({-.8f, .6f, 1}), glm::mat4(1), {1000, 700});
  ASSERT_TRUE(corner);
  EXPECT_TRUE(corner->inside);
  EXPECT_NEAR(corner->pixel.x, 100, 1e-3f);
  EXPECT_NEAR(corner->pixel.y, 140, 1e-3f);
  const auto outside =
      IntersectPanel(Aim({2, 0, 1}), glm::mat4(1), {1000, 700});
  ASSERT_TRUE(outside);
  EXPECT_FALSE(outside->inside);
  EXPECT_FALSE(IntersectPanel(Aim({0, 0, -1}), glm::mat4(1), {1000, 700}));
  auto parallel = Aim();
  parallel.orientation =
      glm::angleAxis(glm::half_pi<float>(), glm::vec3(0, 1, 0));
  EXPECT_FALSE(IntersectPanel(parallel, glm::mat4(1), {1000, 700}));
  auto invalid = Aim();
  invalid.positionValid = false;
  EXPECT_FALSE(IntersectPanel(invalid, glm::mat4(1), {1000, 700}));
  EXPECT_FALSE(IntersectPanel(Aim(), glm::mat4(0), {1000, 700}));
}
TEST(XRPanel, UsesTheSameTranslatedRotatedScaledModelAsRendering)
{
  const auto rotation = glm::angleAxis(.7f, glm::normalize(glm::vec3(1, 2, 3)));
  const auto model = glm::translate(glm::mat4(1), glm::vec3(2, 3, -4)) *
                     glm::mat4_cast(rotation) *
                     glm::scale(glm::mat4(1), glm::vec3(.2f, .14f, 1));
  auto pose = Aim();
  pose.position = glm::vec3(model * glm::vec4(.5f, -.5f, 1, 1));
  pose.orientation = rotation;
  const auto hit = IntersectPanel(pose, model, {1000, 700});
  ASSERT_TRUE(hit);
  EXPECT_TRUE(hit->inside);
  EXPECT_NEAR(hit->pixel.x, 750, 1e-2f);
  EXPECT_NEAR(hit->pixel.y, 525, 1e-2f);
}
class Device final : public IInputDevice
{
public:
  InputDeviceInfo info;
  InputDeviceState state{.connected = true};
  const InputDeviceInfo& Info() const noexcept override
  {
    return info;
  }
  InputDeviceState ReadState() const override
  {
    return state;
  }
  void Close() noexcept override
  {
    state.connected = false;
  }
};
class Session final : public IXRSession
{
public:
  XRSessionState state{XRSessionState::Focused};
  std::span<const XRProjectionTarget> Targets() const noexcept override
  {
    return {};
  }
  std::span<const XRProjectionView> Views() const noexcept override
  {
    return {};
  }
  XRSessionState State() const noexcept override
  {
    return state;
  }
  bool IsRunning() const noexcept override
  {
    return true;
  }
  std::chrono::nanoseconds PredictedDisplayPeriod() const noexcept override
  {
    return std::chrono::milliseconds(11);
  }
  std::int64_t PredictedDisplayTime() const noexcept override
  {
    return 123;
  }
  TrackingSpaceID ReferenceSpace() const noexcept override
  {
    return {1, 2};
  }
  void BeginFrame() override {}
  void EndFrame(bool) override {}
};
TEST(XRPanel, TriggerClickDragTrackingLossAndRearming)
{
  WindowManager windows;
  WindowHandle window;
  try
  {
    window = windows.CreateWindow({.visible = false});
  }
  catch (const std::runtime_error& e)
  {
    GTEST_SKIP() << e.what();
  }
  auto* gui = ImGui::CreateContext();
  struct Cleanup
  {
    ImGuiContext* gui;
    ~Cleanup()
    {
      ImGui::DestroyContext(gui);
    }
  } cleanup{gui};
  auto& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.Fonts->Build();
  io.ConfigInputTrickleEventQueue = false;
  InputSystem input;
  auto set = input.CreateActionSet("Pointer");
  set->SetEnabled(true);
  auto aim = set->AddAction("Aim", InputActionType::Pose),
       trigger = set->AddAction("Trigger", InputActionType::Axis1D);
  auto device = std::make_shared<Device>();
  aim->Bind(device, InputControl::Pose(0));
  trigger->Bind(device, InputControl::Axis(0));
  auto session = std::make_unique<Session>();
  auto* sessionState = session.get();
  XRView xr(std::move(session));
  std::optional<glm::mat4> panel = glm::mat4(1);
  XRImGuiInputProvider provider(windows, window, input, xr, aim, trigger,
                                [&] { return panel; });
  auto frame = [&](InputPose pose, float pressure)
  {
    device->state.values = {{InputControl::Pose(0), pose},
                            {InputControl::Axis(0), pressure}};
    io.DisplaySize = {1000, 700};
    io.DeltaTime = 1.f / 90;
    ImGuiInputContext context{io, {1000, 700}, io.DeltaTime};
    provider.Update(context);
    ImGui::NewFrame();
    ImGui::EndFrame();
  };
  frame(Aim(), 0);
  EXPECT_FALSE(io.MouseDown[0]);
  EXPECT_EQ(io.MousePos.x, 500);
  frame(Aim(), .6f);
  EXPECT_TRUE(io.MouseDown[0]);
  EXPECT_TRUE(ImGui::IsMouseClicked(0));
  frame(Aim(), .5f);
  EXPECT_TRUE(io.MouseDown[0]);
  frame(Aim({2, 0, 1}), .6f);
  EXPECT_TRUE(io.MouseDown[0]);
  EXPECT_GT(io.MousePos.x, 1000);
  frame(Aim(), .4f);
  EXPECT_FALSE(io.MouseDown[0]);
  EXPECT_TRUE(ImGui::IsMouseReleased(0));
  // A held trigger outside the panel cannot click when it moves onto the panel.
  frame(Aim({2, 0, 1}), .8f);
  EXPECT_FALSE(io.MouseDown[0]);
  frame(Aim(), .8f);
  EXPECT_FALSE(io.MouseDown[0]);
  frame(Aim(), 0);
  frame(Aim(), .8f);
  EXPECT_TRUE(io.MouseDown[0]);
  auto stale = Aim();
  stale.timestamp = 122;
  frame(stale, .8f);
  EXPECT_FALSE(io.MouseDown[0]);
  frame(Aim(), .8f);
  EXPECT_FALSE(io.MouseDown[0]);
  frame(Aim(), 0);
  frame(Aim(), .8f);
  EXPECT_TRUE(io.MouseDown[0]);
  auto foreign = Aim();
  foreign.space = {3, 4};
  frame(foreign, .8f);
  EXPECT_FALSE(io.MouseDown[0]);
  frame(Aim(), 0);
  frame(Aim(), .8f);
  EXPECT_TRUE(io.MouseDown[0]);
  panel.reset();
  frame(Aim(), .8f);
  EXPECT_FALSE(io.MouseDown[0]);
  panel = glm::mat4(1);
  frame(Aim(), 0);
  frame(Aim(), .8f);
  EXPECT_TRUE(io.MouseDown[0]);
  sessionState->state = XRSessionState::Visible;
  frame(Aim(), .8f);
  EXPECT_FALSE(io.MouseDown[0]);
}
} // namespace
} // namespace XRBaseExample
