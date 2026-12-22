#pragma once
#include "render/pass/pass.hpp"

namespace render {

class GraphicsPipeline;

struct TonemapPassInput {
    const GraphicsPipeline* pipeline = nullptr;
    vk::DescriptorSet       hdrSet   = nullptr; // set 3
    float                   exposure = 1.0f;
};

class TonemapPass : public Pass {
    public:
        explicit TonemapPass(TonemapPassInput& input);

        void record(const PassContext& ctx) const override;
    private:
        TonemapPassInput& input_;
};

} // namespace render