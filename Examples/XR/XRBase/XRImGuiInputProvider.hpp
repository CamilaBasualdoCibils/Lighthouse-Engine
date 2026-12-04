#pragma once
// Example-local controller interaction. This is deliberately not an engine API.
#include <Lighthouse/Engine/Input/InputSystem.hpp>
#include <Lighthouse/Engine/Rendering/ImGuiRenderTargetView.hpp>
#include <Lighthouse/Engine/Rendering/XRView.hpp>
#include <optional>

namespace XRBaseExample
{
struct PanelHit
{
  glm::vec2 pixel;
  bool inside;
};
// Panel model maps the unit quad [-1,1] to the tracking space. Aim points along
// -Z.
std::optional<PanelHit> IntersectPanel(const Lighthouse::InputPose& aim,
                                       const glm::mat4& panel,
                                       glm::uvec2 resolution);

class XRImGuiInputProvider final : public Lighthouse::IImGuiInputProvider
{
public:
  XRImGuiInputProvider(Lighthouse::WindowManager&, Lighthouse::WindowHandle,
                       Lighthouse::InputSystem&, Lighthouse::XRView&,
                       std::shared_ptr<Lighthouse::InputAction> aim,
                       std::shared_ptr<Lighthouse::InputAction> trigger,
                       std::function<std::optional<glm::mat4>()> panel);
  ~XRImGuiInputProvider() override;
  void Update(Lighthouse::ImGuiInputContext&) override;

private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
};
} // namespace XRBaseExample
