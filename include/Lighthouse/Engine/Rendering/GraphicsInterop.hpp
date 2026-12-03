#pragma once

#include <cstdint>
#include <string_view>

namespace Lighthouse
{

// Low-level interop between a render backend and an external device provider.
// Creation parameters are interpreted by implementations of the named API.
struct NativeGraphicsRequest
{
  std::string_view api;
  const void* parameters{};
  void (*loader)(){};
};

class IGraphicsDeviceInterop
{
public:
  virtual ~IGraphicsDeviceInterop() = default;
  virtual bool SupportsGraphicsAPI(std::string_view api) const noexcept = 0;
  virtual std::uintptr_t CreateNativeInstance(const NativeGraphicsRequest&) const = 0;
  virtual std::uintptr_t SelectNativeAdapter(std::string_view api,
                                             std::uintptr_t instance) const = 0;
  virtual std::uintptr_t CreateNativeDevice(const NativeGraphicsRequest&,
                                             std::uintptr_t adapter) const = 0;
};

struct NativeGraphicsBinding
{
  std::string_view api;
  std::uintptr_t instance{}, adapter{}, device{};
  std::uint32_t queueFamily{}, queueIndex{};
  std::uintptr_t display{}, configuration{}, context{};
  void (*loader)(){};
  std::uint32_t apiMajor{}, apiMinor{};
};

} // namespace Lighthouse
