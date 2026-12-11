#include <Lighthouse/Engine/Input/InputSystem.hpp>
#include <algorithm>
namespace Lighthouse {
std::shared_ptr<InputActionSet> InputSystem::CreateActionSet(std::string name) {
    for (const auto& set : m_actionSets) if (set->Name() == name)
        throw std::invalid_argument("Duplicate input action set name");
    auto set = std::make_shared<InputActionSet>(std::move(name));
    m_actionSets.push_back(set);
    return set;
}
void InputSystem::RemoveActionSet(const std::shared_ptr<InputActionSet>& set) {
    std::erase(m_actionSets, set);
}
void InputSystem::Update() {
    const auto sets = m_actionSets;
    UpdateSets(sets);
}
void InputSystem::Update(const std::shared_ptr<InputActionSet>& set) {
    if (set && std::ranges::find(m_actionSets, set) != m_actionSets.end()) {
        const auto retained = set;
        UpdateSets(std::span(&retained, 1));
    }
}
void InputSystem::UpdateSets(std::span<const std::shared_ptr<InputActionSet>> sets) {
    InputAction::States states;
    for (const auto& set : sets) if (set->m_enabled)
        for (const auto& action : set->m_actions)
            for (const auto& binding : action->m_bindings)
                if (!states.contains(binding.device.get()))
                    states.emplace(binding.device.get(), binding.device->ReadState());
    std::vector<std::function<void()>> dispatch;
    for (const auto& set : sets)
        for (const auto& action : set->m_actions)
            action->Evaluate(states, set->m_enabled, dispatch);
    // Callbacks may change sets/bindings without invalidating evaluation.
    for (const auto& callback : dispatch) callback();
}

} // namespace Lighthouse
