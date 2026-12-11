#include <Lighthouse/Engine/Assets/Assets.hpp>

#include <filesystem>
#include <stdexcept>

#include <gtest/gtest.h>

namespace {
using namespace Lighthouse;

std::filesystem::path Fixture(const char* name) {
    return std::filesystem::path(__FILE__).parent_path() / "Fixtures" / name;
}

void CheckMeshes(const GLTFAsset& asset) {
    ASSERT_EQ(asset.meshes.size(), 1u);
    const auto& mesh = asset.meshes[0];
    ASSERT_EQ(mesh.primitives.size(), 2u);
    const auto& triangle = asset.primitives.at(mesh.primitives[0]);
    ASSERT_TRUE(triangle.indices);
    EXPECT_EQ(asset.accesors.at(*triangle.indices).count, 3u);
    EXPECT_EQ(asset.accesors.at(triangle.position).count, 3u);
    EXPECT_TRUE(mesh.bounds.valid);
    EXPECT_EQ(mesh.bounds.min, Vec3(0));
    EXPECT_EQ(mesh.bounds.max, Vec3(1, 1, 0));

    const auto& nonIndexed = asset.primitives.at(mesh.primitives[1]);
    EXPECT_FALSE(nonIndexed.indices);
    EXPECT_TRUE(nonIndexed.bounds.valid);
    EXPECT_EQ(nonIndexed.bounds.min, mesh.bounds.min);
    EXPECT_EQ(nonIndexed.bounds.max, mesh.bounds.max);

    EXPECT_TRUE(asset.materials.empty());
    EXPECT_TRUE(asset.images.empty());
    EXPECT_TRUE(asset.textures.empty());
    EXPECT_EQ(asset.nodes.size(), 1u);
    EXPECT_EQ(asset.scenes.size(), 1u);
    EXPECT_TRUE(asset.skins.empty());
    EXPECT_TRUE(asset.animations.empty());
    EXPECT_TRUE(asset.cameras.empty());
    EXPECT_EQ(asset.defaultScene, 0u);
}

TEST(GLTFTests, LoadsAsciiGLTFMeshes) {
    CheckMeshes(Assets::ParseGLTF(Fixture("SimpleMeshes.gltf")));
}

TEST(GLTFTests, RejectsUnsupportedPointPrimitiveInBinaryGLB) {
    EXPECT_THROW(Assets::ParseGLTF(Fixture("SimpleMeshes.glb")), std::runtime_error);
}

TEST(GLTFTests, RejectsMissingFiles) {
    EXPECT_THROW(Assets::ParseGLTF(Fixture("Missing.gltf")), std::runtime_error);

}

} // namespace
