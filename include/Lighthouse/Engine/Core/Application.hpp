#pragma once

#include <memory>
#include <string>
#include <type_traits>
#include <chrono>
#include <exception>
#include <iostream>

#include <Lighthouse/Engine/Core/Profiling.hpp>
#include <Lighthouse/Engine/Core/Config.hpp>
#include <Lighthouse/Engine/Core/EngineRuntime.hpp>

namespace Lighthouse {

class IApplication {
public:
    IApplication();
    virtual ~IApplication();

    virtual void OnStart() = 0;
    virtual void OnUpdate(float deltaTime) = 0;

    virtual bool ShouldClose() const;

#ifdef LIGHTHOUSE_IMGUI
    ToolBox& GetToolBox() { return GetRuntime().GetToolBox(); }
#endif
    IOSystem& GetIOSystem() { return GetRuntime().GetIOSystem(); }
    InputSystem& GetInputSystem() { return GetRuntime().GetInputSystem(); }

protected:
    
    EngineRuntime& GetRuntime();
    WindowManager& GetWindowManager();
    RenderGraphComposer& GetRenderer();
    IGraphicsBackend* GetGraphicsBackend();
    const Config& GetConfig() const;

private:
    struct Storage;
    std::shared_ptr<Storage> m_storage;

    void AttachRuntime(EngineRuntime& runtime, const Config& config);
    template <typename ApplicationType>
    friend int Run(const Config& config);
};

template <typename ApplicationType>
int Run(const Config& config) {
    static_assert(std::is_base_of_v<IApplication, ApplicationType>,
                  "Run<T> requires T to derive from Lighthouse::IApplication");

    EngineRuntime runtime;
    if (!runtime.Initialize(config)) return 1;

    int result = 0;
    try {
        {
            ApplicationType application;
            application.AttachRuntime(runtime, config);
            {
                LIGHTHOUSE_PROFILE_SCOPE("Application::OnStart");
                application.OnStart();
            }

            using Clock = std::chrono::steady_clock;
            auto previousFrame = Clock::now();
            while (!application.ShouldClose()) {
                {
                    LIGHTHOUSE_PROFILE_SCOPE("Frame");
                    {
                        LIGHTHOUSE_PROFILE_SCOPE("WindowManager::PollEvents");
                        runtime.GetWindowManager().PollEvents();
                        runtime.GetInputSystem().Update();
                    }
                    const auto now = Clock::now();
                    const auto deltaTime = std::chrono::duration<float>(now - previousFrame).count();
                    previousFrame = now;
                    {
                        LIGHTHOUSE_PROFILE_SCOPE("Application::OnUpdate");
                        application.OnUpdate(deltaTime);
                    }
                }
                LIGHTHOUSE_PROFILE_FRAME();
            }
        }
    } catch (const std::exception& error) {
        std::cerr << "Lighthouse application failed: " << error.what() << '\n';
        result = 1;
    } catch (...) {
        std::cerr << "Lighthouse application failed with an unknown exception.\n";
        result = 1;
    }

    runtime.Shutdown();
    return result;
}

} // namespace Lighthouse
