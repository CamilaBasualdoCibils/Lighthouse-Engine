#pragma once
#include <cstddef>
#include <cstdint>
#include <variant>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <boost/mp11/list.hpp>
#include <boost/describe/enum.hpp>
namespace Lighthouse {
// Timestamp units are nanoseconds in the producing backend's monotonic clock domain.
// Space IDs are opaque and unique for the lifetime of the reference space.
struct TrackingSpaceID {
    std::uint64_t backend{}, space{};
    bool operator==(const TrackingSpaceID&) const = default;
};
struct InputPose {
    glm::vec3 position{};
    glm::quat orientation{1, 0, 0, 0};
    glm::vec3 linearVelocity{}, angularVelocity{};
    bool positionValid{}, orientationValid{};
    bool linearVelocityValid{}, angularVelocityValid{};
    bool positionTracked{}, orientationTracked{};
    std::int64_t timestamp{};
    TrackingSpaceID space;
    bool operator==(const InputPose&) const = default;
};
enum class InputActionType { Button, Axis1D, Axis2D, Delta2D, Axis3D, Orientation, Pose, Skeleton };
using InputValue = std::variant<bool, float, glm::vec2, glm::vec3, glm::quat, InputPose>;
enum class XRControl : std::size_t {
    HeadPose, GripPose, AimPose, Trigger, Squeeze, Thumbstick, ThumbstickClick,
    PrimaryButton, SecondaryButton, Menu, LinearVelocity, AngularVelocity
};
struct InputControl {
    enum class Kind { Button, Axis, Axis2D, Axis3D, Orientation, Pose, Skeleton, CursorDelta };
    Kind kind;
    std::size_t index;
    bool operator==(const InputControl&) const = default;
    template<class T> static InputControl Button(T id) { return {Kind::Button, static_cast<std::size_t>(id)}; }
    template<class T> static InputControl Axis(T id) { return {Kind::Axis, static_cast<std::size_t>(id)}; }
    template<class T> static InputControl Axis2D(T id) { return {Kind::Axis2D, static_cast<std::size_t>(id)}; }
    template<class T> static InputControl Axis3D(T id) { return {Kind::Axis3D, static_cast<std::size_t>(id)}; }
    template<class T> static InputControl Orientation(T id) { return {Kind::Orientation, static_cast<std::size_t>(id)}; }
    template<class T> static InputControl Pose(T id) { return {Kind::Pose, static_cast<std::size_t>(id)}; }
    static InputControl RawButton(std::size_t id) { return Button(id); }
    static InputControl RawAxis(std::size_t id) { return Axis(id); }
    template<class T> static InputControl Delta(T id) { return {Kind::CursorDelta, static_cast<std::size_t>(id)}; }
    // Skeleton is reserved; no value, control factory or action implementation yet.
};
// USB HID keyboard usages, independent of the window/input backend.
enum class Key : std::size_t {
    A=4, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Digit1=30, Digit2, Digit3, Digit4, Digit5, Digit6, Digit7, Digit8, Digit9, Digit0,
    Enter=40, Escape, Backspace, Tab, Space, Minus, Equal, LeftBracket, RightBracket,
    Backslash, NonUSHash, Semicolon, Apostrophe, GraveAccent, Comma, Period, Slash, CapsLock,
    F1=58, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    PrintScreen=70, ScrollLock, Pause, Insert, Home, PageUp, Delete, End, PageDown,
    Right, Left, Down, Up, NumLock, KeypadDivide, KeypadMultiply, KeypadSubtract,
    KeypadAdd, KeypadEnter, Keypad1, Keypad2, Keypad3, Keypad4, Keypad5, Keypad6,
    Keypad7, Keypad8, Keypad9, Keypad0, KeypadDecimal,
    Menu=101, KeypadEqual=103, F13=104, F14, F15, F16, F17, F18, F19, F20, F21, F22, F23, F24,
    LeftControl=224, LeftShift, LeftAlt, LeftSuper, RightControl, RightShift, RightAlt, RightSuper
};
enum class MouseButton : std::size_t { Left, Right, Middle, Button4, Button5, Button6, Button7, Button8 };
// Standard mapped gamepad order. Unmapped devices retain backend-specific indices.
enum class GamepadButton : std::size_t {
    A, B, X, Y, LeftBumper, RightBumper, Back, Start, Guide, LeftThumb, RightThumb,
    DpadUp, DpadRight, DpadDown, DpadLeft
};
enum class GamepadAxis : std::size_t { LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger };
enum class MouseAxis : std::size_t { X, Y };
// Boost.Describe accepts at most 52 enumerators per macro invocation.
namespace KeyDescription0 {
using Key = Lighthouse::Key;
BOOST_DESCRIBE_ENUM(Key, A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z, Digit1, Digit2, Digit3, Digit4, Digit5, Digit6, Digit7, Digit8, Digit9, Digit0, Enter, Escape, Backspace, Tab, Space, Minus, Equal, LeftBracket, RightBracket, Backslash, NonUSHash, Semicolon)
}
namespace KeyDescription1 {
using Key = Lighthouse::Key;
BOOST_DESCRIBE_ENUM(Key, Apostrophe, GraveAccent, Comma, Period, Slash, CapsLock, F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12, PrintScreen, ScrollLock, Pause, Insert, Home, PageUp, Delete, End, PageDown, Right, Left, Down, Up, NumLock, KeypadDivide, KeypadMultiply, KeypadSubtract, KeypadAdd, KeypadEnter, Keypad1, Keypad2, Keypad3, Keypad4, Keypad5, Keypad6, Keypad7, Keypad8, Keypad9, Keypad0, KeypadDecimal)
}
namespace KeyDescription2 {
using Key = Lighthouse::Key;
BOOST_DESCRIBE_ENUM(Key, Menu, KeypadEqual, F13, F14, F15, F16, F17, F18, F19, F20, F21, F22, F23, F24, LeftControl, LeftShift, LeftAlt, LeftSuper, RightControl, RightShift, RightAlt, RightSuper)
}
inline auto boost_enum_descriptor_fn(Key**) {
    return boost::mp11::mp_append<decltype(KeyDescription0::boost_enum_descriptor_fn(static_cast<Key**>(nullptr))), decltype(KeyDescription1::boost_enum_descriptor_fn(static_cast<Key**>(nullptr))), decltype(KeyDescription2::boost_enum_descriptor_fn(static_cast<Key**>(nullptr)))> {};
}
BOOST_DESCRIBE_ENUM(MouseButton, Left, Right, Middle, Button4, Button5, Button6, Button7, Button8)
BOOST_DESCRIBE_ENUM(GamepadButton, A, B, X, Y, LeftBumper, RightBumper, Back, Start, Guide, LeftThumb, RightThumb, DpadUp, DpadRight, DpadDown, DpadLeft)
BOOST_DESCRIBE_ENUM(GamepadAxis, LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger)
BOOST_DESCRIBE_ENUM(MouseAxis, X, Y)
} // namespace Lighthouse
