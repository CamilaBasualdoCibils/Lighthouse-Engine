#pragma once
#include <Lighthouse/Engine/Input/InputBackend.hpp>
#include <Lighthouse/Engine/Input/InputTypes.hpp>
#include <functional>
#include <glm/vec2.hpp>
#include <stdexcept>
#include <unordered_map>

namespace Lighthouse
{
class InputSystem;
class InputAction
{
public:
  InputAction(std::string name, InputActionType type);
  InputActionType Type() const noexcept
  {
    return m_type;
  }
  bool IsActive() const noexcept
  {
    return m_active;
  }
  const std::string& Name() const noexcept
  {
    return m_name;
  }
  struct BindingInfo
  {
    std::shared_ptr<const IInputDevice> device;
    InputControl control;
    glm::vec2 direction;
  };
  std::vector<BindingInfo> GetBindings() const
  {
    std::vector<BindingInfo> result;
    for (const auto& binding : m_bindings)
      result.push_back({binding.device, binding.control, binding.direction});
    return result;
  }
  // Axis2D bindings contribute along direction; Axis1D uses direction.x.
  void Bind(std::shared_ptr<IInputDevice> device, InputControl control,
            glm::vec2 direction = {1, 0});
  void BindComposite2D(std::shared_ptr<IInputDevice> device, Key left,
                       Key right, Key down, Key up);
  const InputValue& GetValue() const noexcept
  {
    return m_value;
  }
  bool IsPressed() const
  {
    return std::get<bool>(m_value);
  }
  float GetAxis1D() const
  {
    return std::get<float>(m_value);
  }
  glm::vec2 GetAxis2D() const
  {
    return std::get<glm::vec2>(m_value);
  }
  glm::vec3 GetAxis3D() const
  {
    return std::get<glm::vec3>(m_value);
  }
  const glm::quat& GetOrientation() const
  {
    return std::get<glm::quat>(m_value);
  }
  const InputPose& GetPose() const
  {
    return std::get<InputPose>(m_value);
  }
  // Typed transforms run in registration order after binding aggregation.
  // Suitable for dead zones, scaling, axis remapping, and local pose offsets.
  template <class T> void AddModifier(std::function<T(const T&)> modifier)
  {
    if (!std::holds_alternative<T>(m_value))
      throw std::invalid_argument("Modifier type does not match action");
    m_modifiers.push_back(
        [modifier = std::move(modifier)](InputValue value) -> InputValue
        { return modifier(std::get<T>(value)); });
  }
  void OnValueChanged(std::function<void(const InputValue&)> callback)
  {
    m_valueChanged.push_back(std::move(callback));
  }
  void OnPressed(std::function<void()> callback)
  {
    m_pressed.push_back(std::move(callback));
  }
  void OnReleased(std::function<void()> callback)
  {
    m_released.push_back(std::move(callback));
  }
  void OnChanged(std::function<void(glm::vec2)> callback)
  {
    m_changed.push_back(std::move(callback));
  }

private:
  friend class InputSystem;
  struct Binding
  {
    std::shared_ptr<IInputDevice> device;
    InputControl control;
    glm::vec2 direction;
    double previous{};
    bool tracking{};
  };
  using States = std::unordered_map<const IInputDevice*, InputDeviceState>;
  void Evaluate(const States& states, bool enabled,
                std::vector<std::function<void()>>& dispatch);
  std::string m_name;
  InputActionType m_type;
  InputValue m_value;
  bool m_active{};
  std::vector<std::function<InputValue(InputValue)>> m_modifiers;
  std::vector<std::function<void(const InputValue&)>> m_valueChanged;
  std::vector<Binding> m_bindings;
  std::vector<std::function<void()>> m_pressed, m_released;
  std::vector<std::function<void(glm::vec2)>> m_changed;
};
class InputActionSet
{
public:
  explicit InputActionSet(std::string name) : m_name(std::move(name)) {}
  const std::string& Name() const noexcept
  {
    return m_name;
  }
  std::shared_ptr<InputAction> AddAction(std::string name,
                                         InputActionType type);
  void SetEnabled(bool enabled) noexcept
  {
    m_enabled = enabled;
  }
  bool IsEnabled() const noexcept
  {
    return m_enabled;
  }
  const auto& GetActions() const noexcept
  {
    return m_actions;
  }

private:
  friend class InputSystem;
  std::string m_name;
  bool m_enabled{};
  std::vector<std::shared_ptr<InputAction>> m_actions;
};
} // namespace Lighthouse
