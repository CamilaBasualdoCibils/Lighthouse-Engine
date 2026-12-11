#include <Lighthouse/Engine/Rendering/XRView.hpp>
#include <Lighthouse/Engine/Rendering/RenderGraphComposer.hpp>

namespace Lighthouse
{
XRView::XRView(std::unique_ptr<IXRSession> session) : m_session(std::move(session))
{
  if (!m_session)
    throw std::invalid_argument("XRView requires a session");
  m_submitted.resize(m_session->Targets().size());
}

void XRView::BuildGraph(ViewBuildContext& context)
{
  m_resources.clear();
  const auto targets = Targets();
  m_submitted.resize(targets.size());
  m_resources.reserve(targets.size());
  for (std::size_t index = 0; index < targets.size(); ++index)
  {
    ImportedOutputImage image([this, index]() -> std::optional<AcquiredSwapchainImage>
    {
      const auto views = Views();
      if (index >= views.size())
        return std::nullopt;
      return views[index].image;
    });
    image.written = [this, index] { m_submitted[index] = true; };
    m_resources.push_back(context.graph.Import(
        "XR projection color", ImportedOutputImage::Desc{targets[index].releaseLayout},
        std::move(image)));
  }
}

void XRView::Detach(RenderGraphComposer& renderer)
{
  Abort(&renderer);
  renderer.GetRenderGraph().Clear();
}

void XRView::Begin(RenderGraphComposer*)
{
  if (m_frameOpen)
    return;
  m_frameOpen = true;
  m_lastFrameSubmitted = false;
  std::fill(m_submitted.begin(), m_submitted.end(), false);
  m_session->BeginFrame();
}

void XRView::End(RenderGraphComposer* renderer)
{
  if (!Views().empty())
    renderer->GetRenderGraph().Drain();
  const auto submit = !m_submitted.empty() &&
      std::ranges::all_of(m_submitted, [](bool ready) { return ready; });
  m_frameOpen = false;
  m_session->EndFrame(submit);
  m_lastFrameSubmitted = submit;
}

void XRView::Abort(RenderGraphComposer* renderer) noexcept
{
  if (!std::exchange(m_frameOpen, false))
    return;
  try
  {
    if (!Views().empty())
      renderer->GetRenderGraph().Drain();
    m_session->EndFrame(false);
  }
  catch (const std::exception& error)
  {
    spdlog::error("XR frame cleanup failed: {}", error.what());
  }
}
} // namespace Lighthouse
