#pragma once

#include <Lighthouse/Engine/Input/InputTypes.hpp>
#include <Lighthouse/Engine/Rendering/RenderTypes.hpp>
#include <array>
#include <chrono>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <span>
#include <optional>
#include <stdexcept>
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

enum class XRClipDepth
{
  MinusOneToOne,
  ZeroToOne
};
struct XRProjection
{
  InputPose pose;
  float angleLeft{}, angleRight{}, angleUp{}, angleDown{};
  glm::mat4 GetViewMatrix() const
  {
    const auto rotation =
        glm::mat4_cast(glm::conjugate(glm::normalize(pose.orientation)));
    return rotation * glm::translate(glm::mat4(1), -pose.position);
  }
  glm::mat4 GetProjectionMatrix(float nearPlane, float farPlane,
                                XRClipDepth depth = XRClipDepth::ZeroToOne,
                                bool flipY = false) const
  {
    if (!(std::isfinite(nearPlane) && std::isfinite(farPlane) && nearPlane > 0 && farPlane > nearPlane))
      throw std::invalid_argument("Invalid XR clip planes");
    const float l = std::tan(angleLeft), r = std::tan(angleRight);
    const float b = std::tan(angleDown), t = std::tan(angleUp);
    glm::mat4 m(0);
    m[0][0] = 2 / (r - l);
    m[1][1] = 2 / (t - b);
    m[2][0] = (r + l) / (r - l);
    m[2][1] = (t + b) / (t - b);
    m[2][3] = -1;
    if (depth == XRClipDepth::ZeroToOne)
    {
      m[2][2] = -farPlane / (farPlane - nearPlane);
      m[3][2] = -farPlane * nearPlane / (farPlane - nearPlane);
    }
    else
    {
      m[2][2] = -(farPlane + nearPlane) / (farPlane - nearPlane);
      m[3][2] = -2 * farPlane * nearPlane / (farPlane - nearPlane);
    }
    if (flipY)
    {
      m[1][1] = -m[1][1];
      m[2][1] = -m[2][1];
    }
    return m;
  }
};
struct XRProjectionView
{
  AcquiredSwapchainImage image;
  XRProjection projection;
};

enum class XRSessionState
{
  Idle,
  Ready,
  Synchronized,
  Visible,
  Focused,
  Stopping,
  Exiting,
  Lost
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
  virtual std::int64_t PredictedDisplayTime() const noexcept
  {
    return 0;
  }
  virtual TrackingSpaceID ReferenceSpace() const noexcept
  {
    return {};
  }
  virtual std::optional<InputPose> TrackingPose(XRControl, std::uint32_t = 0) const { return {}; }
  virtual void BeginFrame() = 0;
  // The caller retires all image work before ending this frame.
  virtual void EndFrame(bool submitProjection) = 0;
};
} // namespace Lighthouse
