#pragma once

#include <Lighthouse/Engine/Input/InputBackend.hpp>
#include <Lighthouse/Engine/XR/IXRBackend.hpp>
#include <Lighthouse/Engine/XR/IXRDisplayDevice.hpp>

namespace Lighthouse
{
class OpenXRBackend final : public IXRBackend, public IInputBackend
{
public:
  OpenXRBackend();
  ~OpenXRBackend() override;
  OpenXRBackend(const OpenXRBackend&) = delete;
  OpenXRBackend& operator=(const OpenXRBackend&) = delete;

  std::string_view Name() const noexcept override
  {
    return "OpenXR";
  }
  bool Initialize(const IOBackendContext&, std::string& diagnostic) override;
  bool Initialize(WindowManager&, std::string& diagnostic) override;
  void Initialize(std::string_view applicationName) override;
  void Shutdown() noexcept override;
  std::vector<InputDeviceInfo> Enumerate(InputDeviceType) override;
  std::shared_ptr<IInputDevice> OpenDevice(InputDeviceID,
                                           WindowHandle = {}) override;
  const IGraphicsDeviceInterop* GraphicsInterop() const noexcept override;
  const XRSystemInfo& SystemInfo() const noexcept override;
  std::unique_ptr<IXRSession> CreateSession(IRenderDevice&) override;

private:
  struct Impl;
  std::shared_ptr<Impl> m_impl;
};
} // namespace Lighthouse
