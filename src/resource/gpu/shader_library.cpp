#include "resource/gpu/shader_library.hpp"

#include <cassert>
#include <fstream>
#include <map>
#include <stdexcept>

#include "extern/spirv_reflect.h"
#include "rhi/device/render_context.hpp"
#include "shader_library.hpp"

namespace resource {

std::vector<uint32_t> readSpirv(const std::string& absolutePath) {
    std::ifstream file(absolutePath, std::ios::ate | std::ios::binary);
    if (!file.is_open()) {
        throw std::runtime_error("failed to open shader file: " + absolutePath);
    }
    const std::streamoff size = file.tellg();
    if (size <= 0 || size % sizeof(uint32_t) != 0)
        throw std::runtime_error("invalid SPIR-V size: " + absolutePath);
    std::vector<uint32_t> code(size / sizeof(uint32_t));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(code.data()), size))
        throw std::runtime_error("failed to read shader file: " + absolutePath);
    return code;
}

namespace {
const char* stageName(vk::ShaderStageFlagBits stage) {
    switch (stage) {
        case vk::ShaderStageFlagBits::eVertex:   return "vertex";
        case vk::ShaderStageFlagBits::eFragment: return "fragment";
        case vk::ShaderStageFlagBits::eCompute:  return "compute";
        default:                                 return "other";
    }
}

std::string describeEntryPoints(
    const std::vector<std::pair<std::string, vk::ShaderStageFlagBits>>& entryPoints) {
    std::string out;
    for (const auto& [name, stage] : entryPoints) {
        if (!out.empty()) out += ", ";
        out += name;
        out += " (";
        out += stageName(stage);
        out += ")";
    }
    return out.empty() ? std::string("<none>") : out;
}

}  // namespace

ShaderLibrary::ShaderLibrary(RenderContext& rct)
    : device_(rct.device) {}

const ShaderLibrary::Module& ShaderLibrary::entry(std::string_view spirvPath) const {
    const std::string key{spirvPath};
    if (const auto it = entries_.find(key); it != entries_.end()) {
        return it->second;
    }

    const auto code = readSpirv(key);

    const spv_reflect::ShaderModule reflect(code);
    if (reflect.GetResult() != SPV_REFLECT_RESULT_SUCCESS) {
        throw std::runtime_error("SPIRV-Reflect failed to parse: " + key);
    }

    std::vector<std::pair<std::string, vk::ShaderStageFlagBits>> entryPoints;
    std::vector<ReflectBinding>                                  bindings;
    std::vector<ReflectSpecializationConstant>                   specConstants;
    std::optional<ReflectPushConstant>                           pushConstant;

    std::map<std::pair<uint32_t, uint32_t>, vk::ShaderStageFlags> stageMap;

    for (uint32_t ep = 0; ep < reflect.GetEntryPointCount(); ++ep) {
        const char* epName = reflect.GetEntryPointName(ep);
        if (epName == nullptr) {
            throw std::runtime_error("SPIRV-Reflect returned a null entry point name in " + key);
        }
        const auto epStageBits = reflect.GetEntryPointShaderStage(ep);
        const auto epStage     = static_cast<vk::ShaderStageFlags>(epStageBits);
        entryPoints.emplace_back(epName, static_cast<vk::ShaderStageFlagBits>(epStageBits));

        uint32_t pcCount = 0;
        reflect.EnumerateEntryPointPushConstantBlocks(epName, &pcCount, nullptr);
        if (pcCount > 0) {
            std::vector<SpvReflectBlockVariable*> blocks(pcCount);
            reflect.EnumerateEntryPointPushConstantBlocks(epName, &pcCount, blocks.data());
            for (const auto* blk : blocks) {
                if (!pushConstant) {
                    pushConstant = ReflectPushConstant{.size       = blk->size,
                                                       .offset     = blk->offset,
                                                       .stageFlags = epStage};
                } 
                else {
                    assert(pushConstant->size == blk->size);
                    assert(pushConstant->offset == blk->offset);
                    pushConstant->stageFlags |= epStage;
                }
            }
        }

        uint32_t bindCount = 0;
        reflect.EnumerateEntryPointDescriptorBindings(epName, &bindCount, nullptr);
        if (bindCount > 0) {
            std::vector<SpvReflectDescriptorBinding*> epBindings(bindCount);
            reflect.EnumerateEntryPointDescriptorBindings(epName, &bindCount, epBindings.data());
            for (const auto* b : epBindings) {
                stageMap[{b->set, b->binding}] |= epStage;
            }
        }
    }

    uint32_t setCount = 0;
    reflect.EnumerateDescriptorSets(&setCount, nullptr);
    std::vector<SpvReflectDescriptorSet*> sets(setCount);
    reflect.EnumerateDescriptorSets(&setCount, sets.data());
    for (const auto* set : sets) {
        for (uint32_t bi = 0; bi < set->binding_count; ++bi) {
            const auto* b = set->bindings[bi];
            bindings.emplace_back(
                ReflectBinding()
                    .setBinding(b->binding)
                    .setDescriptorSet(b->set)
                    .setDescriptorType(static_cast<vk::DescriptorType>(b->descriptor_type))
                    .setDescriptorCount(b->count)
                    .setShaderStage(stageMap[{b->set, b->binding}])
                    .setVarName(b->name ? b->name : "")
                    .setBlockSize(b->descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                                      ? b->block.size
                                      : 0)
            );
        }
    }

    uint32_t specConstantCount = 0;
    reflect.EnumerateSpecializationConstants(&specConstantCount, nullptr);
    std::vector<SpvReflectSpecializationConstant*> specializationCostants(specConstantCount);
    reflect.EnumerateSpecializationConstants(&specConstantCount, specializationCostants.data());
    for (const auto* sc : specializationCostants) {
        if(sc->default_value_size == 4) {
            specConstants.emplace_back(ReflectSpecializationConstant{
                .name = sc->name,
                .id = sc->constant_id,
                .defalutSize = sc->default_value_size
            });
        }
    }

    vk::ShaderModuleCreateInfo ci{};
    ci.setCode(code);

    Module newModule{
        .module       = vk::raii::ShaderModule(device_, ci),
        .entryPoints  = std::move(entryPoints),
        .bindings     = std::move(bindings),
        .specializationConstants = std::move(specConstants),
        .pushConstant = std::move(pushConstant),
    };
    return entries_.emplace(key, std::move(newModule)).first->second;
}

vk::PipelineShaderStageCreateInfo ShaderLibrary::stage(
    std::string_view spirvPath, std::string_view entryName) const {
    const Module& module = entry(spirvPath);

    for (const auto& [name, stageBits] : module.entryPoints) {
        if (name == entryName) {
            vk::PipelineShaderStageCreateInfo info{};
            info.setStage(stageBits)
                .setModule(*module.module)
                .setPName(name.c_str());
            return info;
        }
    }

    throw std::runtime_error("entry point '" + std::string(entryName) + "' not found in " +
                             std::string(spirvPath) +
                             "; available: " + describeEntryPoints(module.entryPoints));
}

std::span<const ReflectBinding> ShaderLibrary::bindings(std::string_view spirvPath) const {
    return entry(spirvPath).bindings;
}

[[nodiscard]] std::span<const ReflectSpecializationConstant> ShaderLibrary::specializationConstants(std::string_view spirvPath) const {
    return entry(spirvPath).specializationConstants;
}

const std::optional<ReflectPushConstant>& ShaderLibrary::pushConstant(
    std::string_view spirvPath) const {
    return entry(spirvPath).pushConstant;
}

}  // namespace resource
