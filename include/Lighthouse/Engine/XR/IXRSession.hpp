#pragma once

#include <Lighthouse/Engine/Rendering/RenderTypes.hpp>
#include <array>
#include <chrono>
#include <span>
#include <string>

namespace Lighthouse
{
struct XRSystemInfo
{
  std::string runtimeName, systemName;
  bool orientationTracking{}, positionTracking{};
  std::uint32_t maxSwapchainWidth{}, maxSwapchainHeight{}, maxLayerCount{};
};

struct XRProjectionTarget
{
  std::uint32_t width{}, height{};
  ImageFormat format{};
  ImageLayout releaseLayout{ImageLayout::ColorAttachment};
};

struct XRProjectionView
{
  AcquiredSwapchainImage image;
  std::array<float, 3> position;
  std::array<float, 4> orientation; // x, y, z, w
  float angleLeft{}, angleRight{}, angleUp{}, angleDown{};
};

enum class XRSessionState
{
  Idle, Ready, Synchronized, Visible, Focused, Stopping, Exiting, Lost
};

class IXRSession
{
public:
  virtual ~IXRSession() = default;
  virtual std::span<const XRProjectionTarget> Targets() const noexcept = 0;
  virtual std::span<const XRProjectionView> Views() const noexcept = 0;
  virtual XRSessionState State() const noexcept = 0;
  virtual bool IsRunning() const noexcept = 0;
  virtual std::chrono::nanoseconds PredictedDisplayPeriod() const noexcept = 0;
  virtual void BeginFrame() = 0;
  // The caller retires all image work before ending this frame.
  virtual void EndFrame(bool submitProjection) = 0;
};
} // namespace Lighthouse
