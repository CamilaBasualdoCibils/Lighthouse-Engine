#include <Lighthouse/Engine/Rendering/ImGuiRenderTargetView.hpp>
#ifdef LIGHTHOUSE_IMGUI
#include <Lighthouse/Engine/Rendering/IImGuiDevice.hpp>
#include <Lighthouse/Engine/Rendering/RenderGraphComposer.hpp>
#include <imgui.h>

namespace Lighthouse
{
namespace
{
struct RestoreContext
{
  ImGuiContext* previous{ImGui::GetCurrentContext()};
  ~RestoreContext() { ImGui::SetCurrentContext(previous); }
};

class CallbackInput final : public IImGuiInputProvider
{
public:
  explicit CallbackInput(std::function<void(ImGuiInputContext&)> callback)
      : m_callback(std::move(callback)) {}
  void Update(ImGuiInputContext& context) override { m_callback(context); }
private:
  std::function<void(ImGuiInputContext&)> m_callback;
};
} // namespace

ImGuiRenderTargetView::ImGuiRenderTargetView(ImGuiRenderTargetDesc desc,
                                           std::function<void()> draw)
    : m_desc(desc), m_draw(std::move(draw))
{
  SetResolution(desc.resolution);
  if (!m_draw || desc.format == ImageFormat::Undefined)
    throw std::invalid_argument("ImGui render target requires a draw callback and a color format");
}

ImGuiRenderTargetView::~ImGuiRenderTargetView()
{
  if (!m_context)
    return;
  RestoreContext restore;
  if (restore.previous == m_context)
    restore.previous = nullptr;
  ImGui::SetCurrentContext(m_context);
  m_device->ShutdownImGui();
  ImGui::DestroyContext(m_context);
}

void ImGuiRenderTargetView::SetResolution(glm::uvec2 resolution)
{
  if (!resolution.x || !resolution.y)
    throw std::invalid_argument("ImGui render target cannot have a zero extent");
  m_desc.resolution = resolution;
}

void ImGuiRenderTargetView::SetInputProvider(std::unique_ptr<IImGuiInputProvider> provider)
{
  m_input = std::move(provider);
}

void ImGuiRenderTargetView::SetInputProvider(std::function<void(ImGuiInputContext&)> callback)
{
  m_input = callback ? std::make_unique<CallbackInput>(std::move(callback)) : nullptr;
}

void ImGuiRenderTargetView::BuildGraph(ViewBuildContext& context)
{
  auto* device = dynamic_cast<IImGuiDevice*>(&context.device);
  if (!device || (m_device && m_device != device))
    throw std::logic_error("ImGui render target requires its owning ImGui render device");
  struct Pass { RenderGraphResource target; };
  const auto desc = m_desc;
  const auto& pass = context.graph.AddPass<Pass>("ImGui offscreen color",
      [desc](RenderGraph::Builder& builder, Pass& data)
      {
        data.target = builder.Create<RenderGraphImage>("ImGui color",
            {desc.resolution.x, desc.resolution.y, desc.format,
             ImageUsage::Sampled | ImageUsage::ColorAttachment | ImageUsage::TransferSource});
        data.target = builder.Write(data.target);
      },
      [this, device, desc](const Pass& data, FrameGraphPassResources& resources,
                          RenderGraphExecutePassContext& execute)
      {
        const auto view = resources.get<RenderGraphImage>(data.target).viewHandle;
        const RenderPassDesc target{.colorAttachment = view, .clearColor = true,
            .clearColorValue = desc.clearColor, .width = desc.resolution.x,
            .height = desc.resolution.y, .clearColorAlpha = desc.clearAlpha};
        Render(target, *device, *execute.commandList);
      });
  m_target = pass.target;
}

void ImGuiRenderTargetView::Detach(RenderGraphComposer& renderer)
{
  renderer.GetRenderGraph().Clear();
}

void ImGuiRenderTargetView::Render(const RenderPassDesc& target, IImGuiDevice& device,
                                    IRenderCommandList& commands)
{
  RestoreContext restore;
  if (!m_context)
  {
    IMGUI_CHECKVERSION();
    auto* context = ImGui::CreateContext();
    ImGui::SetCurrentContext(context);
    try { device.InitializeImGuiTargets(m_desc.format, 1); }
    catch (...) { ImGui::DestroyContext(context); throw; }
    m_context = context;
    m_device = &device;
    ImGui::GetIO().IniFilename = nullptr;
  }
  ImGui::SetCurrentContext(m_context);
  auto& io = ImGui::GetIO();
  const auto now = std::chrono::steady_clock::now();
  io.DeltaTime = m_lastFrame.time_since_epoch().count()
      ? std::max(0.000001f, std::chrono::duration<float>(now - m_lastFrame).count())
      : 1.f / 60.f;
  m_lastFrame = now;
  io.DisplaySize = {static_cast<float>(target.width), static_cast<float>(target.height)};
  io.DisplayFramebufferScale = {1.f, 1.f};
  device.BeginImGuiFrame();
  bool frameStarted = false;
  try
  {
    if (m_input)
    {
      ImGuiInputContext input{io, {target.width, target.height}, io.DeltaTime};
      m_input->Update(input);
    }
    ImGui::NewFrame();
    frameStarted = true;
    m_draw();
    ImGui::Render();
    frameStarted = false;
    commands.BeginRendering(target);
    device.RecordImGuiDraw(commands);
    commands.EndRendering();
  }
  catch (...)
  {
    if (frameStarted)
      ImGui::EndFrame();
    device.EndImGuiFrame();
    throw;
  }
  device.EndImGuiFrame();
}
} // namespace Lighthouse
#endif
