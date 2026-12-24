// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <span>

namespace JStarsGraphicsPipeline {
inline std::atomic<std::uint64_t> shader_generation{};

inline void InvalidateShaders(){
    shader_generation.fetch_add(1,std::memory_order_relaxed);
}

// Valid only within one native rendering scope. The scheduler invalidates it
// before a scope or primary recording is closed or replaced.
template<class CommandBuffer,class Pipeline>
class Binding {
public:
    bool NeedsBind(const void* scheduler,CommandBuffer command,Pipeline pipeline){
        const auto generation=shader_generation.load(std::memory_order_relaxed);
        if(scheduler_==scheduler && command_==command && pipeline_==pipeline &&
           generation_==generation)return false;
        scheduler_=scheduler;
        command_=command;
        pipeline_=pipeline;
        generation_=generation;
        return true;
    }

    void Invalidate(const void* scheduler){
        if(scheduler_==scheduler)scheduler_=nullptr;
    }

private:
    const void* scheduler_{};
    CommandBuffer command_{};
    Pipeline pipeline_{};
    std::uint64_t generation_{};
};

template<class CommandBuffer,class Pipeline>
inline thread_local Binding<CommandBuffer,Pipeline> binding;

inline thread_local std::uint64_t rendering_scope{};

template<class CommandBuffer,class Pipeline,class Attribute,class VertexBinding,std::size_t Capacity>
class VertexInputBinding {
public:
    bool NeedsSet(const void* scheduler,CommandBuffer command,Pipeline pipeline,
                  std::span<const Attribute> attributes,std::span<const VertexBinding> bindings){
        if(attributes.size()>Capacity || bindings.size()>Capacity){
            scope_.Invalidate(scheduler);
            return true;
        }
        const bool changed=scope_.NeedsBind(scheduler,command,pipeline);
        if(!changed && scope_generation_==rendering_scope &&
           std::ranges::equal(attributes,std::span(attributes_).first(attribute_count_)) &&
           std::ranges::equal(bindings,std::span(bindings_).first(binding_count_)))return false;
        std::ranges::copy(attributes,attributes_.begin());
        std::ranges::copy(bindings,bindings_.begin());
        attribute_count_=attributes.size();
        binding_count_=bindings.size();
        scope_generation_=rendering_scope;
        return true;
    }

private:
    Binding<CommandBuffer,Pipeline> scope_;
    std::uint64_t scope_generation_{};
    std::array<Attribute,Capacity> attributes_{};
    std::array<VertexBinding,Capacity> bindings_{};
    std::size_t attribute_count_{};
    std::size_t binding_count_{};
};
}
