#pragma once

#include <Lighthouse/Engine/Assets/ImageData.hpp>

#include <filesystem>
#include <optional>
#include <span>

namespace Lighthouse
{
enum class TextureResizeFilter { Nearest, Linear, Cubic, Box, Lanczos };
enum class TextureColorSpace { Linear, SRGB };

struct TextureLoadOptions
{
  std::uint32_t resolutionDivisor = 1;
  std::uint32_t minResolution = 1;
  std::uint32_t maxResolution = 0;
  std::optional<UVec2> targetResolution;
  bool preserveAspectRatio = true;
  TextureResizeFilter downscaleFilter = TextureResizeFilter::Box;
  TextureResizeFilter upscaleFilter = TextureResizeFilter::Cubic;

  void Validate() const;
  UVec2 ResolveResolution(UVec2 original) const;
};

namespace Assets
{
ImageData LoadImage(const std::filesystem::path& path);
ImageData LoadImage(std::span<const std::byte> encoded);

ImageData LoadTexture(const std::filesystem::path& path, const TextureLoadOptions& options = {},
                      std::optional<TextureColorSpace> colorSpace = {});

// colorSpace supplies the interpretation of untagged color pixels while
// keeping the existing pixel format. A size change invalidates authored mips.
ImageData ResizeTexture(ImageData image, const TextureLoadOptions& options,
                        std::optional<TextureColorSpace> colorSpace = {});
} // namespace Assets
} // namespace Lighthouse
