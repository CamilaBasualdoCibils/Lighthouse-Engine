#include <Lighthouse/Engine/IO/IOSystem.hpp>
#include <algorithm>
namespace Lighthouse
{
bool IOSystem::Initialize(const IOConfig& config, std::string_view name,
                          std::string& diagnostic)
{
  Shutdown();
  try
  {
    for (const auto& entry : config.backends)
    {
      auto backend = entry.factory();
      if (!backend)
        throw std::runtime_error("IO backend factory returned null");
      m_backends.push_back(std::move(backend));
      if (!m_backends.back()->Initialize({m_windows, name}, diagnostic))
      {
        Shutdown();
        return false;
      }
    }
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
void IOSystem::Shutdown() noexcept
{
  for (auto i = m_backends.rbegin(); i != m_backends.rend(); ++i)
    (*i)->Shutdown();
  m_backends.clear();
  m_windows.Shutdown();
}
std::vector<IODeviceInfo> IOSystem::EnumerateDevices()
{
  std::vector<IODeviceInfo> result;
  for (const auto& b : m_backends)
  {
    auto devices = b->EnumerateDevices();
    result.insert(result.end(), devices.begin(), devices.end());
  }
  return result;
}
std::vector<IODeviceInfo>
IOSystem::EnumerateDevices(IODeviceCapability capability)
{
  auto devices = EnumerateDevices();
  std::erase_if(devices, [=](const auto& d)
                { return !HasCapability(d.capabilities, capability); });
  return devices;
}
std::shared_ptr<IIODevice> IOSystem::OpenDevice(IODeviceID id,
                                                WindowHandle window)
{
  for (const auto& b : m_backends)
    for (const auto& d : b->EnumerateDevices())
      if (d.id == id)
        return b->OpenIODevice(id, window);
  throw std::invalid_argument(
      "IO device is unavailable or belongs to another IOSystem");
}
} // namespace Lighthouse
