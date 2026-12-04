#pragma once
#include <Lighthouse/Engine/IO/IODevice.hpp>
#include <Lighthouse/Engine/Rendering/GraphicsInterop.hpp>
#include <Lighthouse/Engine/XR/IXRSession.hpp>
namespace Lighthouse
{
class IRenderDevice;
struct XRViewConfiguration
{
  std::uint64_t id{};
  std::vector<XRProjectionTarget> views;
};
class IXRDisplayDevice : public virtual IIODevice
{
public:
  virtual const XRSystemInfo& SystemInfo() const noexcept = 0;
  virtual std::vector<XRViewConfiguration> ViewConfigurations() const = 0;
  virtual std::unique_ptr<IXRSession> CreateSession(IRenderDevice&) = 0;
};
} // namespace Lighthouse
