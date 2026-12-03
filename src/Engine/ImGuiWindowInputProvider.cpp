#include <Lighthouse/Engine/Rendering/ImGuiWindowInputProvider.hpp>
#ifdef LIGHTHOUSE_IMGUI
#include <Lighthouse/Engine/Window/WindowManager.hpp>
#include <imgui.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <cfloat>
#include <unordered_map>

namespace Lighthouse
{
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
#define KEY(native, imgui) case GLFW_KEY_##native: return ImGuiKey_##imgui
  KEY(TAB, Tab); KEY(LEFT, LeftArrow); KEY(RIGHT, RightArrow);
  KEY(UP, UpArrow); KEY(DOWN, DownArrow); KEY(PAGE_UP, PageUp);
  KEY(PAGE_DOWN, PageDown); KEY(HOME, Home); KEY(END, End);
  KEY(INSERT, Insert); KEY(DELETE, Delete); KEY(BACKSPACE, Backspace);
  KEY(SPACE, Space); KEY(ENTER, Enter); KEY(ESCAPE, Escape);
  KEY(LEFT_CONTROL, LeftCtrl); KEY(RIGHT_CONTROL, RightCtrl);
  KEY(LEFT_SHIFT, LeftShift); KEY(RIGHT_SHIFT, RightShift);
  KEY(LEFT_ALT, LeftAlt); KEY(RIGHT_ALT, RightAlt);
  KEY(LEFT_SUPER, LeftSuper); KEY(RIGHT_SUPER, RightSuper);
  KEY(APOSTROPHE, Apostrophe); KEY(COMMA, Comma); KEY(MINUS, Minus);
  KEY(PERIOD, Period); KEY(SLASH, Slash); KEY(SEMICOLON, Semicolon);
  KEY(EQUAL, Equal); KEY(LEFT_BRACKET, LeftBracket); KEY(RIGHT_BRACKET, RightBracket);
  KEY(BACKSLASH, Backslash); KEY(GRAVE_ACCENT, GraveAccent);
  KEY(CAPS_LOCK, CapsLock); KEY(SCROLL_LOCK, ScrollLock); KEY(NUM_LOCK, NumLock);
  KEY(PRINT_SCREEN, PrintScreen); KEY(PAUSE, Pause); KEY(MENU, Menu);
  KEY(KP_DECIMAL, KeypadDecimal); KEY(KP_DIVIDE, KeypadDivide);
  KEY(KP_MULTIPLY, KeypadMultiply); KEY(KP_SUBTRACT, KeypadSubtract);
  KEY(KP_ADD, KeypadAdd); KEY(KP_ENTER, KeypadEnter); KEY(KP_EQUAL, KeypadEqual);
#undef KEY
  default: return ImGuiKey_None;
  }
}
} // namespace

struct ImGuiWindowInputProvider::Impl
{
  WindowManager& windows;
  WindowHandle handle;
  GLFWwindow* native{};
  std::optional<ImGuiWindowInputRegion> region;
  static inline thread_local std::unordered_map<GLFWwindow*, Impl*> providers;
  GLFWkeyfun oldKey{};
  GLFWcharfun oldChar{};
  GLFWscrollfun oldScroll{};
  GLFWmousebuttonfun oldButton{};
  std::vector<std::function<void(ImGuiIO&)>> events;

