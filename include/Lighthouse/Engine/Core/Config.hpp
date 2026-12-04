#pragma once

#include <string>
#include <Lighthouse/Engine/IO/IOSystem.hpp>
#include <Lighthouse/Engine/Input/InputSystem.hpp>

#include <Lighthouse/Engine/Graphics/GraphicsBackend.hpp>
#include <Lighthouse/Engine/Core/Types.hpp>

namespace Lighthouse {

struct Config {
    std::string name;
    GraphicsConfig graphics;
    IOConfig io;
    Resolution resolution{};
    bool vsync{true};
    template <typename BackendType>
    void AddIOBackend() { io.AddBackend<BackendType>(); }

    template <typename BackendType>
    void AddRenderBackend() { graphics.AddBackend<BackendType>(); }
};

} // namespace Lighthouse
