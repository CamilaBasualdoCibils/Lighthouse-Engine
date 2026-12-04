#include <Lighthouse/Engine/Core/EngineRuntime.hpp>
#include <Lighthouse/Backends/IO/GLFW/GLFWBackend.hpp>
#include <gtest/gtest.h>
#include <cstdlib>
using namespace Lighthouse;
namespace {
class TestBackend : public IInputBackend {
public:
    inline static int starts{}, stops{};
    inline static bool fail{};
    std::string_view Name() const noexcept override { return "test"; }
    bool Initialize(WindowManager&, std::string&) override { ++starts; return !fail; }
    void Shutdown() noexcept override { ++stops; }
    std::vector<InputDeviceInfo> Enumerate(InputDeviceType) override { return {}; }
    std::shared_ptr<IInputDevice> OpenDevice(InputDeviceID, WindowHandle) override { return {}; }
};
}
TEST(IOSystem, RegistrationRetrievalAndShutdown) {
    TestBackend::starts = TestBackend::stops = 0; TestBackend::fail = false;
    Config config;
    config.AddIOBackend<TestBackend>(); config.AddIOBackend<TestBackend>();
    EngineRuntime runtime;
    ASSERT_TRUE(runtime.Initialize(config));
    EXPECT_EQ(runtime.GetIOSystem().GetBackend<TestBackend>().Name(), "test");
    EXPECT_THROW(runtime.GetIOSystem().GetBackend<GLFWBackend>(), std::out_of_range);
    EXPECT_EQ(TestBackend::starts, 1);
    runtime.Shutdown(); runtime.Shutdown();
    EXPECT_EQ(TestBackend::stops, 1);
    EXPECT_THROW(runtime.GetIOSystem().GetBackend<TestBackend>(), std::out_of_range);
}
TEST(IOSystem, FailedInitializationCleansUp) {
    TestBackend::starts = TestBackend::stops = 0; TestBackend::fail = true;
    Config config; config.AddIOBackend<TestBackend>();
    EngineRuntime runtime;
    EXPECT_FALSE(runtime.Initialize(config));
    EXPECT_EQ(TestBackend::stops, 1);
    EXPECT_THROW(runtime.GetIOSystem().GetBackend<TestBackend>(), std::out_of_range);
    TestBackend::fail = false;
}
TEST(GLFWInput, OwnershipWindowAndLifetime) {
    if (!std::getenv("DISPLAY") && !std::getenv("WAYLAND_DISPLAY")) GTEST_SKIP() << "Native display required";
    WindowManager windows;
    GLFWBackend first, second;
    std::string diagnostic;
    if (!first.Initialize(windows, diagnostic)) GTEST_SKIP() << diagnostic;
    ASSERT_TRUE(second.Initialize(windows, diagnostic)) << diagnostic;
    const auto keyboards = first.EnumerateKeyboards();
    ASSERT_EQ(keyboards.size(), 1u);
    EXPECT_EQ(first.EnumerateKeyboards()[0].id, keyboards[0].id);
    EXPECT_THROW(second.OpenDevice(keyboards[0].id), std::invalid_argument);
    EXPECT_THROW(first.OpenDevice(keyboards[0].id), std::invalid_argument);
    auto window = windows.CreateWindow({.visible = false});
    auto keyboard = first.OpenDevice(keyboards[0].id, window);
    auto mouse = first.OpenDevice(first.EnumerateMice()[0].id, window);
    EXPECT_TRUE(keyboard->ReadState().connected);
    EXPECT_TRUE(mouse->ReadState().connected);
    windows.DestroyWindow(window);
    EXPECT_FALSE(keyboard->ReadState().connected);
    first.Shutdown();
    EXPECT_FALSE(mouse->ReadState().connected);
    ASSERT_TRUE(first.Initialize(windows, diagnostic));
    EXPECT_THROW(first.OpenDevice(keyboards[0].id), std::invalid_argument);
}

#include <cmath>

