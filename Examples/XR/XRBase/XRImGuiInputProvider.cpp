#include "XRImGuiInputProvider.hpp"
#include <Lighthouse/Engine/Window/WindowManager.hpp>
#include <imgui.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <cfloat>
#include <cmath>
#include <unordered_map>

namespace XRBaseExample
{
using namespace Lighthouse;
namespace
{
ImGuiKey TranslateKey(int key)
{
  if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z)
    return static_cast<ImGuiKey>(ImGuiKey_A + key - GLFW_KEY_A);
  if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9)
    return static_cast<ImGuiKey>(ImGuiKey_0 + key - GLFW_KEY_0);
  if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F24)
    return static_cast<ImGuiKey>(ImGuiKey_F1 + key - GLFW_KEY_F1);
  if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9)
    return static_cast<ImGuiKey>(ImGuiKey_Keypad0 + key - GLFW_KEY_KP_0);
  switch (key)
  {
#define KEY(native, imgui)                                                     \
  case GLFW_KEY_##native:                                                      \
    return ImGuiKey_##imgui
    KEY(TAB, Tab);
    KEY(LEFT, LeftArrow);
    KEY(RIGHT, RightArrow);
    KEY(UP, UpArrow);
    KEY(DOWN, DownArrow);
    KEY(PAGE_UP, PageUp);
    KEY(PAGE_DOWN, PageDown);
    KEY(HOME, Home);
    KEY(END, End);
    KEY(INSERT, Insert);
    KEY(DELETE, Delete);
    KEY(BACKSPACE, Backspace);
    KEY(SPACE, Space);
    KEY(ENTER, Enter);
    KEY(ESCAPE, Escape);
    KEY(LEFT_CONTROL, LeftCtrl);
    KEY(RIGHT_CONTROL, RightCtrl);
    KEY(LEFT_SHIFT, LeftShift);
    KEY(RIGHT_SHIFT, RightShift);
    KEY(LEFT_ALT, LeftAlt);
    KEY(RIGHT_ALT, RightAlt);
    KEY(LEFT_SUPER, LeftSuper);
    KEY(RIGHT_SUPER, RightSuper);
    KEY(APOSTROPHE, Apostrophe);
    KEY(COMMA, Comma);
    KEY(MINUS, Minus);
    KEY(PERIOD, Period);
    KEY(SLASH, Slash);
    KEY(SEMICOLON, Semicolon);
    KEY(EQUAL, Equal);
    KEY(LEFT_BRACKET, LeftBracket);
    KEY(RIGHT_BRACKET, RightBracket);
    KEY(BACKSLASH, Backslash);
    KEY(GRAVE_ACCENT, GraveAccent);
    KEY(CAPS_LOCK, CapsLock);
    KEY(SCROLL_LOCK, ScrollLock);
    KEY(NUM_LOCK, NumLock);
    KEY(PRINT_SCREEN, PrintScreen);
    KEY(PAUSE, Pause);
    KEY(MENU, Menu);
    KEY(KP_DECIMAL, KeypadDecimal);
    KEY(KP_DIVIDE, KeypadDivide);
    KEY(KP_MULTIPLY, KeypadMultiply);
    KEY(KP_SUBTRACT, KeypadSubtract);
    KEY(KP_ADD, KeypadAdd);
    KEY(KP_ENTER, KeypadEnter);
    KEY(KP_EQUAL, KeypadEqual);
#undef KEY
  default:
    return ImGuiKey_None;
  }
}
} // namespace

std::optional<PanelHit> IntersectPanel(const InputPose& aim,
                                       const glm::mat4& panel,
                                       glm::uvec2 resolution)
{
  if (!aim.positionValid || !aim.orientationValid || !resolution.x ||
      !resolution.y)
    return {};
  const float determinant = glm::determinant(panel);
  if (!std::isfinite(determinant) || std::abs(determinant) < 1e-10f)
    return {};
  const auto inverse = glm::inverse(panel);
  const auto origin = glm::vec3(inverse * glm::vec4(aim.position, 1));
  const auto direction =
      glm::vec3(inverse * glm::vec4(aim.orientation * glm::vec3(0, 0, -1), 0));
  // Reject the back of the panel, parallel rays, and intersections behind the
  // controller.
  if (direction.z >= -1e-6f)
    return {};
  const float distance = -origin.z / direction.z;
  if (!std::isfinite(distance) || distance <= 0)
    return {};
  const auto point = origin + distance * direction;
  if (!std::isfinite(point.x) || !std::isfinite(point.y))
    return {};
  return PanelHit{
      {(point.x + 1) * .5f * resolution.x, (1 - point.y) * .5f * resolution.y},
      std::abs(point.x) <= 1 && std::abs(point.y) <= 1};
}

struct XRImGuiInputProvider::Impl
{
  WindowManager& windows;
  WindowHandle window;
  InputSystem& input;
  XRView& xr;
  std::shared_ptr<InputAction> aim, trigger;
  std::function<std::optional<glm::mat4>()> panel;
  GLFWwindow* native{};
  GLFWkeyfun oldKey{};
  GLFWcharfun oldChar{};
  std::vector<std::function<void(ImGuiIO&)>> keyboard;
  bool triggerDown{}, mouseDown{}, armed{};
  static inline thread_local std::unordered_map<GLFWwindow*, Impl*> providers;

