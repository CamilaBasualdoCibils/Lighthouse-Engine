#pragma once
#include <Lighthouse/Engine/IO/IOBackend.hpp>
#include <optional>
namespace Lighthouse
{
struct InputSample
{
  InputControl control;
  InputValue value;
  bool active{true};
};
struct InputDeviceState
{
  bool connected{};
  std::vector<bool> buttons;
  std::vector<float> axes;
  double cursorX{}, cursorY{};
  // Native typed controls. Inactive and missing samples contribute no input.
  std::vector<InputSample> values;
  std::optional<InputValue> GetValue(InputControl control) const
  {
    if (!connected)
      return {};
    for (const auto& sample : values)
      if (sample.control == control)
        return sample.active ? std::optional(sample.value) : std::nullopt;
    if (control.kind == InputControl::Kind::Button &&
        control.index < buttons.size())
      return InputValue(bool(buttons[control.index]));
    if (control.kind == InputControl::Kind::Axis && control.index < axes.size())
      return InputValue(axes[control.index]);
    return {};
  }
};
class IInputDevice : public virtual IIODevice
{
public:
  virtual InputDeviceState ReadState() const = 0;
  bool IsConnected() const override
  {
    return ReadState().connected;
  }
};
class IInputBackend : public IIOBackend
{
public:
  virtual bool Initialize(WindowManager& windows, std::string& diagnostic) = 0;
  bool Initialize(const IOBackendContext& context,
                  std::string& diagnostic) override
  {
    return Initialize(context.windows, diagnostic);
  }
  virtual std::vector<InputDeviceInfo> Enumerate(InputDeviceType type) = 0;
  virtual std::shared_ptr<IInputDevice>
  OpenDevice(InputDeviceID id, WindowHandle window = {}) = 0;
  std::vector<IODeviceInfo> EnumerateDevices() override
  {
    std::vector<IODeviceInfo> result;
    for (auto type : {InputDeviceType::Keyboard, InputDeviceType::Mouse,
                      InputDeviceType::Controller, InputDeviceType::Headset,
                      InputDeviceType::Tracker, InputDeviceType::Other})
    {
      auto devices = Enumerate(type);
      result.insert(result.end(), devices.begin(), devices.end());
    }
    return result;
  }
  std::shared_ptr<IIODevice> OpenIODevice(IODeviceID id,
                                          WindowHandle window = {}) override
  {
    return OpenDevice(id, window);
  }
  auto EnumerateKeyboards()
  {
    return Enumerate(InputDeviceType::Keyboard);
  }
  auto EnumerateMice()
  {
    return Enumerate(InputDeviceType::Mouse);
  }
  auto EnumerateControllers()
  {
    return Enumerate(InputDeviceType::Controller);
  }
};
} // namespace Lighthouse
