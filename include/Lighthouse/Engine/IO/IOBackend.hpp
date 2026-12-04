#pragma once
#include <Lighthouse/Engine/Core/Handle.hpp>
#include <Lighthouse/Engine/IO/IODevice.hpp>
#include <string_view>
namespace Lighthouse
{
class WindowManager;
struct IOBackendContext
{
  WindowManager& windows;
  std::string_view applicationName;
};
class IIOBackend
{
public:
  virtual ~IIOBackend() = default;
  virtual std::string_view Name() const noexcept = 0;
  virtual bool Initialize(const IOBackendContext&, std::string& diagnostic) = 0;
  virtual void Shutdown() noexcept = 0;
  virtual std::vector<IODeviceInfo> EnumerateDevices() = 0;
  virtual std::shared_ptr<IIODevice> OpenIODevice(IODeviceID,
                                                  WindowHandle = {}) = 0;
};
} // namespace Lighthouse
