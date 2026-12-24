// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "render_cache_core.hpp"
#include "core/libraries/kernel/process.h"
#include "shader_recompiler/resource.h"
#include "video_core/texture_cache/texture_cache.h"
#include <chrono>
#include <cstdio>
#include <memory>

namespace JStarsRenderCache {
using Descriptor=VideoCore::TextureCache::ImageDesc;
inline thread_local MetadataCache<Descriptor> layouts;
inline Key LayoutKey(const AmdGpu::Image& image,const Shader::ImageResource& resource){
    static_assert(sizeof(image)==32 && std::is_trivially_copyable_v<AmdGpu::Image>);
    Key key{};std::memcpy(key.data(),&image,sizeof(image));
    // These are all non-T# inputs read by ImageInfo/ImageViewInfo/ImageDesc.
    // Neo mode affects the layout only when alt_tile_mode is set.
    key[4]=uint64_t(resource.is_depth)|(uint64_t(resource.is_array)<<1)|
        (uint64_t(resource.is_written)<<2)|
        (uint64_t(image.alt_tile_mode && Libraries::Kernel::sceKernelIsNeoMode())<<3);
    return key;
}
inline void ConstructLayout(Descriptor* out,const AmdGpu::Image& image,
                            const Shader::ImageResource& resource){
    const auto key=LayoutKey(image,resource);
    // Begin the destination lifetime as in the native placement construction.
    // The cache contains a pristine descriptor, before per-binding mip/alias edits.
    ::new (static_cast<void*>(out)) Descriptor;
    if(layouts.Load(key,out)){++counters.hits;return;}
    ++counters.misses;
    std::construct_at(out,image,resource);
    layouts.Store(key,*out);
}

// CPU-only verification using the real pinned constructors. No device or game.
int VerifyLayouts(){
    size_t checks=0;
    auto equal=[](const Descriptor& a,const Descriptor& b){
        const auto& x=a.info;const auto& y=b.info;
        return a.type==b.type&&a.view_info==b.view_info&&x.size==y.size&&x.resources==y.resources&&
            x.pixel_format==y.pixel_format&&x.type==y.type&&x.pitch==y.pitch&&
            x.num_samples==y.num_samples&&x.num_bits==y.num_bits&&x.tile_mode==y.tile_mode&&
            x.array_mode==y.array_mode&&x.guest_address==y.guest_address&&x.guest_size==y.guest_size&&
            x.micro_tiled_mips==y.micro_tiled_mips&&x.alt_tile==y.alt_tile&&x.bank_swizzle==y.bank_swizzle&&
            std::memcmp(x.mips_layout.data(),y.mips_layout.data(),sizeof(x.mips_layout[0])*x.resources.levels)==0;
    };
    std::array<AmdGpu::Image,64> images{};
    for(size_t i=0;i<images.size();++i){
        auto image=AmdGpu::Image::Null(false);
        const uint32_t dim=64u<<unsigned(i%5);
        image.width=dim-1;image.height=dim/2-1;image.pitch=dim-1;
        image.base_address=0x10000+i*0x1000;
        image.last_level=i%6;image.base_level=i%2;
        image.data_format=uint64_t(i%2?AmdGpu::DataFormat::FormatBc3:AmdGpu::DataFormat::Format8_8_8_8);
        image.alt_tile_mode=(i%3)==0;
        images[i]=image;
        for(unsigned flags=0;flags<8;++flags){
            auto sample=image;
            Shader::ImageResource resource{};
            resource.is_depth=flags&1;resource.is_array=flags&2;resource.is_written=flags&4;
            if(resource.is_depth){sample.data_format=uint64_t(AmdGpu::DataFormat::Format32);sample.num_format=uint64_t(AmdGpu::NumberFormat::Float);}
            if(resource.is_array){sample.type=uint64_t(AmdGpu::ImageType::Color2DArray);sample.depth=2;sample.last_array=2;}
            Descriptor expected{sample,resource},first{},second{};
            ConstructLayout(&first,sample,resource);ConstructLayout(&second,sample,resource);
            if(!equal(expected,first)||!equal(expected,second))return 1;
            // Per-draw edits must never poison the stored pristine value.
            second.view_info.range.base.level=15;
            ConstructLayout(&second,sample,resource);
            if(!equal(expected,second))return 2;
            checks+=3;
        }
    }
    Shader::ImageResource resource{};Descriptor output{};
    constexpr unsigned iterations=200000;
    volatile uint64_t checksum=0;
    auto benchmark=[&](bool cached){
        const auto start=std::chrono::steady_clock::now();
        for(unsigned i=0;i<iterations;++i){
            if(cached)ConstructLayout(&output,images[i%images.size()],resource);
            else std::construct_at(&output,images[i%images.size()],resource);
            checksum=checksum+output.info.guest_size;
        }
        return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    };
    benchmark(true);const double native=benchmark(false),cached=benchmark(true);
    std::printf("JSTARS_LAYOUT_VERIFY checks=%zu iterations=%u native_ms=%.3f cached_ms=%.3f checksum=%llu cache_bytes=%zu\n",
        checks,iterations,native,cached,static_cast<unsigned long long>(checksum),sizeof(layouts));
    layouts.Clear();counters={};return 0;
}
}
