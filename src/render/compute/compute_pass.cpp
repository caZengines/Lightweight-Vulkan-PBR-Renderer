#include "render/compute/compute_pass.hpp"

#include "render/compute/compute_pipeline.hpp"

#include <cassert>
#include <chrono>

namespace render {

struct ComputePushConstant {
    float deltaTime;
    float gravity;
};

ComputePass::ComputePass(const ComputePipeline& pipeline,
                         ComputeBindings bindings,
                         vk::Extent3D dispatch)
    : pipeline_(pipeline), bindings_(bindings), dispatch_(dispatch) {}

void ComputePass::record(const PassContext& ctx) const {
    assert(dispatch_.width > 0 && dispatch_.height > 0 && dispatch_.depth > 0);

    BindCache binder{};

    binder.bind(ctx, pipeline_);

    if (bindings_.passSet) {
        ctx.cmd.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                                   pipeline_.layout(),
                                   bindings_.passSetIndex,
                                   bindings_.passSet,
                                   nullptr);
    }
    const vk::ShaderStageFlags pushConstantSatges = pipeline_.pushConstantStages();
    if(pushConstantSatges){
        static auto last = std::chrono::steady_clock::now();
        const auto now  = std::chrono::steady_clock::now();
        const float dt  = std::min(std::chrono::duration<float>(now - last).count(), 1.0f / 30.0f);
        last = now;
        const ComputePushConstant pc{dt, 0.9};
        ctx.cmd.pushConstants<ComputePushConstant>(pipeline_.layout(), pushConstantSatges, 0, pc);
    }
    ctx.cmd.dispatch(dispatch_.width, dispatch_.height, dispatch_.depth);
}

}  // namespace render
