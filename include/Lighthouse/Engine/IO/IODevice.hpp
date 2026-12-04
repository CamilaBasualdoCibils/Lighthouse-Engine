#pragma once
#include <Lighthouse/Engine/Input/InputTypes.hpp>
#include <atomic>
#include <memory>
#include <string>
#include <vector>
namespace Lighthouse
{
inline std::uint64_t AllocateIOIdentity()
{
  static std::atomic_uint64_t next{1};
  return next.fetch_add(1);
}
enum class IODeviceCapability : std::uint32_t
{
  None = 0,
  Input = 1,
  Display = 2,
  XRDisplay = 4,
  SpatialTracking = 8,
  Haptics = 16,
  AudioInput = 32,
  AudioOutput = 64
};
constexpr IODeviceCapability operator|(IODeviceCapability a,
                                       IODeviceCapability b)
{
  return static_cast<IODeviceCapability>(static_cast<std::uint32_t>(a) |
                                         static_cast<std::uint32_t>(b));
}
constexpr bool HasCapability(IODeviceCapability value, IODeviceCapability flag)
{
  return (static_cast<std::uint32_t>(value) &
          static_cast<std::uint32_t>(flag)) != 0;
}
enum class InputDeviceType
{
  Keyboard,
  Mouse,
  Controller,
  Headset,
  Tracker,
  Other
};
struct IODeviceID
{
  std::uint64_t backend{}, device{};
  bool operator==(const IODeviceID&) const = default;
};
using InputDeviceID = IODeviceID;
struct InputControlInfo
{
  InputControl control;
  std::string name;
};
struct IODeviceInfo
{
  IODeviceID id;
  InputDeviceType type{};
  std::string name;
  IODeviceCapability capabilities{IODeviceCapability::Input};
  std::string group, role;
  std::vector<InputControlInfo> controls;
};
using InputDeviceInfo = IODeviceInfo;
class IIODevice
{
public:
  virtual ~IIODevice() = default;
  virtual const IODeviceInfo& Info() const noexcept = 0;
  virtual void Close() noexcept = 0;
  virtual bool IsConnected() const = 0;
};
} // namespace Lighthouse