  Impl(WindowManager& manager, WindowHandle window) : windows(manager), handle(window)
  {
    auto* value = windows.GetWindow(handle);
    if (!value)
      throw std::invalid_argument("ImGui input requires a live window");
    native = static_cast<GLFWwindow*>(value->NativeHandle());
    if (!providers.emplace(native, this).second)
      throw std::logic_error("Window already has an ImGui input provider");
    oldKey = glfwSetKeyCallback(native, [](GLFWwindow* window, int key, int scan, int action, int mods)
    {
      auto& self = *providers.at(window);
      if (action != GLFW_REPEAT)
      {
        self.events.emplace_back([=](ImGuiIO& io)
        {
          io.AddKeyEvent(ImGuiMod_Ctrl, mods & GLFW_MOD_CONTROL);
          io.AddKeyEvent(ImGuiMod_Shift, mods & GLFW_MOD_SHIFT);
          io.AddKeyEvent(ImGuiMod_Alt, mods & GLFW_MOD_ALT);
          io.AddKeyEvent(ImGuiMod_Super, mods & GLFW_MOD_SUPER);
          if (const auto mapped = TranslateKey(key); mapped != ImGuiKey_None)
          {
            io.AddKeyEvent(mapped, action == GLFW_PRESS);
            io.SetKeyEventNativeData(mapped, key, scan);
          }
        });
      }
      if (self.oldKey) self.oldKey(window, key, scan, action, mods);
    });
    oldChar = glfwSetCharCallback(native, [](GLFWwindow* window, unsigned code)
    {
      auto& self = *providers.at(window);
      self.events.emplace_back([code](ImGuiIO& io) { io.AddInputCharacter(code); });
      if (self.oldChar) self.oldChar(window, code);
    });
    oldScroll = glfwSetScrollCallback(native, [](GLFWwindow* window, double x, double y)
    {
      auto& self = *providers.at(window);
      if (self.ContainsCursor())
        self.events.emplace_back([=](ImGuiIO& io) { io.AddMouseWheelEvent(x, y); });
      if (self.oldScroll) self.oldScroll(window, x, y);
    });
    oldButton = glfwSetMouseButtonCallback(native, [](GLFWwindow* window, int button, int action, int mods)
    {
      auto& self = *providers.at(window);
      if (button < ImGuiMouseButton_COUNT && (action == GLFW_RELEASE || self.ContainsCursor()))
        self.events.emplace_back([=](ImGuiIO& io) { io.AddMouseButtonEvent(button, action == GLFW_PRESS); });
      if (self.oldButton) self.oldButton(window, button, action, mods);
    });
  }

  ~Impl()
  {
    if (windows.GetWindow(handle))
    {
      glfwSetKeyCallback(native, oldKey);
      glfwSetCharCallback(native, oldChar);
      glfwSetScrollCallback(native, oldScroll);
      glfwSetMouseButtonCallback(native, oldButton);
    }
    providers.erase(native);
  }

  ImGuiWindowInputRegion Region(const Window& window) const
  {
    return region.value_or(ImGuiWindowInputRegion{{}, {static_cast<float>(window.Width()), static_cast<float>(window.Height())}});
  }

  bool ContainsCursor() const
  {
    const auto* window = windows.GetWindow(handle);
    if (!window || !window->IsFocused())
      return false;
    double x{}, y{};
    glfwGetCursorPos(native, &x, &y);
    const auto area = Region(*window);
    return x >= area.origin.x && y >= area.origin.y &&
           x < area.origin.x + area.size.x && y < area.origin.y + area.size.y;
  }
};

ImGuiWindowInputProvider::ImGuiWindowInputProvider(WindowManager& windows, WindowHandle window)
    : m_impl(std::make_unique<Impl>(windows, window)) {}
ImGuiWindowInputProvider::~ImGuiWindowInputProvider() = default;

void ImGuiWindowInputProvider::SetRegion(std::optional<ImGuiWindowInputRegion> region)
{
  if (region && (region->size.x <= 0 || region->size.y <= 0))
    throw std::invalid_argument("ImGui input region must have a positive extent");
  m_impl->region = region;
}

void ImGuiWindowInputProvider::Update(ImGuiInputContext& context)
{
  auto& source = *m_impl;
  const auto* window = source.windows.GetWindow(source.handle);
  const bool focused = window && window->IsFocused();
  context.io.AddFocusEvent(focused);
  if (source.ContainsCursor())
  {
    const auto region = source.Region(*window);
    double x{}, y{};
    glfwGetCursorPos(source.native, &x, &y);
    context.io.AddMousePosEvent((x - region.origin.x) * context.resolution.x / region.size.x,
                                (y - region.origin.y) * context.resolution.y / region.size.y);
  }
  else
    context.io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
  if (focused)
    for (const auto& event : source.events)
      event(context.io);
  source.events.clear();
}
} // namespace Lighthouse
#endif
