#pragma once
#include <Lighthouse/Engine/IO/IOBackend.hpp>
#include <Lighthouse/Engine/Window/WindowManager.hpp>
#include <functional>
#include <stdexcept>
#include <type_traits>
#include <typeindex>
namespace Lighthouse
{
struct ConfiguredIOBackend
{
  std::type_index type;
  std::function<std::unique_ptr<IIOBackend>()> factory;
};
struct IOConfig
{
  std::vector<ConfiguredIOBackend> backends;
  template <class T> void AddBackend()
  {
    static_assert(std::is_base_of_v<IIOBackend, T>);
    for (const auto& entry : backends)
      if (entry.type == typeid(T))
        return;
    backends.push_back({typeid(T), [] { return std::make_unique<T>(); }});
  }
};
class IOSystem
{
public:
  ~IOSystem()
  {
    Shutdown();
  }
  bool Initialize(const IOConfig&, std::string_view applicationName,
                  std::string& diagnostic);
  void Shutdown() noexcept;
  WindowManager& GetWindowManager() noexcept
  {
    return m_windows;
  }
  const WindowManager& GetWindowManager() const noexcept
  {
    return m_windows;
  }
  std::vector<IIOBackend*> GetBackends() const
  {
    std::vector<IIOBackend*> result;
    for (const auto& b : m_backends)
      result.push_back(b.get());
    return result;
  }
  template <class T> T& GetBackend() const
  {
    for (const auto& b : m_backends)
      if (auto* p = dynamic_cast<T*>(b.get()))
        return *p;
    throw std::out_of_range("IO backend is not configured or initialized");
  }
  std::vector<IODeviceInfo> EnumerateDevices();
  std::vector<IODeviceInfo> EnumerateDevices(IODeviceCapability);
  auto EnumerateInputDevices()
  {
    return EnumerateDevices(IODeviceCapability::Input);
  }
  auto EnumerateDisplays()
  {
    return EnumerateDevices(IODeviceCapability::Display |
                            IODeviceCapability::XRDisplay);
  }
  auto EnumerateAudioDevices()
  {
    return EnumerateDevices(IODeviceCapability::AudioInput |
                            IODeviceCapability::AudioOutput);
  }
  std::shared_ptr<IIODevice> OpenDevice(IODeviceID, WindowHandle = {});

private:
  WindowManager m_windows;
  std::vector<std::unique_ptr<IIOBackend>> m_backends;
};
} // namespace Lighthouse
