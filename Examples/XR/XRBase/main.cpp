#include "XRImGuiInputProvider.hpp"
#include <Lighthouse/Backends/IO/GLFW/GLFWBackend.hpp>
#include <Lighthouse/Backends/IO/OpenXR/OpenXRBackend.hpp>
#include <Lighthouse/Engine/Assets/ShaderCompiler.hpp>
#include <Lighthouse/Engine/Core/Application.hpp>
#include <Lighthouse/Engine/Rendering/ImGuiRenderTargetView.hpp>
#include <Lighthouse/Engine/Rendering/ImGuiWindowInputProvider.hpp>
#include <Lighthouse/Engine/Rendering/XRView.hpp>
#ifdef LIGHTHOUSE_EXAMPLE_OpenGL
#include <Lighthouse/Backends/Render/OpenGL/OpenGLBackend.hpp>
#endif
#ifdef LIGHTHOUSE_EXAMPLE_Vulkan
#include <Lighthouse/Backends/Render/Vulkan/VulkanBackend.hpp>
#endif
#include <csignal>
#include <cstring>
#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>
#include <map>
#include <thread>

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
  bool m_reportedFrame{}, m_reportedTracking{};
  std::vector<std::shared_ptr<IInputDevice>> m_devices;
  std::shared_ptr<IInputDevice> m_left, m_right;
  std::shared_ptr<InputActionSet> m_trackingActions;
  std::shared_ptr<InputAction> m_handPose, m_rightAim, m_rightTrigger;
  glm::vec3 m_panelOffset{0, .15f, -.05f};
  glm::vec3 m_panelRotation{-45, 0, 0};
  glm::vec2 m_panelSize{.4f, .28f};
  struct MatrixBinding
  {
    BufferHandle buffer;
    DescriptorSetHandle set;
  };
  std::vector<MatrixBinding> m_matrices;
  IRenderDevice* m_device{};
  ShaderModuleHandle m_vertex, m_fragment;
  DescriptorSetLayoutHandle m_setLayout;
  PipelineLayoutHandle m_layout;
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
    if (m_trackingActions)
      GetInputSystem().RemoveActionSet(m_trackingActions);
    for (const auto& binding : m_matrices)
    {
      m_device->DestroyDescriptorSet(binding.set);
      m_device->DestroyBuffer(binding.buffer);
    }
    if (m_layout)
      m_device->DestroyPipelineLayout(m_layout);
    if (m_setLayout)
      m_device->DestroyDescriptorSetLayout(m_setLayout);
    if (m_sampler)
      m_device->DestroySampler(m_sampler);
    if (m_vertex)
      m_device->DestroyModule(m_vertex);
    if (m_fragment)
      m_device->DestroyModule(m_fragment);
  }

  void OnStart() override
  {
    auto& renderer = GetRenderer();
    m_device = renderer.GetRenderDevice();
    m_graphics = GetGraphicsBackend()->Name();
    for (const auto& info : GetIOSystem().EnumerateInputDevices())
    {
      if (!HasCapability(info.capabilities,
                         IODeviceCapability::SpatialTracking))
        continue;
      auto opened = GetIOSystem().OpenDevice(info.id);
      auto input = std::dynamic_pointer_cast<IInputDevice>(opened);
      if (input)
      {
        m_devices.push_back(input);
        if (info.role == "left_hand" && !m_left)
          m_left = input;
        if (info.role == "right_hand" && !m_right)
          m_right = input;
      }
      if (!m_xr)
        if (auto display = std::dynamic_pointer_cast<IXRDisplayDevice>(opened))
        {
          m_info = &display->SystemInfo();
          const auto xr =
              renderer.CreateView<XRView>(display->CreateSession(*m_device));
          m_xr = renderer.GetView<XRView>(xr);
        }
    }
    m_trackingActions = GetInputSystem().CreateActionSet("Spatial panel");
    m_handPose =
        m_trackingActions->AddAction("Left grip", InputActionType::Pose);
    if (m_left)
      m_handPose->Bind(m_left, InputControl::Pose(XRControl::GripPose));
    m_rightAim =
        m_trackingActions->AddAction("Right aim", InputActionType::Pose);
    m_rightTrigger =
        m_trackingActions->AddAction("Right trigger", InputActionType::Axis1D);
    if (m_right)
    {
      m_rightAim->Bind(m_right, InputControl::Pose(XRControl::AimPose));
      m_rightTrigger->Bind(m_right, InputControl::Axis(XRControl::Trigger));
    }
    m_trackingActions->SetEnabled(true);
    const auto window = renderer.CreateWindowView(
        {.title = "Lighthouse XRBase", .width = 1000, .height = 700},
        {.vsync = false});
    m_window = renderer.GetView<WindowView>(window);
    const auto ui = renderer.CreateView<ImGuiRenderTargetView>(
        ImGuiRenderTargetDesc{.resolution = {1000, 700}}, [this] { Draw(); });
    m_ui = renderer.GetView<ImGuiRenderTargetView>(ui);
    if (m_xr)
      m_ui->SetInputProvider(
          std::make_unique<XRBaseExample::XRImGuiInputProvider>(
              GetWindowManager(), m_window->window, GetInputSystem(), *m_xr,
              m_rightAim, m_rightTrigger, [this] { return PanelModel(); }));
    else
      m_ui->SetInputProvider(std::make_unique<ImGuiWindowInputProvider>(
          GetWindowManager(), m_window->window));
    InitializeComposite();
    renderer.AddLambdaTechnique([this](TechniqueBuildContext& context)
                                { BuildComposite(context); });
    renderer.Compile();
  }

