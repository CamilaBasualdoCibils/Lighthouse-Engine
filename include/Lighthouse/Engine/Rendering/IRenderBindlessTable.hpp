#pragma once

#include <Lighthouse/Engine/Rendering/RenderTypes.hpp>

namespace Lighthouse
{
struct RenderBindlessTableDesc
{
  std::uint32_t sampledImages{};
  std::uint32_t samplers{};
  std::uint32_t storageBuffers{};
};

// Low-level table storage. The caller manages slot allocation and retires
// submitted uses before replacing slots or destroying the table or resources.
class IRenderBindlessTable
{
public:
  virtual ~IRenderBindlessTable() = default;
  virtual DescriptorSetLayoutHandle GetLayout() const noexcept = 0;
  virtual DescriptorSetHandle GetSet() const noexcept = 0;
  virtual void SetSampledImage(std::uint32_t index, ImageViewHandle image) = 0;
  virtual void SetSampler(std::uint32_t index, SamplerHandle sampler) = 0;
  virtual void SetStorageBuffer(std::uint32_t index, const DescriptorBufferInfo& buffer) = 0;
};
}
