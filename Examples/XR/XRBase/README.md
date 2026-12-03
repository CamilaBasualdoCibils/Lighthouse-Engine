# Lighthouse XRBase

XRBase opens an OpenXR session and draws an ImGui capabilities panel into each
projection view. It uses the active OpenXR runtime selected by the system loader.

Enable `LIGHTHOUSE_BUILD_EXAMPLES`, `LIGHTHOUSE_BUILD_OPENXR_BACKEND`, and
`LIGHTHOUSE_IMGUI` in your Lighthouse build. Build the `LighthouseXRBase`
target, then run `Examples/XR/XRBase/LighthouseXRBase vulkan` or
`Examples/XR/XRBase/LighthouseXRBase opengl` from the build directory.

For an OpenGL-only build, enable `LIGHTHOUSE_BUILD_OPENGL_BACKEND` and disable
`LIGHTHOUSE_BUILD_VULKAN_BACKEND`. The OpenGL mode uses native desktop OpenGL
and EGL and requires an OpenXR runtime that exposes both
`XR_KHR_opengl_enable` and `XR_MNDX_egl_enable`. Press Ctrl+C in the terminal
to close the sample.

The example renders one ImGui panel to a graph texture and composites it into
the desktop window and the headset. Use the desktop mouse and keyboard to
interact with the panel. The window requests presentation with vsync disabled.
Add `--desktop` to run the same panel and input mapping without an XR session.
