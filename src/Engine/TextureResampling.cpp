#include <Lighthouse/Engine/Assets/TextureLoading.hpp>

#include <array>
#include <cmath>
#include <cstring>
#include <glm/gtc/packing.hpp>
#include <numbers>

namespace Lighthouse
{
namespace
{
std::uint32_t Longest(UVec2 size)
{
  return std::max(size.x, size.y);
}

UVec2 ScaleLongest(UVec2 size, std::uint32_t longest)
{
  const auto sourceLongest = Longest(size);
  const auto scale = [&](std::uint32_t axis)
  {
    return std::max(1u, static_cast<std::uint32_t>(
        (std::uint64_t(axis) * longest + sourceLongest / 2) / sourceLongest));
  };
  return {scale(size.x), scale(size.y)};
}
}

void TextureLoadOptions::Validate() const
{
  if (resolutionDivisor == 0)
    throw std::invalid_argument("Texture resolution divisor must be nonzero");
  if (targetResolution && (targetResolution->x == 0 || targetResolution->y == 0))
    throw std::invalid_argument("Texture target dimensions must be nonzero");
  if (minResolution == 0 || (maxResolution != 0 && minResolution > maxResolution))
    throw std::invalid_argument("Invalid texture minimum or maximum resolution");
  const auto validFilter = [](TextureResizeFilter filter)
  {
    return filter >= TextureResizeFilter::Nearest && filter <= TextureResizeFilter::Lanczos;
  };
  if (!validFilter(downscaleFilter) || !validFilter(upscaleFilter))
    throw std::invalid_argument("Unknown texture resize filter");
}

UVec2 TextureLoadOptions::ResolveResolution(UVec2 original) const
{
  Validate();
  if (original.x == 0 || original.y == 0)
    throw std::invalid_argument("Texture dimensions must be nonzero");

  UVec2 requested = targetResolution.value_or(
      UVec2(std::max(1u, original.x / resolutionDivisor), std::max(1u, original.y / resolutionDivisor)));
  if (targetResolution && preserveAspectRatio)
  {
    const bool widthLimits = std::uint64_t(requested.x) * original.y <=
                             std::uint64_t(requested.y) * original.x;
    const auto boundedAxis = widthLimits ? requested.x : requested.y;
    const auto sourceAxis = widthLimits ? original.x : original.y;
    const auto scaledLongest = (std::uint64_t(Longest(original)) * boundedAxis + sourceAxis / 2) / sourceAxis;
    requested = ScaleLongest(original, std::max(1u, static_cast<std::uint32_t>(scaledLongest)));
  }

  auto longest = std::max(minResolution, Longest(requested));
  if (maxResolution)
    longest = std::min(longest, maxResolution);
  return ScaleLongest(preserveAspectRatio ? original : requested, longest);
}

namespace Assets
{
namespace
{
struct Tap
{
  std::uint32_t offset;
  float weight;
};

double Sinc(double x)
{
  if (x == 0)
    return 1.0;
  const auto angle = std::numbers::pi * x;
  return std::sin(angle) / angle;
}

double Kernel(TextureResizeFilter filter, double x)
{
  x = std::abs(x);
  switch (filter)
  {
  case TextureResizeFilter::Linear:
    return std::max(0.0, 1.0 - x);
  case TextureResizeFilter::Cubic:
    if (x < 1.0) return ((1.5 * x - 2.5) * x) * x + 1.0;
    if (x < 2.0) return ((-0.5 * x + 2.5) * x - 4.0) * x + 2.0;
    return 0.0;
  case TextureResizeFilter::Lanczos:
    return x < 3.0 ? Sinc(x) * Sinc(x / 3.0) : 0.0;
  default:
    throw std::logic_error("Invalid convolution filter");
  }
}

std::vector<std::vector<Tap>> MakeTaps(std::uint32_t input, std::uint32_t output, TextureResizeFilter filter)
{
  const double step = double(input) / output;
  const double widening = std::max(1.0, step);
  const double radius = filter == TextureResizeFilter::Lanczos ? 3.0 :
                        filter == TextureResizeFilter::Cubic ? 2.0 : 1.0;
  std::vector<std::vector<Tap>> result(output);
  for (std::uint32_t i = 0; i < output; ++i)
  {
    auto& taps = result[i];
    const double center = (double(i) + 0.5) * step;
    if (input == output || filter == TextureResizeFilter::Nearest)
    {
      taps.push_back({static_cast<std::uint32_t>(std::min(center, double(input - 1))), 1.0f});
      continue;
    }

    const bool box = filter == TextureResizeFilter::Box;
    const double left = box ? double(i) * step : center - 0.5 - radius * widening;
    const double right = box ? (double(i) + 1) * step : center - 0.5 + radius * widening;
    double total = 0.0;
    for (auto index = static_cast<std::int64_t>(std::floor(left)); index < std::ceil(right); ++index)
    {
      const auto weight = box ? std::min(right, double(index) + 1.0) - std::max(left, double(index)) :
                                Kernel(filter, (center - 0.5 - index) / widening);
      if (weight == 0.0)
        continue;
      const auto clamped = static_cast<std::uint32_t>(std::clamp<std::int64_t>(index, 0, input - 1));
      if (!taps.empty() && taps.back().offset == clamped)
        taps.back().weight += static_cast<float>(weight);
      else
        taps.push_back({clamped, static_cast<float>(weight)});
      total += weight;
    }
    for (auto& tap : taps)
      tap.weight /= static_cast<float>(total);
  }
  return result;
}

struct PixelFormat
{
  unsigned channels, bytesPerChannel;
  bool srgb;
};

PixelFormat Describe(ImageFormat format)
{
  switch (format)
  {
  case ImageFormat::R8: return {1, 1, false};
  case ImageFormat::RG8: return {2, 1, false};
  case ImageFormat::RGB8: return {3, 1, false};
  case ImageFormat::RGBA8:
  case ImageFormat::BGRA8: return {4, 1, false};
  case ImageFormat::RGBA8Srgb:
  case ImageFormat::BGRA8Srgb: return {4, 1, true};
  case ImageFormat::R16f: return {1, 2, false};
  case ImageFormat::RG16f: return {2, 2, false};
  case ImageFormat::RGB16f: return {3, 2, false};
  case ImageFormat::RGBA16f: return {4, 2, false};
  case ImageFormat::R32f: return {1, 4, false};
  case ImageFormat::RG32f: return {2, 4, false};
  case ImageFormat::RGB32f: return {3, 4, false};
  case ImageFormat::RGBA32f: return {4, 4, false};
  default: throw std::invalid_argument("Texture resizing requires a color or data image");
  }
}

const auto& SRGBToLinear()
{
  static const auto table = []
  {
    std::array<float, 256> result;
    for (unsigned i = 0; i < result.size(); ++i)
    {
      const auto value = i / 255.0f;
      result[i] = value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
    }
    return result;
  }();
  return table;
}

float ReadChannel(const std::byte* pixel, unsigned channel, const PixelFormat& format)
{
  const auto* data = pixel + channel * format.bytesPerChannel;
  if (format.bytesPerChannel == 1)
  {
    const auto value = std::to_integer<unsigned>(*data);
    return format.srgb && channel < 3 ? SRGBToLinear()[value] : value / 255.0f;
  }
  if (format.bytesPerChannel == 2)
  {
    std::uint16_t value;
    std::memcpy(&value, data, sizeof(value));
    return glm::unpackHalf1x16(value);
  }
  float value;
  std::memcpy(&value, data, sizeof(value));
  return value;
}

void WriteChannel(float value, std::byte* pixel, unsigned channel, const PixelFormat& format)
{
  auto* data = pixel + channel * format.bytesPerChannel;
  if (format.bytesPerChannel == 1)
  {
    value = std::clamp(value, 0.0f, 1.0f);
    if (format.srgb && channel < 3)
      value = value <= 0.0031308f ? 12.92f * value : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
    *data = std::byte(static_cast<unsigned>(std::lround(value * 255.0f)));
  }
  else if (format.bytesPerChannel == 2)
  {
    const auto half = glm::packHalf1x16(value);
    std::memcpy(data, &half, sizeof(half));
  }
  else
    std::memcpy(data, &value, sizeof(value));
}

std::size_t SampleCount(UVec2 size, unsigned channels, std::size_t limit)
{
  if (size.x > limit / channels / size.y)
    throw std::length_error("Resized texture is too large");
  return std::size_t(size.x) * size.y * channels;
}
} // namespace

ImageData ResizeTexture(ImageData image, const TextureLoadOptions& options,
                        std::optional<TextureColorSpace> colorSpace)
{
  image.Validate();
  const auto original = image.GetResolution();
  const auto target = options.ResolveResolution(original);
  if (original == target)
    return image;
  if (image.GetDepth() != 1)
    throw std::invalid_argument("Texture resizing requires a 2D image");

  auto format = Describe(image.format);
  if (!format.srgb && format.bytesPerChannel == 1 && colorSpace)
    format.srgb = *colorSpace == TextureColorSpace::SRGB;
  const auto pixelBytes = format.channels * format.bytesPerChannel;
  const auto data = image.GetData();

  // Filter along the axis that produces the smaller intermediate image first.
  const bool rowsFirst = std::uint64_t(target.x) * original.y <= std::uint64_t(original.x) * target.y;
  const auto along = [rowsFirst](UVec2 size) { return rowsFirst ? size.x : size.y; };
  const auto across = [rowsFirst](UVec2 size) { return rowsFirst ? size.y : size.x; };
  const auto index = [rowsFirst](std::uint32_t a, std::uint32_t b, std::uint32_t width)
  {
    return rowsFirst ? std::size_t(b) * width + a : std::size_t(a) * width + b;
  };

  const UVec2 intermediateSize(along(target), across(original));
  const auto intermediateSamples = SampleCount(intermediateSize, format.channels, std::vector<float>().max_size());
  const auto targetBytes = SampleCount(target, pixelBytes, std::vector<std::byte>().max_size());
  const auto select = [&](std::uint32_t src, std::uint32_t dst)
  {
    return MakeTaps(src, dst, dst < src ? options.downscaleFilter : options.upscaleFilter);
  };
  const auto first = select(along(original), along(target));
  const auto second = select(across(original), across(target));

  std::vector<float> intermediate(intermediateSamples);
  const auto sample = [&](std::uint32_t a, std::uint32_t b)
  {
    return intermediate.data() + (std::size_t(b) * intermediateSize.x + a) * format.channels;
  };
  for (std::uint32_t b = 0; b < intermediateSize.y; ++b)
    for (std::uint32_t a = 0; a < intermediateSize.x; ++a)
      for (const auto& tap : first[a])
      {
        const auto* pixel = data.data() + index(tap.offset, b, original.x) * pixelBytes;
        for (unsigned channel = 0; channel < format.channels; ++channel)
          sample(a, b)[channel] += tap.weight * ReadChannel(pixel, channel, format);
      }

  std::vector<std::byte> bytes(targetBytes);
  for (std::uint32_t b = 0; b < across(target); ++b)
    for (std::uint32_t a = 0; a < along(target); ++a)
    {
      std::array<float, 4> values{};
      for (const auto& tap : second[b])
        for (unsigned channel = 0; channel < format.channels; ++channel)
          values[channel] += tap.weight * sample(a, tap.offset)[channel];
      auto* pixel = bytes.data() + index(a, b, target.x) * pixelBytes;
      for (unsigned channel = 0; channel < format.channels; ++channel)
        WriteChannel(values[channel], pixel, channel, format);
    }

  ImageData resized(target, image.format, std::move(bytes));
  resized.generateMipmaps = true;
  return resized;
}
} // namespace Assets
} // namespace Lighthouse
