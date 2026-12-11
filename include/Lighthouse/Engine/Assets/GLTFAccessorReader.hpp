#pragma once

#include <Lighthouse/Engine/Assets/Assets.hpp>
#include <cstring>
#include <fstream>
#include <limits>
#include <span>

namespace Lighthouse
{
class GLTFAccessorReader
{
public:
  GLTFAccessorReader(const GLTFAsset& asset, std::uint32_t index, std::size_t elementSize)
      : description(asset.accesors.at(index))
  {
    const auto& view = asset.bufferViews.at(description.bufferView).views.at(0);
    const auto& buffer = asset.buffers.at(view.buffer).data;
    if (const auto* raw = std::get_if<BufferAsset::RawData>(&buffer))
    {
      if (view.offset > raw->data.size() || view.size > raw->data.size() - view.offset)
        throw std::runtime_error("Invalid glTF mesh buffer view");
      bytes = std::span(raw->data).subspan(view.offset, view.size);
    }
    else
    {
      const auto& file = std::get<BufferAsset::FileRef>(buffer);
      if (view.offset > file.size || view.size > file.size - view.offset ||
          view.offset > std::numeric_limits<std::streamoff>::max() ||
          view.size > std::numeric_limits<std::streamsize>::max())
        throw std::runtime_error("Invalid glTF mesh file view");
      owned.resize(view.size);
      std::ifstream stream(file.path, std::ios::binary);
      if (!stream.seekg(static_cast<std::streamoff>(view.offset)) ||
          !stream.read(reinterpret_cast<char*>(owned.data()), static_cast<std::streamsize>(owned.size())))
        throw std::runtime_error("Cannot read glTF mesh buffer: " + file.path.string());
      bytes = owned;
    }

    stride = view.byteStride.value_or(elementSize);
    if (description.byteOffset < 0 || stride < elementSize)
      throw std::runtime_error("Invalid glTF mesh accessor");
    const auto offset = static_cast<std::size_t>(description.byteOffset);
    if (offset > view.size || (description.count &&
        (elementSize > view.size - offset ||
         description.count - 1 > (view.size - offset - elementSize) / stride)))
      throw std::runtime_error("glTF mesh accessor exceeds its buffer view");
    bytes = bytes.subspan(offset);
  }

  template<class T> T Read(std::size_t index) const
  {
    T result;
    std::memcpy(&result, bytes.data() + index * stride, sizeof(T));
    return result;
  }

  const AccessorAsset& description;

private:
  std::vector<std::byte> owned;
  std::span<const std::byte> bytes;
  std::size_t stride{};
};

}
