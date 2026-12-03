#include <Lighthouse/Backends/XR/OpenXR/OpenXRBackend.hpp>
#include <Lighthouse/Backends/Input/GLFW/GLFWInputBackend.hpp>
#include <Lighthouse/Engine/Core/Application.hpp>
#include <Lighthouse/Engine/Assets/ShaderCompiler.hpp>
#include <Lighthouse/Engine/Rendering/ImGuiRenderTargetView.hpp>
#include <Lighthouse/Engine/Rendering/ImGuiWindowInputProvider.hpp>
#include <Lighthouse/Engine/Rendering/XRView.hpp>
#ifdef LIGHTHOUSE_EXAMPLE_OpenGL
#include <Lighthouse/Backends/Render/OpenGL/OpenGLBackend.hpp>
#endif
#ifdef LIGHTHOUSE_EXAMPLE_Vulkan
#include <Lighthouse/Backends/Render/Vulkan/VulkanBackend.hpp>
#endif
#include <imgui.h>
#include <thread>
#include <csignal>
#include <map>

namespace
{
using namespace Lighthouse;

volatile std::sig_atomic_t closeRequested{};

class XRBase final : public IApplication
{
  XRView* m_xr{};
  WindowView* m_window{};
  ImGuiRenderTargetView* m_ui{};
  const XRSystemInfo* m_info{};
  std::string m_graphics;
  bool m_reportedFrame{};
  IRenderDevice* m_device{};
  ShaderModuleHandle m_vertex, m_fragment;
  DescriptorSetLayoutHandle m_setLayout;
  PipelineLayoutHandle m_layout;
  DescriptorSetHandle m_set;
  SamplerHandle m_sampler;
  std::map<ImageFormat, GraphicsPipelineHandle> m_pipelines;

public:
  ~XRBase() override
  {
    if (!m_device)
      return;
    GetRenderer().GetRenderGraph().Drain();
    for (const auto& [format, pipeline] : m_pipelines)
      m_device->DestroyPipeline(pipeline);
    if (m_set) m_device->DestroyDescriptorSet(m_set);
    if (m_layout) m_device->DestroyPipelineLayout(m_layout);
    if (m_setLayout) m_device->DestroyDescriptorSetLayout(m_setLayout);
    if (m_sampler) m_device->DestroySampler(m_sampler);
    if (m_vertex) m_device->DestroyModule(m_vertex);
    if (m_fragment) m_device->DestroyModule(m_fragment);
  }

