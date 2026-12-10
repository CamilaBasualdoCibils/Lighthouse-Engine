#include <Lighthouse/Engine/Assets/Assets.hpp>

#include <stdexcept>

namespace Lighthouse::Assets {

YAML::Node LoadYAML(const std::filesystem::path& path)
{
    const auto source = LoadText(path);
    try {
        auto documents = YAML::LoadAll(source);
        if (documents.size() != 1)
            throw std::runtime_error("YAML asset '" + path.string() + "' must contain one document");
        return documents.front();
    } catch (const YAML::Exception& error) {
        throw std::runtime_error("Invalid YAML asset '" + path.string() + "': " + error.what());
    }
}

} // namespace Lighthouse::Assets
