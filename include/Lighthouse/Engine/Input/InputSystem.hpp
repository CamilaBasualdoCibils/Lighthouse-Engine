#pragma once
#include <Lighthouse/Engine/Input/InputAction.hpp>
#include <functional>
#include <stdexcept>
#include <typeindex>
#include <type_traits>
#include <vector>
#include <Lighthouse/Engine/Input/InputBackend.hpp>
namespace Lighthouse {
class InputSystem {
public:
    std::shared_ptr<InputActionSet> CreateActionSet(std::string name);
    void RemoveActionSet(const std::shared_ptr<InputActionSet>& set);
    void Update();
    const auto& GetActionSets() const noexcept { return m_actionSets; }
    void Shutdown() noexcept { m_actionSets.clear(); }
private:
    std::vector<std::shared_ptr<InputActionSet>> m_actionSets;
};
} // namespace Lighthouse
