add_executable(LighthouseXRBase main.cpp XRImGuiInputProvider.cpp)
find_package(glfw3 CONFIG REQUIRED)
target_link_libraries(LighthouseXRBase PRIVATE glfw)
target_link_libraries(LighthouseXRBase PRIVATE Lighthouse::OpenXRBackend Lighthouse::GLFWBackend)
foreach(backend IN ITEMS OpenGL Vulkan)
    if(TARGET Lighthouse::${backend}Backend)
        target_link_libraries(LighthouseXRBase PRIVATE Lighthouse::${backend}Backend)
        target_compile_definitions(LighthouseXRBase PRIVATE LIGHTHOUSE_EXAMPLE_${backend}=1)
    endif()
endforeach()

# A dual-backend ImGui package may list the Vulkan loader as a transitive
# dependency even when only its OpenGL renderer is used.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT TARGET Lighthouse::VulkanBackend)
    target_link_options(LighthouseXRBase PRIVATE "LINKER:--as-needed")
endif()

if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)
    add_executable(LighthouseXRBaseInputTests XRImGuiInputTests.cpp XRImGuiInputProvider.cpp)
    target_link_libraries(LighthouseXRBaseInputTests PRIVATE Lighthouse::Engine glfw GTest::gtest_main)
    include(GoogleTest)
    gtest_discover_tests(LighthouseXRBaseInputTests)
endif()