namespace {
class ActionDevice : public IInputDevice {
public:
    InputDeviceInfo info;
    InputDeviceState state{true, std::vector<bool>(256), {0.f}};
    mutable int reads{};
    const InputDeviceInfo& Info() const noexcept override { return info; }
    InputDeviceState ReadState() const override { ++reads; return state; }
    void Close() noexcept override { state.connected = false; }
};
}
TEST(InputActions, MixedDevicesTransitionsAndSnapshot) {
    InputSystem input;
    auto set = input.CreateActionSet("Gameplay");
    auto action = set->AddAction("Attack", InputActionType::Button);
    auto first = std::make_shared<ActionDevice>(), second = std::make_shared<ActionDevice>();
    first->info.id = {1, 1}; second->info.id = {2, 1};
    action->Bind(first, InputControl::Button(MouseButton::Left));
    action->Bind(second, InputControl::Button(MouseButton::Left));
    auto other = set->AddAction("Other", InputActionType::Button);
    other->Bind(first, InputControl::Button(MouseButton::Left));
    int pressed = 0, released = 0;
    action->OnPressed([&] { ++pressed; EXPECT_TRUE(other->IsPressed()); });
    action->OnReleased([&] { ++released; });
    set->SetEnabled(true);
    first->state.buttons[0] = true;
    input.Update();
    EXPECT_EQ(first->reads, 1); EXPECT_EQ(pressed, 1);
    second->state.buttons[0] = true;
    input.Update();
    first->state.buttons[0] = false;
    input.Update();
    EXPECT_EQ(released, 0);
    second->state.connected = false;
    input.Update();
    EXPECT_EQ(released, 1);
    first->state.buttons[0] = true;
    input.Update();
    set->SetEnabled(false);
    input.Update();
    EXPECT_FALSE(action->IsPressed()); EXPECT_EQ(released, 2);
    EXPECT_THROW(action->Bind(nullptr, InputControl::Button(MouseButton::Left)), std::invalid_argument);
}
TEST(InputActions, CompositeAxesAndCallbackMutation) {
    InputSystem input;
    auto set = input.CreateActionSet("Gameplay");
    auto move = set->AddAction("Move", InputActionType::Axis2D);
    auto device = std::make_shared<ActionDevice>();
    move->BindComposite2D(device, Key::A, Key::D, Key::S, Key::W);
    auto axis = set->AddAction("Axis", InputActionType::Axis1D);
    axis->Bind(device, InputControl::Axis(GamepadAxis::LeftX));
    axis->Bind(device, InputControl::RawButton(999));
    int changes = 0;
    move->OnChanged([&](glm::vec2) { ++changes; input.RemoveActionSet(set); });
    set->SetEnabled(true);
    device->state.buttons[7] = device->state.buttons[26] = true;
    device->state.axes[0] = 0.75f;
    input.Update();
    EXPECT_NEAR(move->GetAxis2D().x, std::sqrt(0.5f), 0.0001f);
    EXPECT_NEAR(move->GetAxis2D().y, std::sqrt(0.5f), 0.0001f);
    EXPECT_FLOAT_EQ(axis->GetAxis1D(), 0.75f);
    EXPECT_EQ(changes, 1);
    input.Update(); EXPECT_EQ(device->reads, 1);
    auto opposite = input.CreateActionSet("Opposite");
    auto cancel = opposite->AddAction("Move", InputActionType::Axis2D);
    cancel->BindComposite2D(device, Key::A, Key::D, Key::S, Key::W);
    opposite->SetEnabled(true);
    device->state.buttons[4] = device->state.buttons[22] = true;
    input.Update();
    EXPECT_EQ(cancel->GetAxis2D(), glm::vec2(0));
}

