#include <Lighthouse/Engine/Assets/Assets.hpp>

#include <array>
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>

namespace
{
using namespace Lighthouse;

TEST(TextureLoadingTests, ResolvesDivisorLimitsAndTargets)
{
    const UVec2 large(4096, 2048);
    const TextureLoadOptions defaults;
    const TextureLoadOptions half{.resolutionDivisor = 2};
    const TextureLoadOptions capped{.maxResolution = 1024};
    const TextureLoadOptions minimum{.minResolution = 512};
    const TextureLoadOptions quarterWithMinimum{.resolutionDivisor = 4, .minResolution = 512};
    const TextureLoadOptions explicitTarget{.resolutionDivisor = 8, .targetResolution = UVec2(1024, 512)};
    EXPECT_EQ(defaults.ResolveResolution(large), large);
    EXPECT_EQ(half.ResolveResolution(large), UVec2(2048, 1024));
    EXPECT_EQ(capped.ResolveResolution(large), UVec2(1024, 512));
    EXPECT_EQ(minimum.ResolveResolution({128, 64}), UVec2(512, 256));
    EXPECT_EQ(quarterWithMinimum.ResolveResolution({1024, 1024}), UVec2(512));
    EXPECT_EQ(explicitTarget.ResolveResolution(large), UVec2(1024, 512));

    TextureLoadOptions square{.targetResolution = UVec2(100, 100)};
    EXPECT_EQ(square.ResolveResolution({200, 100}), UVec2(100, 50));
    EXPECT_EQ(square.ResolveResolution({100, 200}), UVec2(50, 100));
    square.preserveAspectRatio = false;
    EXPECT_EQ(square.ResolveResolution({200, 100}), UVec2(100));
    EXPECT_EQ(half.ResolveResolution({1, 17}), UVec2(1, 8));
}

TEST(TextureLoadingTests, RejectsInvalidOptionsBeforeFileIO)
{
    const TextureLoadOptions zeroDivisor{.resolutionDivisor = 0, .targetResolution = UVec2(32)};
    const TextureLoadOptions zeroTarget{.targetResolution = UVec2(32, 0)};
    const TextureLoadOptions zeroMinimum{.minResolution = 0};
    const TextureLoadOptions inverted{.minResolution = 64, .maxResolution = 32};
    for (const auto& options : {zeroDivisor, zeroTarget, zeroMinimum, inverted})
    {
        EXPECT_THROW(Assets::LoadTexture("missing.png", options), std::invalid_argument);
        EXPECT_THROW(Assets::ParseGLTF("missing.gltf", {.textureOptions = options}), std::invalid_argument);
    }
}

TEST(TextureLoadingTests, FiltersByAxisAndPreservesChannels)
{
    const ImageData image({7, 1}, ImageFormat::R8,
                          {std::byte{25}, std::byte{200}, std::byte{15}, std::byte{255},
                           std::byte{64}, std::byte{31}, std::byte{150}});
    const std::array filters{TextureResizeFilter::Nearest, TextureResizeFilter::Linear, TextureResizeFilter::Cubic,
                             TextureResizeFilter::Box, TextureResizeFilter::Lanczos};
    std::vector<std::vector<std::byte>> outputs;
    for (const auto filter : filters)
    {
        TextureLoadOptions options{.targetResolution = UVec2(4, 1), .downscaleFilter = filter};
        const auto resized = Assets::ResizeTexture(image, options);
        EXPECT_EQ(resized.GetResolution(), UVec2(4, 1));
        EXPECT_EQ(resized.GetFormat(), ImageFormat::R8);
        EXPECT_EQ(resized.GetData().size(), 4u);
        for (const auto& previous : outputs)
            EXPECT_NE(resized.mips.front().data, previous);
        outputs.push_back(resized.mips.front().data);
    }

    const ImageData small({2, 1}, ImageFormat::R8, {std::byte{0}, std::byte{255}});
    TextureLoadOptions options{.targetResolution = UVec2(4, 1), .preserveAspectRatio = false,
                               .upscaleFilter = TextureResizeFilter::Nearest};
    const auto nearest = Assets::ResizeTexture(small, options);
    EXPECT_EQ(nearest.GetData()[1], std::byte{0});
    options.upscaleFilter = TextureResizeFilter::Linear;
    const auto linear = Assets::ResizeTexture(small, options);
    EXPECT_EQ(linear.GetData()[1], std::byte{64});
}

TEST(TextureLoadingTests, FiltersSRGBInLinearLightAndRebuildsMips)
{
    const ImageData image(ImageFormat::BGRA8Srgb,
        {{2, 1, 1, {std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0},
                    std::byte{255}, std::byte{255}, std::byte{255}, std::byte{255}}},
         {1, 1, 1, {std::byte{40}, std::byte{50}, std::byte{60}, std::byte{70}}}});
    const auto unchanged = Assets::ResizeTexture(image, {});
    EXPECT_EQ(unchanged.GetMipCount(), 2u);
    EXPECT_FALSE(unchanged.generateMipmaps);
    EXPECT_EQ(unchanged.GetData(1)[0], std::byte{40});

