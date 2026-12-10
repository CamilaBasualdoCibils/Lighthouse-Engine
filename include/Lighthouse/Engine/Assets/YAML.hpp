#pragma once

#include <filesystem>
#include <yaml-cpp/yaml.h>

namespace Lighthouse::Assets {

YAML::Node LoadYAML(const std::filesystem::path& path);

} // namespace Lighthouse::Assets