TEST(InputActions, MouseDeltaBaselineDisableAndDisconnect) {
    InputSystem input;
    auto set = input.CreateActionSet("Look");
    auto look = set->AddAction("Look", InputActionType::Delta2D);
    auto mouse = std::make_shared<ActionDevice>();
    mouse->state.cursorX = 100; mouse->state.cursorY = 200;
    look->Bind(mouse, InputControl::Delta(MouseAxis::X), {1, 0});
    look->Bind(mouse, InputControl::Delta(MouseAxis::Y), {0, 1});
    set->SetEnabled(true);
    input.Update(); EXPECT_EQ(look->GetAxis2D(), glm::vec2(0));
    mouse->state.cursorX += 40; mouse->state.cursorY -= 20;
    input.Update(); EXPECT_EQ(look->GetAxis2D(), glm::vec2(40, -20));
    EXPECT_EQ(mouse->reads, 2);
    input.Update(); EXPECT_EQ(look->GetAxis2D(), glm::vec2(0));
    set->SetEnabled(false); input.Update();
    mouse->state.cursorX = 1000;
    set->SetEnabled(true); input.Update();
    EXPECT_EQ(look->GetAxis2D(), glm::vec2(0));
    mouse->state.connected = false; input.Update();
    mouse->state.connected = true; mouse->state.cursorX = -1000; input.Update();
    EXPECT_EQ(look->GetAxis2D(), glm::vec2(0));
    mouse->state.cursorX += 12; input.Update();
    EXPECT_EQ(look->GetAxis2D(), glm::vec2(12, 0));
}
TEST(InputTypes, NamedControlsUsePortableMappings) {
    EXPECT_EQ(InputControl::Button(Key::W).index, 26u);
    EXPECT_EQ(InputControl::Button(Key::Space).index, 44u);
    EXPECT_EQ(InputControl::Button(Key::LeftShift).index, 225u);
    EXPECT_EQ(InputControl::Button(MouseButton::Right).index, 1u);
    EXPECT_EQ(InputControl::Button(GamepadButton::DpadLeft).index, 14u);
    EXPECT_EQ(InputControl::Axis(GamepadAxis::RightY).index, 3u);
}
TEST(WindowCursor, ModesAndInvalidHandles) {
    WindowManager windows;
    EXPECT_THROW(windows.SetCursorMode({}, CursorMode::Captured), std::invalid_argument);
    WindowHandle handle;
    try { handle = windows.CreateWindow({.visible = false}); }
    catch (const std::runtime_error& error) { GTEST_SKIP() << error.what(); }
    EXPECT_NO_THROW(windows.SetCursorMode(handle, CursorMode::Captured));
    EXPECT_NO_THROW(windows.SetCursorMode(handle, CursorMode::Hidden));
    EXPECT_NO_THROW(windows.SetCursorMode(handle, CursorMode::Normal));
    windows.DestroyWindow(handle);
    EXPECT_THROW(windows.SetCursorMode(handle, CursorMode::Normal), std::invalid_argument);
}