    const auto smaller = Assets::ResizeTexture(image, {.resolutionDivisor = 2});
    EXPECT_EQ(smaller.GetFormat(), ImageFormat::BGRA8Srgb);
    EXPECT_EQ(smaller.GetData()[0], std::byte{188});
    EXPECT_EQ(smaller.GetData()[3], std::byte{128});
    const auto larger = Assets::ResizeTexture(image, {.minResolution = 8});
    EXPECT_EQ(larger.GetMipCount(), 1u);
    EXPECT_EQ(larger.GetRequiredMipCount(), 4u);
    EXPECT_TRUE(larger.generateMipmaps);
}

class TextureFileTest : public testing::Test
{
protected:
    std::filesystem::path directory = std::filesystem::temp_directory_path() /
        ("lighthouse-texture-loading-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    void SetUp() override { std::filesystem::create_directory(directory); }
    void TearDown() override
    {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    }
};

TEST_F(TextureFileTest, LoadsStandaloneImageAndDirectGLTFTextures)
{
    constexpr unsigned char png[] = {
        137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,4,0,0,0,2,8,6,0,0,0,127,168,125,99,
        0,0,0,21,73,68,65,84,120,156,99,96,96,96,96,248,255,255,255,127,100,26,69,0,0,239,50,15,241,
        21,113,254,20,0,0,0,0,73,69,78,68,174,66,96,130};
    const auto imagePath = directory / "color.png";
    const auto gltfPath = directory / "scene.gltf";
    std::ofstream(gltfPath) << R"({
        "asset":{"version":"2.0"},
        "images":[{"uri":"color.png"},
                  {"uri":"data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAQAAAACCAYAAAB/qH1jAAAAFUlEQVR4nGNgYGBg+P///39kGkUAAO8yD/EVcf4UAAAAAElFTkSuQmCC"}],
        "textures":[{"source":0},{"source":1}],
        "materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0}},"normalTexture":{"index":1}}]
    })";
    const auto original = Assets::ParseGLTF(gltfPath);
    const auto scaled = Assets::ParseGLTF(gltfPath, {.textureOptions = TextureLoadOptions{.resolutionDivisor = 2}});
    // The external file appears after both glTF parses.
    std::ofstream(imagePath, std::ios::binary).write(reinterpret_cast<const char*>(png), sizeof(png));

    const auto standalone = Assets::LoadTexture(imagePath, {.resolutionDivisor = 2});
    EXPECT_EQ(standalone.GetResolution(), UVec2(2, 1));
    EXPECT_EQ(standalone.GetData()[0], std::byte{128});
    EXPECT_EQ(Assets::LoadGLTFTexture(original, 0).GetResolution(), UVec2(4, 2));
    EXPECT_EQ(Assets::LoadGLTFTexture(original, 1).GetResolution(), UVec2(4, 2));
    const auto color = Assets::LoadGLTFTexture(scaled, 0);
    const auto data = Assets::LoadGLTFTexture(scaled, 1);
    EXPECT_EQ(color.GetResolution(), UVec2(2, 1));
    EXPECT_EQ(data.GetResolution(), UVec2(2, 1));
    EXPECT_EQ(color.GetData()[0], std::byte{188});
    EXPECT_EQ(color.GetData()[3], std::byte{128});
    EXPECT_EQ(data.GetData()[0], std::byte{128});
}
} // namespace
