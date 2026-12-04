#include <Lighthouse/Engine/Core/EngineRuntime.hpp>
#include <Lighthouse/Engine/XR/IXRBackend.hpp>
#include <spdlog/spdlog.h>

namespace Lighthouse
{

EngineRuntime::~EngineRuntime()
{
  Shutdown();
}

bool EngineRuntime::Initialize(const Config& config)
{
  static const BackendRegistry emptyRegistry;
  return Initialize(config, emptyRegistry);
}

bool EngineRuntime::Initialize(const Config& config,
                               const BackendRegistry& backends)
{
  Shutdown();
  std::string diagnostic;
  if (!m_io.Initialize(config.io, config.name, diagnostic))
  {
    spdlog::error("IO initialization failed: {}", diagnostic);
    Shutdown();
    return false;
  }
  const IGraphicsDeviceInterop* interop{};
  for (auto* backend : m_io.GetBackends())
    if (auto* xr = dynamic_cast<IXRBackend*>(backend))
    {
      if (!interop)
        interop = xr->GraphicsInterop();
    }
  const RenderDeviceCreateInfo deviceConfig{
      .applicationName = config.name,
      .queues = {{.capabilities = RenderQueueCapability::Graphics |
                                  RenderQueueCapability::Compute |
                                  RenderQueueCapability::Transfer,
                  .minCount = 1}},
      .graphicsInterop = interop};
  m_backend = backends.Select(config.graphics, &deviceConfig);
  for (const auto& attempt : m_backend.attempts)
  {
    if (!attempt.selected)
      spdlog::warn("Graphics backend {}: {}", attempt.backend,
                   attempt.diagnostic);
  }
  if (!m_backend)
  {
    if (config.graphics.backends.empty() && !interop)
      return true;
    if (config.graphics.backends.empty())
      spdlog::error("XR requires a configured graphics backend");
    Shutdown();
    return false;
  }
  try
  {
    m_renderer = std::make_unique<RenderGraphComposer>(
        std::move(m_backend.device), &m_io.GetWindowManager());
    spdlog::info("Graphics backend: {} ({})", m_backend.selectedBackend,
                 m_renderer->GetRenderDevice()->GetCapabilities().deviceName);
    return true;
  }
  catch (const std::exception& error)
  {
    m_backend.attempts.push_back(
        {.backend = m_backend.selectedBackend, .diagnostic = error.what()});
    if (m_backend.backend)
      m_backend.backend->Shutdown();
    m_backend.backend.reset();
    Shutdown();
    return false;
  }
}

void EngineRuntime::Shutdown() noexcept
{
#ifdef LIGHTHOUSE_IMGUI
  m_toolBox.Clear();
#endif
  m_input.Shutdown();
  m_renderer.reset();
  m_backend.device.reset();
  if (m_backend.backend)
    m_backend.backend->Shutdown();
  m_backend.backend.reset();
  m_io.Shutdown();
}

} // namespace Lighthouse
