#pragma once
#include <Lighthouse/Engine/Input/InputAction.hpp>
#include <functional>
#include <stdexcept>
#include <typeindex>
#include <type_traits>
#include <vector>
#include <span>
#include <Lighthouse/Engine/Input/InputBackend.hpp>
namespace Lighthouse {
class InputSystem {
public:
    std::shared_ptr<InputActionSet> CreateActionSet(std::string name);
    void RemoveActionSet(const std::shared_ptr<InputActionSet>& set);
    void Update();
    void Update(const std::shared_ptr<InputActionSet>& set);
    const auto& GetActionSets() const noexcept { return m_actionSets; }
    void Shutdown() noexcept { m_actionSets.clear(); }
private:
    void UpdateSets(std::span<const std::shared_ptr<InputActionSet>> sets);
    std::vector<std::shared_ptr<InputActionSet>> m_actionSets;
};
} // namespace Lighthouse
