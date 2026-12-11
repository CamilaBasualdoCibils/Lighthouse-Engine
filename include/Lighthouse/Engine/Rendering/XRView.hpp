#pragma once

#include <Lighthouse/Engine/Rendering/RenderView.hpp>
#include <Lighthouse/Engine/XR/IXRSession.hpp>

namespace Lighthouse
{
class XRView final : public IOutputView
{
public:
  explicit XRView(std::unique_ptr<IXRSession> session);
  std::span<const XRProjectionTarget> Targets() const noexcept { return m_session->Targets(); }
  std::span<const XRProjectionView> Views() const noexcept { return m_session->Views(); }
  auto GetProjectionViews() const noexcept { return Views(); }
  std::int64_t PredictedDisplayTime() const noexcept { return m_session->PredictedDisplayTime(); }
  TrackingSpaceID ReferenceSpace() const noexcept { return m_session->ReferenceSpace(); }
  std::span<const RenderGraphResource> TargetResources() const noexcept { return m_resources; }
  XRSessionState State() const noexcept { return m_session->State(); }
  bool LastFrameSubmitted() const noexcept { return m_lastFrameSubmitted; }
  bool IsRunning() const noexcept { return m_session->IsRunning(); }
  std::chrono::nanoseconds PredictedDisplayPeriod() const noexcept
  {
    return m_session->PredictedDisplayPeriod();
  }

  std::optional<InputPose> TrackingPose(XRControl control, std::uint32_t hand = 0) const
  {
    return m_frameOpen ? m_session->TrackingPose(control, hand) : std::nullopt;
  }
  bool HasOpenFrame() const noexcept { return m_frameOpen; }

  void BuildGraph(ViewBuildContext&) override;
  void Detach(RenderGraphComposer&) override;
  void Begin(RenderGraphComposer*) override;
  void End(RenderGraphComposer*) override;
  void Abort(RenderGraphComposer*) noexcept override;

private:
  std::unique_ptr<IXRSession> m_session;
  std::vector<RenderGraphResource> m_resources;
  std::vector<bool> m_submitted;
  bool m_lastFrameSubmitted{};
  bool m_frameOpen{};
};
} // namespace Lighthouse
