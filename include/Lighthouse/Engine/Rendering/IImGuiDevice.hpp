#pragma once
#include <Lighthouse/Engine/Rendering/RenderTypes.hpp>

namespace Lighthouse {
class IRenderCommandList;
class WindowManager;

// Called with the owning ImGui context current.
class IImGuiDevice {
public:
    virtual ~IImGuiDevice() = default;
    virtual void InitializeImGui(WindowManager& windows) = 0;
    // Called after graph submission, before presentation. Preserve scene color.
    // Offscreen contexts use the same draw renderer without a platform host.
    virtual void InitializeImGuiTargets(ImageFormat format, std::uint32_t targetCount)
    {
      throw std::logic_error("ImGui image targets are unsupported by this render device");
    }
    // Record the current ImGui draw data inside an active color render pass.
    virtual void RecordImGuiDraw(IRenderCommandList&)
    {
      throw std::logic_error("ImGui image targets are unsupported by this render device");
    }
    virtual void ShutdownImGui() noexcept = 0;
    // EndImGuiFrame restores the caller's graphics context, including on failure.
    virtual void BeginImGuiFrame() = 0;
    virtual void RenderImGuiViewports() = 0;
    virtual void EndImGuiFrame() noexcept = 0;
};
} // namespace Lighthouse