#include <Lighthouse/Engine/XR/IXRSession.hpp>
TEST(InputActions, NativeSpatialValuesModifiersAndNotifications) {
    InputSystem input;
    auto set = input.CreateActionSet("Spatial"); set->SetEnabled(true);
    auto device = std::make_shared<ActionDevice>();
    auto move = set->AddAction("Move3D", InputActionType::Axis3D);
    auto rotation = set->AddAction("Rotation", InputActionType::Orientation);
    auto poseAction = set->AddAction("Grip", InputActionType::Pose);
    auto stick = set->AddAction("Stick", InputActionType::Axis2D);
    move->Bind(device, InputControl::Axis3D(0)); rotation->Bind(device, InputControl::Orientation(0));
    poseAction->Bind(device, InputControl::Pose(0)); stick->Bind(device, InputControl::Axis2D(0));
    move->AddModifier<glm::vec3>([](const glm::vec3& v) { return v * 2.f; });
    poseAction->AddModifier<InputPose>([](const InputPose& p) { auto result=p; result.position.x+=1; return result; });
    InputPose pose; pose.position = {1, 2, 3}; pose.orientation = glm::angleAxis(.5f, glm::vec3(0,1,0));
    pose.linearVelocity = {4, 5, 6}; pose.angularVelocity = {7, 8, 9};
    pose.positionValid = pose.orientationValid = pose.linearVelocityValid = pose.angularVelocityValid = true;
    pose.positionTracked = pose.orientationTracked = true; pose.timestamp=1234; pose.space={11,22};
    device->state.values = {{InputControl::Axis3D(0), glm::vec3(2,3,4)}, {InputControl::Orientation(0), pose.orientation},
        {InputControl::Pose(0), pose}, {InputControl::Axis2D(0), glm::vec2(.3f,.4f)}};
    int changes=0;
    poseAction->OnValueChanged([&](const InputValue& v) { ++changes; EXPECT_TRUE(std::holds_alternative<InputPose>(v)); });
    input.Update();
    EXPECT_EQ(move->GetAxis3D(), glm::vec3(4,6,8)); EXPECT_EQ(rotation->GetOrientation(), pose.orientation);
    EXPECT_EQ(stick->GetAxis2D(), glm::vec2(.3f,.4f));
    auto expected=pose; expected.position.x+=1; EXPECT_EQ(poseAction->GetPose(), expected);
    EXPECT_EQ(changes, 1); input.Update(); EXPECT_EQ(changes, 1);
    // Validity-only changes must emit events even when position is unchanged.
    std::get<InputPose>(device->state.values[2].value).positionTracked=false;
    input.Update(); EXPECT_EQ(changes, 2); EXPECT_FALSE(poseAction->GetPose().positionTracked);
    set->SetEnabled(false); input.Update(); EXPECT_EQ(poseAction->GetPose(), InputPose{});
    EXPECT_EQ(rotation->GetOrientation(), glm::quat(1,0,0,0)); EXPECT_EQ(move->GetAxis3D(), glm::vec3(0));
    EXPECT_EQ(changes, 3);
}
TEST(InputActions, RejectsIncompatibleTypesAndReservedSkeleton) {
    auto device = std::make_shared<ActionDevice>();
    InputAction pose("Pose", InputActionType::Pose);
    EXPECT_THROW(pose.Bind(device, InputControl::Button(Key::Space)), std::invalid_argument);
    EXPECT_THROW(pose.Bind(device, InputControl::Axis2D(0)), std::invalid_argument);
    EXPECT_THROW(pose.AddModifier<float>([](const float& f) { return f; }), std::invalid_argument);
    EXPECT_THROW(InputAction("Skeleton", InputActionType::Skeleton), std::invalid_argument);
    EXPECT_THROW(pose.GetAxis2D(), std::bad_variant_access);
}
TEST(InputActions, SpatialFallbackInactiveDisconnectAndMalformedSamples) {
    InputSystem input; auto set=input.CreateActionSet("Spatial"); set->SetEnabled(true);
    auto a=std::make_shared<ActionDevice>(), b=std::make_shared<ActionDevice>();
    auto pose=set->AddAction("Pose", InputActionType::Pose); pose->Bind(a, InputControl::Pose(0)); pose->Bind(b, InputControl::Pose(0));
    InputPose p; p.positionValid=true; p.position={4,5,6};
    a->state.values={{InputControl::Pose(0), p, false}}; b->state.values={{InputControl::Pose(0), p}};
    input.Update(); EXPECT_EQ(pose->GetPose(), p);
    b->state.connected=false; input.Update(); EXPECT_FALSE(pose->GetPose().positionValid);
    a->state.values[0].active=true;
    std::get<InputPose>(a->state.values[0].value).position.x=std::numeric_limits<float>::quiet_NaN();
    input.Update(); EXPECT_FALSE(pose->GetPose().positionValid);
    a->state.values[0].value=glm::vec3(1); input.Update(); EXPECT_FALSE(pose->GetPose().positionValid);
}
TEST(XRProjection, RawPoseViewAndClipConventions) {
    XRProjection projection;
    projection.pose.position={2,3,4}; projection.pose.orientation=glm::angleAxis(.4f,glm::vec3(0,1,0));
    projection.angleLeft=-.7f; projection.angleRight=.8f; projection.angleUp=.9f; projection.angleDown=-.6f;
    const auto world=glm::translate(glm::mat4(1),projection.pose.position)*glm::mat4_cast(projection.pose.orientation);
    const auto identity=projection.GetViewMatrix()*world;
    for(int c=0;c<4;++c) for(int r=0;r<4;++r) EXPECT_NEAR(identity[c][r],c==r?1.f:0.f,1e-5f);
    for(auto depth : {XRClipDepth::ZeroToOne,XRClipDepth::MinusOneToOne}) {
        const auto m=projection.GetProjectionMatrix(.1f,100.f,depth);
        auto nearPoint=m*glm::vec4(0,0,-.1f,1), farPoint=m*glm::vec4(0,0,-100.f,1);
        EXPECT_NEAR(nearPoint.z/nearPoint.w,depth==XRClipDepth::ZeroToOne?0.f:-1.f,1e-5f);
        EXPECT_NEAR(farPoint.z/farPoint.w,1.f,1e-5f);
        auto left=m*glm::vec4(std::tan(projection.angleLeft),0,-1,1);
        auto right=m*glm::vec4(std::tan(projection.angleRight),0,-1,1);
        EXPECT_NEAR(left.x/left.w,-1.f,1e-5f); EXPECT_NEAR(right.x/right.w,1.f,1e-5f);
        const auto flipped=projection.GetProjectionMatrix(.1f,100.f,depth,true);
        EXPECT_FLOAT_EQ(flipped[1][1],-m[1][1]); EXPECT_FLOAT_EQ(flipped[2][1],-m[2][1]);
    }
    EXPECT_THROW(projection.GetProjectionMatrix(0,100),std::invalid_argument);
}

