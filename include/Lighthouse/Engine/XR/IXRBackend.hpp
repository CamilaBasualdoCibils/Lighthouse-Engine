#pragma once

#include <functional>
#include <memory>
#include <string_view>
#include <type_traits>
#include <Lighthouse/Engine/Rendering/GraphicsInterop.hpp>
#include <Lighthouse/Engine/XR/IXRSession.hpp>

namespace Lighthouse
{

class IRenderDevice;

class IXRBackend
{
public:
  virtual ~IXRBackend() = default;
  virtual void Initialize(std::string_view applicationName) = 0;
  virtual const IGraphicsDeviceInterop* GraphicsInterop() const noexcept = 0;
  virtual const XRSystemInfo& SystemInfo() const noexcept = 0;
  // The backend and device must outlive the session.
  virtual std::unique_ptr<IXRSession> CreateSession(IRenderDevice&) = 0;
};

} // namespace Lighthouse
