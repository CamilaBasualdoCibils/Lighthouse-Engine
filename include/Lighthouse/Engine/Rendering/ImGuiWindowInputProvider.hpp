#pragma once
#ifdef LIGHTHOUSE_IMGUI
#include <Lighthouse/Engine/Rendering/ImGuiRenderTargetView.hpp>
#include <optional>

namespace Lighthouse
{
class WindowManager;

struct ImGuiWindowInputRegion
{
  // Coordinates in logical window units, as used by the window cursor.
  glm::vec2 origin{};
  glm::vec2 size{};
};

class ImGuiWindowInputProvider final : public IImGuiInputProvider
{
public:
  ImGuiWindowInputProvider(WindowManager&, WindowHandle);
  ~ImGuiWindowInputProvider() override;
  void SetRegion(std::optional<ImGuiWindowInputRegion>);
  void Update(ImGuiInputContext&) override;

private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
};
} // namespace Lighthouse
#endif