TEST(InputActions, OrientationPresenceChangesWithoutInventedRotation) {
    InputSystem input; auto set=input.CreateActionSet("Orientation"); set->SetEnabled(true);
    auto device=std::make_shared<ActionDevice>();
    auto action=set->AddAction("Orientation",InputActionType::Orientation);
    action->Bind(device,InputControl::Orientation(0));
    device->state.values={{InputControl::Orientation(0),glm::quat(1,0,0,0)}};
    int changed=0; action->OnValueChanged([&](const InputValue&) { ++changed; });
    input.Update(); EXPECT_TRUE(action->IsActive()); EXPECT_EQ(changed,1);
    device->state.values[0].active=false;
    input.Update(); EXPECT_FALSE(action->IsActive()); EXPECT_EQ(changed,2);
    EXPECT_EQ(action->GetOrientation(),glm::quat(1,0,0,0));
}
TEST(IOSystem, GlobalCapabilitiesAndOpenedDeviceClose) {
    Config config; config.AddIOBackend<GLFWBackend>(); EngineRuntime runtime;
    if (!runtime.Initialize(config)) GTEST_SKIP() << "Native display required";
    auto& io=runtime.GetIOSystem(); auto inputs=io.EnumerateInputDevices();
    ASSERT_FALSE(inputs.empty()); EXPECT_FALSE(inputs.front().controls.empty());
    EXPECT_TRUE(io.EnumerateAudioDevices().empty());
    for (const auto& display : io.EnumerateDisplays()) {
        auto opened=io.OpenDevice(display.id); EXPECT_TRUE(opened->IsConnected());
        EXPECT_EQ(std::dynamic_pointer_cast<IInputDevice>(opened),nullptr);
        opened->Close(); EXPECT_FALSE(opened->IsConnected());
    }
    const auto window=io.GetWindowManager().CreateWindow({.visible=false});
    auto keyboard=io.OpenDevice(inputs.front().id,window);
    auto input=std::dynamic_pointer_cast<IInputDevice>(keyboard); ASSERT_NE(input,nullptr);
    EXPECT_TRUE(input->ReadState().connected); keyboard->Close(); EXPECT_FALSE(input->ReadState().connected);
}

TEST(InputActions, ActivationPreservesLegacyTransitionSemantics) {
    InputSystem input; auto set=input.CreateActionSet("Legacy"); set->SetEnabled(true);
    auto device=std::make_shared<ActionDevice>();
    auto move=set->AddAction("Move",InputActionType::Axis2D);
    auto button=set->AddAction("Button",InputActionType::Button);
    move->Bind(device,InputControl::RawButton(0)); button->Bind(device,InputControl::RawButton(0));
    int changes=0,presses=0,releases=0;
    move->OnChanged([&](glm::vec2) { ++changes; });
    button->OnPressed([&] { ++presses; }); button->OnReleased([&] { ++releases; });
    input.Update(); EXPECT_TRUE(move->IsActive()); EXPECT_EQ(changes,0); EXPECT_EQ(presses,0);
    device->state.connected=false; input.Update();
    EXPECT_EQ(changes,0); EXPECT_EQ(releases,0);
}
