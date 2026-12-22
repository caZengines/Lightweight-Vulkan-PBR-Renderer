#include "app/runtime.hpp"
#include "app/action_context.hpp"
#include "runtime.hpp"
#include <cstdint>

namespace app {

void Runtime::update(ActionContext& actions, float dt) {
    if(actions.onActivated(Action::toggleSkybox)) {
        bool visible = settings_.skybox.visible;
        settings_.skybox.visible = visible ? false : true;
    }
    if(actions.onActivated(Action::toggleClearcoat)) {
        settings_.renderFeature ^= static_cast<uint32_t>(RenderFeature::clearcoat);
    }
}

void Runtime::request(RuntimeRequest r) noexcept {
    uint32_t request  = static_cast<uint32_t>(r);
    uint32_t requests = static_cast<uint32_t>(requests_);
    requests = requests | request;
    requests_ = static_cast<RuntimeRequest>(requests); 
}

[[nodiscard]] RuntimeRequest Runtime::takeRequests() noexcept {
    RuntimeRequest requests = requests_;
    requests_ = RuntimeRequest::None;
    return requests;
}


    
} // namespace app