  Impl(WindowManager& windows, WindowHandle window, InputSystem& input,
       XRView& xr, std::shared_ptr<InputAction> aim,
       std::shared_ptr<InputAction> trigger,
       std::function<std::optional<glm::mat4>()> panel)
      : windows(windows), window(window), input(input), xr(xr),
        aim(std::move(aim)), trigger(std::move(trigger)),
        panel(std::move(panel))
  {
    const auto* value = windows.GetWindow(window);
    if (!value || !this->aim || !this->trigger || !this->panel)
      throw std::invalid_argument(
          "XR example input requires a live window and input actions");
    native = static_cast<GLFWwindow*>(value->NativeHandle());
    if (!providers.emplace(native, this).second)
      throw std::logic_error("XR example window already has an input provider");
    // Keep keyboard and text entry from the desktop, without treating the
    // mirrored eye image as a flat mouse-input region.
    oldKey = glfwSetKeyCallback(
        native,
        [](GLFWwindow* window, int key, int scan, int action, int mods)
        {
          auto& self = *providers.at(window);
          if (action != GLFW_REPEAT)
            self.keyboard.emplace_back(
                [=](ImGuiIO& io)
                {
                  io.AddKeyEvent(ImGuiMod_Ctrl, mods & GLFW_MOD_CONTROL);
                  io.AddKeyEvent(ImGuiMod_Shift, mods & GLFW_MOD_SHIFT);
                  io.AddKeyEvent(ImGuiMod_Alt, mods & GLFW_MOD_ALT);
                  io.AddKeyEvent(ImGuiMod_Super, mods & GLFW_MOD_SUPER);
                  if (const auto mapped = TranslateKey(key);
                      mapped != ImGuiKey_None)
                  {
                    io.AddKeyEvent(mapped, action == GLFW_PRESS);
                    io.SetKeyEventNativeData(mapped, key, scan);
                  }
                });
          if (self.oldKey)
            self.oldKey(window, key, scan, action, mods);
        });
    oldChar = glfwSetCharCallback(native,
                                  [](GLFWwindow* window, unsigned code)
                                  {
                                    auto& self = *providers.at(window);
                                    self.keyboard.emplace_back(
                                        [code](ImGuiIO& io)
                                        { io.AddInputCharacter(code); });
                                    if (self.oldChar)
                                      self.oldChar(window, code);
                                  });
  }
  ~Impl()
  {
    if (windows.GetWindow(window))
    {
      glfwSetKeyCallback(native, oldKey);
      glfwSetCharCallback(native, oldChar);
    }
    providers.erase(native);
  }
  void Update(ImGuiInputContext& context)
  {
    // XR output Begin() has sampled the poses for the frame being rendered.
    input.Update();
    auto& io = context.io;
    const auto* value = windows.GetWindow(window);
    const bool desktopFocus = value && value->IsFocused();
    const bool xrFocus = xr.State() == XRSessionState::Focused;
    io.AddFocusEvent(xrFocus || desktopFocus);
    // Include GLFW's synthetic key releases when desktop focus is lost.
    for (const auto& event : keyboard)
      event(io);
    keyboard.clear();

    const auto& pose = aim->GetPose();
    const auto surface = panel();
    const bool valid = xrFocus && aim->IsActive() && trigger->IsActive() &&
                       surface && pose.positionValid && pose.orientationValid &&
                       pose.timestamp == xr.PredictedDisplayTime() &&
                       pose.space == xr.ReferenceSpace();
    const auto hit = valid ? IntersectPanel(pose, *surface, context.resolution)
                           : std::nullopt;
    const bool previousTrigger = triggerDown;
    const float pressure = valid ? trigger->GetAxis1D() : 0;
    triggerDown = valid && pressure >= (triggerDown ? .45f : .55f);
    if (!valid)
    {
      mouseDown = false;
      armed = false;
    }
    else
    {
      if (!triggerDown)
      {
        mouseDown = false;
        armed = true;
      }
      if (armed && !previousTrigger && triggerDown)
      {
        mouseDown = hit && hit->inside;
        armed = false;
      }
    }
    // Continue dragging beyond the quad's edges; tracking loss always releases.
    const bool pointer = hit && (hit->inside || mouseDown);
    io.AddMouseSourceEvent(ImGuiMouseSource_Pen);
    io.AddMousePosEvent(pointer ? hit->pixel.x : -FLT_MAX,
                        pointer ? hit->pixel.y : -FLT_MAX);
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, mouseDown);
    io.MouseDrawCursor = pointer;
  }
};
XRImGuiInputProvider::XRImGuiInputProvider(
    WindowManager& windows, WindowHandle window, InputSystem& input, XRView& xr,
    std::shared_ptr<InputAction> aim, std::shared_ptr<InputAction> trigger,
    std::function<std::optional<glm::mat4>()> panel)
    : m_impl(std::make_unique<Impl>(windows, window, input, xr, std::move(aim),
                                    std::move(trigger), std::move(panel)))
{
}
XRImGuiInputProvider::~XRImGuiInputProvider() = default;
void XRImGuiInputProvider::Update(ImGuiInputContext& context)
{
  m_impl->Update(context);
}
} // namespace XRBaseExample