  void OnStart() override
  {
    auto& renderer = GetRenderer();
    m_device = renderer.GetRenderDevice();
    m_graphics = GetGraphicsBackend()->Name();
    if (auto* backend = GetXRSystem().GetBackend())
    {
      m_info = &backend->SystemInfo();
      // The composer ends outputs in creation order. Submit the headset
      // before presenting the desktop mirror.
      const auto xr = renderer.CreateView<XRView>(backend->CreateSession(*m_device));
      m_xr = renderer.GetView<XRView>(xr);
    }
    const auto window = renderer.CreateWindowView(
        {.title = "Lighthouse XRBase", .width = 1000, .height = 700},
        {.vsync = false});
    m_window = renderer.GetView<WindowView>(window);
    const auto ui = renderer.CreateView<ImGuiRenderTargetView>(
        ImGuiRenderTargetDesc{.resolution = {1000, 700}}, [this] { Draw(); });
    m_ui = renderer.GetView<ImGuiRenderTargetView>(ui);
    m_ui->SetInputProvider(std::make_unique<ImGuiWindowInputProvider>(
        GetWindowManager(), m_window->window));
    InitializeComposite();
    renderer.AddLambdaTechnique([this](TechniqueBuildContext& context) { BuildComposite(context); });
    renderer.Compile();
  }

private:
  void InitializeComposite()
  {
    // ImGui's native renderers use their API's framebuffer origin. Match the
    // source texture orientation when drawing into the engine's viewport.
    const auto flip = m_graphics == "Vulkan" ? "-1.0" : "1.0";
    const std::string vertex = std::string(R"(#version 450
layout(location=0) out vec2 uv;
void main() {
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
    uv = vec2(p.x, 0.5 + (p.y - 0.5) * )") + flip + R"();
})";
    m_vertex = m_device->CreateShaderModule(
        ShaderCompiler::Compile(vertex, {.stage = ShaderStage::Vertex}));
    m_fragment = m_device->CreateShaderModule(ShaderCompiler::Compile(R"(#version 450
layout(set=0,binding=0) uniform sampler2D panel;
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
void main() { color = texture(panel, uv); }
)", {.stage = ShaderStage::Fragment}));
    m_setLayout = m_device->CreateDescriptorSetLayout({
        .bindings = {{.binding = 0, .type = DescriptorType::CombinedImageSampler,
                      .stages = ShaderStageFlags::Fragment}}});
    m_layout = m_device->CreatePipelineLayout({.sets = {m_setLayout}});
    m_set = m_device->CreateDescriptorSet({m_setLayout});
    m_sampler = m_device->CreateSampler({.addressU = SamplerAddressMode::ClampToEdge,
                                        .addressV = SamplerAddressMode::ClampToEdge});
  }

  GraphicsPipelineHandle Pipeline(ImageFormat format)
  {
    const auto found = m_pipelines.find(format);
    if (found != m_pipelines.end())
      return found->second;
    const auto pipeline = m_device->CreatePipeline({
        .vertexShader = m_vertex, .fragmentShader = m_fragment,
        .colorFormats = {format}, .layout = m_layout});
    m_pipelines.emplace(format, pipeline);
    return pipeline;
  }

  void BuildComposite(TechniqueBuildContext& context)
  {
    struct Target
    {
      RenderGraphResource color;
      GraphicsPipelineHandle pipeline;
      FramebufferSize extent;
    };
    std::vector<Target> targets{{m_window->GetAcquiredImageAsRGResource(),
        Pipeline(m_window->GetSwapchainInfo().imageFormat), {}}};
    if (m_xr)
      for (std::size_t i = 0; i < m_xr->Targets().size(); ++i)
      {
        const auto& target = m_xr->Targets()[i];
        targets.push_back({m_xr->TargetResources()[i], Pipeline(target.format),
                           {target.width, target.height}});
      }
    struct Pass { RenderGraphResource panel; std::vector<Target> targets; };
    context.graph.AddPass<Pass>("Composite ImGui into outputs",
        [panel = m_ui->GetRenderTarget(), targets = std::move(targets)](
            RenderGraph::Builder& builder, Pass& pass)
        {
          pass.panel = builder.Read(panel);
          pass.targets = targets;
          for (auto& target : pass.targets)
            target.color = builder.Write(target.color);
          builder.SetSideEffect();
        },
        [this](const Pass& pass, FrameGraphPassResources& resources,
               RenderGraphExecutePassContext& execute)
        {
          const auto panel = resources.get<RenderGraphImage>(pass.panel).viewHandle;
          const DescriptorWrite write{.resource = DescriptorImageInfo{panel, m_sampler}};
          m_device->UpdateDescriptorSet(m_set, std::span(&write, 1));
          auto& commands = *execute.commandList;
          for (std::size_t i = 0; i < pass.targets.size(); ++i)
          {
            const auto& target = pass.targets[i];
            const auto view = resources.get<ImportedOutputImage>(target.color).currentImageView;
            const auto size = i == 0 ? m_window->GetWindow()->GetFramebufferSize() : target.extent;
            if (!view || !size.width || !size.height)
              continue;
            if (i == 0)
              commands.PipelineBarrier({.memoryBarriers = std::array{MemoryBarrierDesc{.srcStageMask = PipelineStage::ColorAttachmentOutput,
                  .srcAccessMask = PipelineAccess::ColorAttachmentWrite,
                  .dstStageMask = PipelineStage::ColorAttachmentOutput,
                  .dstAccessMask = PipelineAccess::ColorAttachmentWrite}}});
            commands.BeginRendering({.colorAttachment = view, .clearColor = true,
                                     .width = size.width, .height = size.height});
            commands.BindPipeline(target.pipeline);
            commands.BindDescriptorSet(0, m_set);
            commands.Draw(PrimitiveTopology::Triangles, 3, 0);
            commands.EndRendering();
          }
        });
  }

  void Draw()
  {
    const auto size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({size.x * 0.5f, size.y * 0.5f}, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({size.x * 0.54f, 0}, ImGuiCond_Always);
    ImGui::Begin("Lighthouse XRBase", nullptr,
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
    ImGui::SetWindowFontScale(size.y / 580.f);
    static char label[64] = "Type here on the desktop";
    ImGui::InputText("Label", label, sizeof(label));
    ImGui::Text("Graphics  %s", m_graphics.c_str());
    if (!m_info)
    {
      ImGui::TextUnformatted("Desktop preview");
      ImGui::End();
      return;
    }
    ImGui::Text("Runtime  %s", m_info->runtimeName.c_str());
    ImGui::Text("Headset  %s", m_info->systemName.c_str());
    ImGui::Text("Orientation tracking  %s", m_info->orientationTracking ? "yes" : "no");
    ImGui::Text("Position tracking  %s", m_info->positionTracking ? "yes" : "no");
    ImGui::Text("Maximum image  %u x %u", m_info->maxSwapchainWidth, m_info->maxSwapchainHeight);
    ImGui::Text("Maximum layers  %u", m_info->maxLayerCount);
    ImGui::Text("Projection views  %zu", m_xr->Targets().size());
    for (const auto& target : m_xr->Targets())
      ImGui::BulletText("%u x %u", target.width, target.height);
    const std::chrono::duration<float, std::milli> period = m_xr->PredictedDisplayPeriod();
    ImGui::Text("Predicted display period  %.2f ms", period.count());
    ImGui::End();
  }

public:
  void OnUpdate(float) override
  {
    GetRenderer().Render();
    if (m_xr && !m_reportedFrame && m_xr->LastFrameSubmitted())
    {
      spdlog::info("Submitted {} XR projection views using {}",
                   m_xr->Targets().size(), m_graphics);
      m_reportedFrame = true;
    }
    if (m_xr && !m_xr->IsRunning())
      std::this_thread::sleep_for(std::chrono::milliseconds(15));
  }

  bool ShouldClose() const override
  {
    return closeRequested || IApplication::ShouldClose() ||
           (m_xr && (m_xr->State() == XRSessionState::Exiting || m_xr->State() == XRSessionState::Lost));
  }
};
}

int main(int argc, char** argv)
{
  Lighthouse::Config config;
  config.name = "Lighthouse XRBase";
  config.AddInputBackend<Lighthouse::GLFWInputBackend>();

#ifdef LIGHTHOUSE_EXAMPLE_Vulkan
  std::string_view api = "vulkan";
#else
  std::string_view api = "opengl";
#endif
  bool desktopOnly = false;
  for (int i = 1; i < argc; ++i)
    if (std::string_view(argv[i]) == "--desktop")
      desktopOnly = true;
    else
      api = argv[i];
  if (!desktopOnly)
    config.AddXRBackend<Lighthouse::OpenXRBackend>();
#ifdef LIGHTHOUSE_EXAMPLE_OpenGL
  if (api == "opengl")
    config.AddRenderBackend<Lighthouse::OpenGLBackend>();
#endif
#ifdef LIGHTHOUSE_EXAMPLE_Vulkan
  if (api == "vulkan")
    config.AddRenderBackend<Lighthouse::VulkanBackend>();
#endif
  if (argc > 3 || config.graphics.backends.empty())
  {
    std::cerr << "Usage: LighthouseXRBase [vulkan|opengl] [--desktop]\n";
    return 2;
  }
  std::signal(SIGINT, [](int) { closeRequested = 1; });
  return Lighthouse::Run<XRBase>(config);
}