private:
  void InitializeComposite()
  {
    // ImGui's native renderers use their API's framebuffer origin. Match the
    // source texture orientation when drawing into the engine's viewport.
    const auto flip = m_graphics == "Vulkan" ? "-1.0" : "1.0";
    const std::string vertex = std::string(R"(#version 450
layout(set=0,binding=1) uniform Transform { mat4 mvp; } transform;
layout(location=0) out vec2 uv;
void main() {
    const vec2 corners[6] = vec2[6](vec2(0,0), vec2(1,0), vec2(0,1), vec2(0,1), vec2(1,0), vec2(1,1));
    vec2 p = corners[gl_VertexIndex];
    gl_Position = transform.mvp * vec4(p * 2.0 - 1.0, 0.0, 1.0);
    uv = vec2(p.x, 0.5 + (p.y - 0.5) * )") +
                               flip + R"();
})";
    m_vertex = m_device->CreateShaderModule(
        ShaderCompiler::Compile(vertex, {.stage = ShaderStage::Vertex}));
    m_fragment = m_device->CreateShaderModule(
        ShaderCompiler::Compile(R"(#version 450
layout(set=0,binding=0) uniform sampler2D panel;
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
void main() { color = texture(panel, uv); }
)",
                                {.stage = ShaderStage::Fragment}));
    m_setLayout = m_device->CreateDescriptorSetLayout(
        {.bindings = {{.binding = 0,
                       .type = DescriptorType::CombinedImageSampler,
                       .stages = ShaderStageFlags::Fragment},
                      {.binding = 1,
                       .type = DescriptorType::UniformBuffer,
                       .stages = ShaderStageFlags::Vertex}}});
    m_layout = m_device->CreatePipelineLayout({.sets = {m_setLayout}});
    for (std::size_t i = 0; i < (m_xr ? 2 * m_xr->Targets().size() + 1 : 1);
         ++i)
    {
      const auto buffer = m_device->CreateBuffer(
          {.size = sizeof(glm::mat4),
           .usage = BufferUsage::Uniform,
           .memory = {.preferredLocation = MemoryLocation::HostLocal,
                      .requiredAccess =
                          MemoryAccess::CPUWrite | MemoryAccess::GPURead}});
      const auto set = m_device->CreateDescriptorSet({m_setLayout});
      m_matrices.push_back({buffer, set});
      DescriptorWrite write{.binding = 1,
                            .resource = DescriptorBufferInfo{buffer}};
      m_device->UpdateDescriptorSet(set, std::span(&write, 1));
    }
    m_sampler =
        m_device->CreateSampler({.addressU = SamplerAddressMode::ClampToEdge,
                                 .addressV = SamplerAddressMode::ClampToEdge});
  }

  GraphicsPipelineHandle Pipeline(ImageFormat format)
  {
    const auto found = m_pipelines.find(format);
    if (found != m_pipelines.end())
      return found->second;
    const auto pipeline =
        m_device->CreatePipeline({.vertexShader = m_vertex,
                                  .fragmentShader = m_fragment,
                                  .colorFormats = {format},
                                  .layout = m_layout});
    m_pipelines.emplace(format, pipeline);
    return pipeline;
  }

  std::optional<glm::mat4> PanelModel() const
  {
    if (!m_xr || !m_handPose->IsActive())
      return {};
    const auto& pose = m_handPose->GetPose();
    if (!pose.positionValid || !pose.orientationValid ||
        pose.timestamp != m_xr->PredictedDisplayTime() ||
        pose.space != m_xr->ReferenceSpace())
      return {};
    return glm::translate(glm::mat4(1), pose.position) *
           glm::mat4_cast(pose.orientation) *
           glm::translate(glm::mat4(1), m_panelOffset) *
           glm::mat4_cast(glm::quat(glm::radians(m_panelRotation))) *
           glm::scale(glm::mat4(1), glm::vec3(m_panelSize * .5f, 1));
  }

  void DrawImage(IRenderCommandList& commands, ImageViewHandle source,
                 ImageViewHandle output, ImageFormat format,
                 FramebufferSize size, const glm::mat4& matrix,
                 std::size_t bindingIndex, bool draw = true)
  {
    const auto& binding = m_matrices.at(bindingIndex);
    const DescriptorWrite write{.resource =
                                    DescriptorImageInfo{source, m_sampler}};
    m_device->UpdateDescriptorSet(binding.set, std::span(&write, 1));
    auto mapped = m_device->MapMemory(binding.buffer);
    std::memcpy(mapped.data(), glm::value_ptr(matrix), sizeof(matrix));
    m_device->FlushMappedMemoryRange(binding.buffer, 0, sizeof(matrix));
    m_device->UnmapMemory(binding.buffer);
    commands.BeginRendering({.colorAttachment = output,
                             .clearColor = true,
                             .width = size.width,
                             .height = size.height});
    if (draw)
    {
      commands.BindPipeline(Pipeline(format));
      commands.BindDescriptorSet(0, binding.set);
      commands.Draw(PrimitiveTopology::Triangles, 6, 0);
    }
    commands.EndRendering();
  }

  void BuildComposite(TechniqueBuildContext& context)
  {
    const auto desktopFormat = m_window->GetSwapchainInfo().imageFormat;
    Pipeline(desktopFormat);
    if (!m_xr)
    {
      struct Pass
      {
        RenderGraphResource panel, output;
      };
      context.graph.AddPass<Pass>(
          "Desktop ImGui preview",
          [this](RenderGraph::Builder& builder, Pass& pass)
          {
            pass.panel = builder.Read(m_ui->GetRenderTarget());
            pass.output =
                builder.Write(m_window->GetAcquiredImageAsRGResource());
            builder.SetSideEffect();
          },
          [this, desktopFormat](const Pass& pass,
                                FrameGraphPassResources& resources,
                                RenderGraphExecutePassContext& execute)
          {
            const auto output = resources.get<ImportedOutputImage>(pass.output)
                                    .currentImageView;
            const auto size = m_window->GetWindow()->GetFramebufferSize();
            if (output && size.width && size.height)
              DrawImage(*execute.commandList,
                        resources.get<RenderGraphImage>(pass.panel).viewHandle,
                        output, desktopFormat, size, glm::mat4(1), 0);
          });
      return;
    }

    struct EyePass
    {
      RenderGraphResource panel;
      std::vector<RenderGraphResource> eyes;
    };
    const auto& eyePass = context.graph.AddPass<EyePass>(
        "Render XR eyes",
        [this](RenderGraph::Builder& builder, EyePass& pass)
        {
          pass.panel = builder.Read(m_ui->GetRenderTarget());
          for (const auto& target : m_xr->Targets())
          {
            auto image = builder.Create<RenderGraphImage>(
                "XR eye color",
                {target.width, target.height, target.format,
                 ImageUsage::ColorAttachment | ImageUsage::Sampled});
            pass.eyes.push_back(builder.Write(image));
          }
        },
        [this](const EyePass& pass, FrameGraphPassResources& resources,
               RenderGraphExecutePassContext& execute)
        {
          const auto source =
              resources.get<RenderGraphImage>(pass.panel).viewHandle;
          const auto projections = m_xr->GetProjectionViews();
          const auto model = PanelModel();
          for (std::size_t eye = 0; eye < pass.eyes.size(); ++eye)
          {
            const auto& target = m_xr->Targets()[eye];
            const bool draw = model && eye < projections.size();
            glm::mat4 matrix(1);
            if (draw)
            {
              const auto& projection = projections[eye].projection;
              matrix = projection.GetProjectionMatrix(.05f, 100.f) *
                       projection.GetViewMatrix() * *model;
            }
            DrawImage(
                *execute.commandList, source,
                resources.get<RenderGraphImage>(pass.eyes[eye]).viewHandle,
                target.format, {target.width, target.height}, matrix, eye,
                draw);
          }
        });
    for (const auto& target : m_xr->Targets())
      Pipeline(target.format);

    struct PresentPass
    {
      std::vector<RenderGraphResource> eyes, outputs;
      RenderGraphResource desktop;
    };
    context.graph.AddPass<PresentPass>(
        "Present XR and mirror left eye",
        [this, eyes = eyePass.eyes](RenderGraph::Builder& builder,
                                    PresentPass& pass)
        {
          for (auto eye : eyes)
            pass.eyes.push_back(builder.Read(eye));
          for (auto output : m_xr->TargetResources())
            pass.outputs.push_back(builder.Write(output));
          pass.desktop =
              builder.Write(m_window->GetAcquiredImageAsRGResource());
          builder.SetSideEffect();
        },
        [this, desktopFormat](const PresentPass& pass,
                              FrameGraphPassResources& resources,
                              RenderGraphExecutePassContext& execute)
        {
          auto& commands = *execute.commandList;
          for (std::size_t eye = 0; eye < pass.outputs.size(); ++eye)
          {
            const auto output =
                resources.get<ImportedOutputImage>(pass.outputs[eye])
                    .currentImageView;
            if (!output)
              continue;
            const auto& target = m_xr->Targets()[eye];
            DrawImage(
                commands,
                resources.get<RenderGraphImage>(pass.eyes[eye]).viewHandle,
                output, target.format, {target.width, target.height},
                glm::mat4(1), pass.eyes.size() + eye);
          }
          const auto output =
              resources.get<ImportedOutputImage>(pass.desktop).currentImageView;
          const auto size = m_window->GetWindow()->GetFramebufferSize();
          if (!output || !size.width || !size.height || pass.eyes.empty())
            return;
          const auto& left = m_xr->Targets().front();
          const float eyeAspect = float(left.width) / left.height;
          const float windowAspect = float(size.width) / size.height;
          glm::vec3 scale(1);
          if (windowAspect > eyeAspect)
            scale.x = eyeAspect / windowAspect;
          else
            scale.y = windowAspect / eyeAspect;
          DrawImage(
              commands,
              resources.get<RenderGraphImage>(pass.eyes.front()).viewHandle,
              output, desktopFormat, size, glm::scale(glm::mat4(1), scale),
              2 * pass.eyes.size(), !m_xr->GetProjectionViews().empty());
        });
  }

  void Draw()
  {
    // Output Begin() has sampled tracking at this frame's predicted display
    // time.
    if (!m_xr)
      GetInputSystem().Update();
    if (m_left && !m_reportedTracking)
    {
      const auto& pose = m_handPose->GetPose();
      if (pose.positionValid && pose.orientationValid)
      {
        spdlog::info("Left grip tracking valid at {} in space {}:{}; velocity "
                     "valid={}/{}",
                     pose.timestamp, pose.space.backend, pose.space.space,
                     pose.linearVelocityValid, pose.angularVelocityValid);
        m_reportedTracking = true;
      }
    }
    const auto size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({size.x * 0.5f, size.y * 0.5f}, ImGuiCond_Always,
                            {0.5f, 0.5f});
    ImGui::SetNextWindowSize({size.x * 0.9f, size.y * 0.94f}, ImGuiCond_Always);
    ImGui::Begin("Lighthouse XRBase", nullptr,
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoCollapse);
    ImGui::SetWindowFontScale(size.y / 580.f);
    if (m_xr)
    {
      ImGui::TextUnformatted(
          "Point with the right controller; squeeze the trigger to click.");
      static int clicks = 0;
      if (ImGui::Button("Test controller click"))
        ++clicks;
      ImGui::SameLine();
      ImGui::Text("Clicks: %d", clicks);
    }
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
    ImGui::Text("Orientation tracking  %s",
                m_info->orientationTracking ? "yes" : "no");
    ImGui::Text("Position tracking  %s",
                m_info->positionTracking ? "yes" : "no");
    ImGui::Text("Maximum image  %u x %u", m_info->maxSwapchainWidth,
                m_info->maxSwapchainHeight);
    ImGui::Text("Maximum layers  %u", m_info->maxLayerCount);
    ImGui::DragFloat3("Panel offset", &m_panelOffset.x, .005f);
    ImGui::DragFloat3("Panel rotation", &m_panelRotation.x, 1.f);
    ImGui::DragFloat2("Panel size", &m_panelSize.x, .005f, .05f, 2.f);
    for (const auto& device : m_devices)
      if (ImGui::TreeNode(device->Info().name.c_str()))
      {
        const auto state = device->ReadState();
        ImGui::Text("Connected: %s", state.connected ? "yes" : "no");
        for (const auto& control : device->Info().controls)
        {
          const auto value = state.GetValue(control.control);
          ImGui::TextUnformatted(control.name.c_str());
          ImGui::SameLine();
          if (!value)
          {
            ImGui::TextUnformatted("inactive");
            continue;
          }
          std::visit(
              [](const auto& v)
              {
                using T = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<T, InputPose>)
                {
                  ImGui::Text("P %.2f %.2f %.2f / Q %.2f %.2f %.2f %.2f",
                              v.position.x, v.position.y, v.position.z,
                              v.orientation.x, v.orientation.y, v.orientation.z,
                              v.orientation.w);
                  ImGui::Text("Valid P/Q %d/%d; tracked %d/%d; velocity %d/%d",
                              v.positionValid, v.orientationValid,
                              v.positionTracked, v.orientationTracked,
                              v.linearVelocityValid, v.angularVelocityValid);
                  ImGui::Text("Linear %.2f %.2f %.2f; angular %.2f %.2f %.2f",
                              v.linearVelocity.x, v.linearVelocity.y,
                              v.linearVelocity.z, v.angularVelocity.x,
                              v.angularVelocity.y, v.angularVelocity.z);
                  ImGui::Text("Sample %lld; space %llu:%llu",
                              (long long)v.timestamp,
                              (unsigned long long)v.space.backend,
                              (unsigned long long)v.space.space);
                }
                else if constexpr (std::is_same_v<T, bool> ||
                                   std::is_same_v<T, float>)
                  ImGui::Text("%.3f", double(v));
                else
                {
                  for (int j = 0; j < v.length(); ++j)
                  {
                    ImGui::Text("%.3f", double(v[j]));
                    ImGui::SameLine();
                  }
                  ImGui::NewLine();
                }
              },
              *value);
        }
        ImGui::TreePop();
      }
    ImGui::Text("Projection views  %zu", m_xr->Targets().size());
    for (const auto& target : m_xr->Targets())
      ImGui::BulletText("%u x %u", target.width, target.height);
    const std::chrono::duration<float, std::milli> period =
        m_xr->PredictedDisplayPeriod();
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
           (m_xr && (m_xr->State() == XRSessionState::Exiting ||
                     m_xr->State() == XRSessionState::Lost));
  }
};
} // namespace

int main(int argc, char** argv)
{
  Lighthouse::Config config;
  config.name = "Lighthouse XRBase";
  config.AddIOBackend<Lighthouse::GLFWBackend>();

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
    config.AddIOBackend<Lighthouse::OpenXRBackend>();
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
