#include <Lighthouse/Engine/Input/InputAction.hpp>
#include <algorithm>
#include <cmath>
namespace Lighthouse
{
namespace
{
InputValue Neutral(InputActionType type)
{
  switch (type)
  {
  case InputActionType::Button:
    return false;
  case InputActionType::Axis1D:
    return 0.f;
  case InputActionType::Axis2D:
  case InputActionType::Delta2D:
    return glm::vec2(0);
  case InputActionType::Axis3D:
    return glm::vec3(0);
  case InputActionType::Orientation:
    return glm::quat(1, 0, 0, 0);
  case InputActionType::Pose:
    return InputPose{};
  default:
    throw std::invalid_argument(
        "Skeleton input is reserved and not implemented");
  }
}
bool Finite(const InputValue& value)
{
  return std::visit(
      [](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, bool>)
          return true;
        else if constexpr (std::is_same_v<T, float>)
          return std::isfinite(v);
        else if constexpr (std::is_same_v<T, InputPose>)
        {
          auto finite3 = [](glm::vec3 p)
          {
            return std::isfinite(p.x) && std::isfinite(p.y) &&
                   std::isfinite(p.z);
          };
          return (!v.positionValid || finite3(v.position)) &&
                 (!v.orientationValid ||
                  (std::isfinite(v.orientation.w) &&
                   finite3(
                       {v.orientation.x, v.orientation.y, v.orientation.z}) &&
                   glm::length(v.orientation) > 0)) &&
                 (!v.linearVelocityValid || finite3(v.linearVelocity)) &&
                 (!v.angularVelocityValid || finite3(v.angularVelocity));
        }
        else
        {
          for (glm::length_t i = 0; i < v.length(); ++i)
            if (!std::isfinite(v[i]))
              return false;
          if constexpr (std::is_same_v<T, glm::quat>)
            return glm::length(v) > 0;
          return true;
        }
      },
      value);
}
} // namespace
InputAction::InputAction(std::string name, InputActionType type)
    : m_name(std::move(name)), m_type(type), m_value(Neutral(type))
{
}
void InputAction::Bind(std::shared_ptr<IInputDevice> device,
                       InputControl control, glm::vec2 direction)
{
  if (!device)
    throw std::invalid_argument("Input binding requires an opened device");
  if (!std::isfinite(direction.x) || !std::isfinite(direction.y))
    throw std::invalid_argument("Input binding direction must be finite");
  using K = InputControl::Kind;
  bool compatible = false;
  switch (control.kind)
  {
  case K::Button:
  case K::Axis:
    compatible = m_type == InputActionType::Button ||
                 m_type == InputActionType::Axis1D ||
                 m_type == InputActionType::Axis2D;
    break;
  case K::CursorDelta:
    compatible = m_type == InputActionType::Delta2D;
    break;
  case K::Axis2D:
    compatible = m_type == InputActionType::Axis2D;
    break;
  case K::Axis3D:
    compatible = m_type == InputActionType::Axis3D;
    break;
  case K::Orientation:
    compatible = m_type == InputActionType::Orientation;
    break;
  case K::Pose:
    compatible = m_type == InputActionType::Pose;
    break;
  default:
    break;
  }
  if (!compatible)
    throw std::invalid_argument(
        "Input control and action types are incompatible");
  m_bindings.push_back({std::move(device), control, direction});
}
void InputAction::BindComposite2D(std::shared_ptr<IInputDevice> device,
                                  Key left, Key right, Key down, Key up)
{
  if (m_type != InputActionType::Axis2D)
    throw std::invalid_argument("Composite requires Axis2D");
  Bind(device, InputControl::Button(left), {-1, 0});
  Bind(device, InputControl::Button(right), {1, 0});
  Bind(device, InputControl::Button(down), {0, -1});
  Bind(device, InputControl::Button(up), {0, 1});
}
void InputAction::Evaluate(const States& states, bool enabled,
                           std::vector<std::function<void()>>& dispatch)
{
  auto value = Neutral(m_type);
  bool selected = false, contributed = false;
  for (auto& binding : m_bindings)
  {
    const auto found = states.find(binding.device.get());
    if (!enabled || found == states.end() || !found->second.connected)
    {
      binding.tracking = false;
      continue;
    }
    const auto& state = found->second;
    if (binding.control.kind == InputControl::Kind::CursorDelta)
    {
      const double position =
          binding.control.index == 0 ? state.cursorX : state.cursorY;
      if (!std::isfinite(position))
      {
        binding.tracking = false;
        continue;
      }
      const auto sample = binding.tracking
                              ? static_cast<float>(position - binding.previous)
                              : 0.f;
      binding.previous = position;
      binding.tracking = true;
      if (std::isfinite(sample))
      {
        std::get<glm::vec2>(value) += binding.direction * sample;
        contributed = true;
      }
      continue;
    }
    const auto sample = state.GetValue(binding.control);
    if (!sample || !Finite(*sample))
      continue;
    if (auto button = std::get_if<bool>(&*sample))
    {
      if (m_type == InputActionType::Button)
        std::get<bool>(value) = std::get<bool>(value) || *button;
      else if (m_type == InputActionType::Axis1D)
        std::get<float>(value) += binding.direction.x * (*button ? 1.f : 0.f);
      else if (m_type == InputActionType::Axis2D)
        std::get<glm::vec2>(value) += binding.direction * (*button ? 1.f : 0.f);
      else
        continue;
    }
    else if (auto axis = std::get_if<float>(&*sample))
    {
      if (m_type == InputActionType::Button)
        std::get<bool>(value) = std::get<bool>(value) || std::abs(*axis) > .5f;
      else if (m_type == InputActionType::Axis1D)
        std::get<float>(value) += binding.direction.x * *axis;
      else if (m_type == InputActionType::Axis2D)
        std::get<glm::vec2>(value) += binding.direction * *axis;
      else
        continue;
    }
    else if (sample->index() == value.index())
    {
      if (m_type == InputActionType::Axis2D)
        std::get<glm::vec2>(value) += std::get<glm::vec2>(*sample);
      else if (m_type == InputActionType::Axis3D)
        std::get<glm::vec3>(value) += std::get<glm::vec3>(*sample);
      // Spatial values use the first active binding; never add
      // poses/quaternions.
      else if (!selected)
      {
        value = *sample;
        selected = true;
      }
    }
    else
      continue;
    contributed = true;
  }
  if (m_type == InputActionType::Axis1D)
    std::get<float>(value) = std::clamp(std::get<float>(value), -1.f, 1.f);
  if (m_type == InputActionType::Axis2D)
  {
    auto& v = std::get<glm::vec2>(value);
    const auto length = glm::length(v);
    if (length > 1)
      v /= length;
  }
  if (contributed)
    for (const auto& modifier : m_modifiers)
    {
      auto transformed = modifier(value);
      if (transformed.index() != value.index() || !Finite(transformed))
        throw std::invalid_argument("Input modifier produced an invalid value");
      value = std::move(transformed);
    }
  const bool valueChanged = value != m_value;
  if (!valueChanged && contributed == m_active)
    return;
  m_active = contributed;
  const bool wasPressed =
      m_type == InputActionType::Button && std::get<bool>(m_value);
  m_value = value;
  if (m_type == InputActionType::Button && valueChanged)
  {
    const auto& callbacks = wasPressed ? m_released : m_pressed;
    dispatch.insert(dispatch.end(), callbacks.begin(), callbacks.end());
  }
  if (auto v = std::get_if<glm::vec2>(&value); v && valueChanged)
    for (const auto& callback : m_changed)
      dispatch.push_back([callback, v = *v] { callback(v); });
  for (const auto& callback : m_valueChanged)
    dispatch.push_back([callback, value] { callback(value); });
}
std::shared_ptr<InputAction> InputActionSet::AddAction(std::string name,
                                                       InputActionType type)
{
  for (const auto& action : m_actions)
    if (action->Name() == name)
      throw std::invalid_argument("Duplicate input action name");
  auto action = std::make_shared<InputAction>(std::move(name), type);
  m_actions.push_back(action);
  return action;
}
} // namespace Lighthouse
