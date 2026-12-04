#pragma once
#include <Lighthouse/Engine/Input/InputBackend.hpp>
namespace Lighthouse
{
// All operations, including device state reads, must run on the initializing
// thread. GLFW exposes one logical keyboard/mouse, not individual physical
// devices.
class GLFWBackend final : public IInputBackend
{
public:
  static constexpr std::string_view BackendName = "GLFW";
  GLFWBackend();
  ~GLFWBackend() override;
  GLFWBackend(const GLFWBackend&) = delete;
  GLFWBackend& operator=(const GLFWBackend&) = delete;
  std::string_view Name() const noexcept override
  {
    return BackendName;
  }
  bool Initialize(WindowManager& windows, std::string& diagnostic) override;
  void Shutdown() noexcept override;
  std::vector<InputDeviceInfo> Enumerate(InputDeviceType type) override;
  std::vector<IODeviceInfo> EnumerateDevices() override;
  std::shared_ptr<IIODevice> OpenIODevice(IODeviceID,
                                          WindowHandle = {}) override;
  std::shared_ptr<IInputDevice> OpenDevice(InputDeviceID id,
                                           WindowHandle window = {}) override;

private:
  struct State;
  std::shared_ptr<State> m_state;
};
} // namespace Lighthouse
