#pragma once
#ifdef LIGHTHOUSE_IMGUI

#include <Lighthouse/Engine/Rendering/RenderView.hpp>
#include <glm/vec2.hpp>
#include <chrono>
#include <functional>

struct ImGuiIO;
struct ImGuiContext;

namespace Lighthouse
{
class IImGuiDevice;

struct ImGuiInputContext
{
  ImGuiIO& io;
  glm::uvec2 resolution;
  float deltaTime;
};

class IImGuiInputProvider
{
public:
  virtual ~IImGuiInputProvider() = default;
  virtual void Update(ImGuiInputContext&) = 0;
};

struct ImGuiRenderTargetDesc
{
  glm::uvec2 resolution{1280, 720};
  ImageFormat format{ImageFormat::RGBA8};
  Vec3 clearColor{};
  float clearAlpha{1.f};
};

class ImGuiRenderTargetView final : public IRenderView
{
public:
  ImGuiRenderTargetView(ImGuiRenderTargetDesc, std::function<void()> draw);
  ~ImGuiRenderTargetView() override;

  // Recompile the graph after changing the resolution.
  void SetResolution(glm::uvec2);
  glm::uvec2 GetResolution() const noexcept { return m_desc.resolution; }
  void SetInputProvider(std::unique_ptr<IImGuiInputProvider>);
  void SetInputProvider(std::function<void(ImGuiInputContext&)>);
  RenderGraphResource GetRenderTarget() const noexcept { return m_target; }
  void BuildGraph(ViewBuildContext&) override;
  void Detach(RenderGraphComposer&) override;

private:
  void Render(const RenderPassDesc&, IImGuiDevice&, IRenderCommandList&);
  ImGuiRenderTargetDesc m_desc;
  std::function<void()> m_draw;
  std::unique_ptr<IImGuiInputProvider> m_input;
  ImGuiContext* m_context{};
  IImGuiDevice* m_device{};
  RenderGraphResource m_target{kInvalidGraphResource};
  std::chrono::steady_clock::time_point m_lastFrame{};
};
} // namespace Lighthouse
#endif
