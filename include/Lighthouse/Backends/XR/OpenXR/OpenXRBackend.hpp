#pragma once

#include <Lighthouse/Engine/XR/XRSystem.hpp>

namespace Lighthouse
{
class OpenXRBackend final : public IXRBackend
{
public:
  OpenXRBackend();
  ~OpenXRBackend() override;
  OpenXRBackend(const OpenXRBackend&) = delete;
  OpenXRBackend& operator=(const OpenXRBackend&) = delete;

  void Initialize(std::string_view applicationName) override;
  const IGraphicsDeviceInterop* GraphicsInterop() const noexcept override;
  const XRSystemInfo& SystemInfo() const noexcept override;
  std::unique_ptr<IXRSession> CreateSession(IRenderDevice&) override;

private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
};
} // namespace Lighthouse
