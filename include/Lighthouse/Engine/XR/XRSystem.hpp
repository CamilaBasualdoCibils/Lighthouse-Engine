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

struct XRConfig
{
  std::function<std::unique_ptr<IXRBackend>()> factory;

  template <typename BackendType> void AddBackend()
  {
    static_assert(std::is_base_of_v<IXRBackend, BackendType>);
    factory = [] { return std::make_unique<BackendType>(); };
  }
};

class XRSystem
{
public:
  void Initialize(const XRConfig& config, std::string_view applicationName)
  {
    if (!config.factory)
      return;
    auto backend = config.factory();
    backend->Initialize(applicationName);
    m_backend = std::move(backend);
  }

  void Shutdown() noexcept { m_backend.reset(); }
  IXRBackend* GetBackend() noexcept { return m_backend.get(); }

  template <typename BackendType> BackendType* GetBackend() noexcept
  {
    return dynamic_cast<BackendType*>(GetBackend());
  }

private:
  std::unique_ptr<IXRBackend> m_backend;
};

} // namespace Lighthouse
