#include <Lighthouse/Backends/Input/GLFW/GLFWInputBackend.hpp>
#include <Lighthouse/Engine/Engine.hpp>
#ifdef LIGHTHOUSE_EXAMPLE_OpenGL
#include <Lighthouse/Backends/Render/OpenGL/OpenGLBackend.hpp>
#endif
#ifdef LIGHTHOUSE_EXAMPLE_Vulkan
#include <Lighthouse/Backends/Render/Vulkan/VulkanBackend.hpp>
#endif
#ifdef LIGHTHOUSE_IMGUI
#include <Lighthouse/Engine/Rendering/ImGuiView.hpp>
#include <imgui.h>
#endif

class WindowSceneExample : public Lighthouse::IApplication {
public:
    void OnStart() override {
        using namespace Lighthouse;
        const auto handle = GetRenderer().CreateWindowView(RenderWindowDesc{
            .title = "Lighthouse Window", .width = 960, .height = 540});
        auto* view = GetRenderer().GetView<WindowView>(handle);
        GetRenderer().AddLambdaTechnique([view](TechniqueBuildContext& ctx) {
            struct Data { RenderGraphResource image; };
            ctx.graph.AddPass<Data>("clear window green",
                [view](RenderGraph::Builder& builder, Data& data) {
                    data.image = builder.Write(view->GetAcquiredImageAsRGResource());
                },
                [view](const Data& data, FrameGraphPassResources& resources, RenderGraphExecutePassContext& ctx) {
                    const auto& image = resources.get<ImportedWindowView>(data.image);
                    const auto size = view->GetWindow()->GetFramebufferSize();
                    ctx.commandList->BeginRendering({.colorAttachment = image.currentImageView,
                        .clearColor = true, .clearColorValue = {0.f, 1.f, 0.f},
                        .width = size.width, .height = size.height});
                    ctx.commandList->EndRendering();
                });
        });
#ifdef LIGHTHOUSE_IMGUI
        GetRenderer().CreateView<ImGuiView>([] { ImGui::ShowDemoWindow(); });
#endif
        GetRenderer().Compile();
    }
    void OnUpdate(float) override { GetRenderer().Render(); }
};
int main() {
    Lighthouse::Config config{.name = "Lighthouse Window and Scene Example",
        .graphics = {.selection = Lighthouse::BackendSelection::FirstAvailable}};
    config.AddInputBackend<Lighthouse::GLFWInputBackend>();
#ifdef LIGHTHOUSE_EXAMPLE_OpenGL
    config.AddRenderBackend<Lighthouse::OpenGLBackend>();
#endif
#ifdef LIGHTHOUSE_EXAMPLE_Vulkan
    config.AddRenderBackend<Lighthouse::VulkanBackend>();
#endif
    return Lighthouse::Run<WindowSceneExample>(config);
}
