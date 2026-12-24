# SPDX-License-Identifier: GPL-2.0-or-later
"""CPU differential execution of original and adapted FindImage; no GPU/game."""
from pathlib import Path
import argparse,json,subprocess,sys

root=Path.cwd();source=Path(__file__).resolve().parent
sys.path[:0]=[str(source),str(root)]
from render_image_lookup_adapt import (texture_cache,BEFORE,AFTER,STENCIL_SCAN_BEFORE,
                                      STENCIL_SCAN_AFTER,TARGET_INVALIDATION,SAMPLER_CACHE_CHANGES,
                                      verify_region_inputs)
from jstars.workbench import windows_environment,tool
upstream=root/'.workbench/windows-port/pivot-20261028/upstream'
original=(upstream/'src/video_core/texture_cache/texture_cache.cpp').read_text()
adapted=texture_cache(original)
assert 'CollectRegion<' not in adapted and 'InvalidateRegions' not in adapted
restored=adapted.replace(AFTER,BEFORE,1)
restored=restored.replace(STENCIL_SCAN_AFTER,STENCIL_SCAN_BEFORE,1)
for before,after in reversed(SAMPLER_CACHE_CHANGES):
    restored=restored.replace(after,before,1)
for before,after in TARGET_INVALIDATION:
    restored=restored.replace(after,before,1)
assert restored==original
assert adapted.count('JStarsImageLookup::InvalidateRegions();')==0
verify_region_inputs(upstream)
try:texture_cache(original.replace('// Check for a perfect match first','// changed'))
except RuntimeError:pass
else:raise AssertionError('Changed anchor was accepted')
start='ImageId TextureCache::FindImage(ImageDesc& desc, bool exact_fmt) {'
stop='ImageId TextureCache::FindImageFromRange('
reference=original[original.index(start):original.index(stop)]
candidate=adapted[adapted.index(start):adapted.index(stop)]
tail='    // Try to resolve overlaps (if any)'
assert reference[reference.index(tail):]==candidate[candidate.index(tail):]
stencil_start='void TextureCache::AssociateStencil('
stencil_stop='void TextureCache::RefreshImage('
native_stencil=original[original.index(stencil_start):original.index(stencil_stop)]
adapted_stencil=adapted[adapted.index(stencil_start):adapted.index(stencil_stop)]
try:texture_cache(original.replace('    ImageId stencil_id{};', '    /* changed */ ImageId stencil_id{};',1))
except RuntimeError:pass
else:raise AssertionError('Changed stencil anchor was accepted')
header=(upstream/'src/video_core/texture_cache/texture_cache.h').read_text()
a=header.index('    template <typename Func>\n    void ForEachImageInRegion(')
b=header.index('\nprivate:',a)
native_helpers=header[a:b]
parser=argparse.ArgumentParser()
parser.add_argument('--out',type=Path,default=root/'.workbench/v0.5.0TAG/build/image-lookup-review')
out=parser.parse_args().out.resolve();assert out.is_relative_to(root)
out.mkdir(parents=True,exist_ok=True)
import tempfile
with tempfile.TemporaryDirectory(dir=out) as temporary:
    fake=Path(temporary)/'src/video_core/texture_cache';fake.mkdir(parents=True)
    (fake/'texture_cache.cpp').write_bytes((upstream/'src/video_core/texture_cache/texture_cache.cpp').read_bytes())
    (fake/'texture_cache.h').write_bytes((upstream/'src/video_core/texture_cache/texture_cache.h').read_bytes()+b'\n// changed table input\n')
    try:verify_region_inputs(Path(temporary))
    except RuntimeError:pass
    else:raise AssertionError('Changed invalidation inputs must fail closed')
harness=r'''
#include "render_image_region_cache.hpp"
#include "render_target_lookup.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <compare>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <map>
#include <random>
#include <string>
#include <tuple>
#include <vector>
#include <type_traits>
#include <thread>
#define ASSERT(x) assert(x)
#define LOG_WARNING(...) ((void)0)
using u64=uint64_t;using u32=uint32_t;using VAddr=uint64_t;using ImageId=uint32_t;
static_assert(sizeof(JStarsImageLookup::RegionCandidates<ImageId>)<=32*1024);
template<class T,size_t N>using SmallVector=std::vector<T>;
namespace AmdGpu {enum class ImageType {Color2D,Color3D,Cube};}
struct Extent3D {u32 width=1,height=1,depth=1;bool operator==(const Extent3D&)const=default;};
struct Extent {uint16_t levels=1,layers=1;auto operator<=>(const Extent&)const=default;};
struct Info {VAddr guest_address{};u32 guest_size{};Extent3D size;int pixel_format=10;AmdGpu::ImageType type{};Extent resources;bool operator==(const Info&)const=default;
    VAddr stencil_addr{};u32 stencil_size{};
};
using ImageInfo=Info;
struct Image {Info info;u64 tick_accessed_last{},gpu_hash=99;unsigned touched{};bool alive=true;
    u64 image_uid{};ImageId depth_id{};u64 depth_uid{};
    void AssociateDepth(ImageId id,u64 uid){depth_id=id;depth_uid=uid;}
};
enum BindingType {TextureBinding, Storage, RenderTarget, DepthTarget};
struct ImageDesc {Info info;BindingType type{};struct {struct {struct {int level{},layer{};}base;}range;}view_info;};
bool IsVulkanFormatCompatible(int a,int b){return a==b || a/10==b/10;}
namespace vk {struct Format {static constexpr int eUndefined=10;};}
namespace Vulkan::LiverpoolToVK {bool IsFormatStencilCompatible(int format){return format==11;}}
struct Slots {
    std::vector<Image> images{Image{}};
    Image& operator[](ImageId id){assert(id&&id<images.size()&&images[id].alive);return images[id];}
    ImageId Insert(int,int,int,const Info& info){for(ImageId id=1;id<images.size();++id)if(!images[id].alive){images[id]=Image{info};return id;}images.push_back(Image{info});return ImageId(images.size()-1);}
};
struct MockCache {
    MockCache(){JStarsImageLookup::InvalidateRegions();}
    ~MockCache(){JStarsImageLookup::InvalidateRegions();JStarsImageLookup::InvalidateTargets();}
    struct Traits {static constexpr unsigned PAGE_BITS=18,ADDRESS_SPACE_BITS=40;};
    struct BucketEntry {u32 key,size;ImageId id;VAddr Address()const{return VAddr(key)<<8;}bool Overlaps(VAddr a,size_t n)const{return Address()<a+n&&a<Address()+size;}};
    struct Bucket {std::vector<BucketEntry>entries;};
    struct PageTable {std::map<u64,Bucket> data;u64 lookups{};Bucket*find(u64 page){++lookups;auto it=data.find(page);return it==data.end()?nullptr:&it->second;}}page_table;
    Slots slot_images;int instance{},runtime{},slot_image_views{};
    struct {u64 CurrentTick(){return 17;}}scheduler;
    std::vector<std::string>events;
    bool overlap_enabled=true;
    template<class Fn>static void ForEachPage(VAddr a,size_t n,Fn f){
        const auto end=(a+n-1)>>Traits::PAGE_BITS;
        for(u64 p=a>>Traits::PAGE_BITS;p<=end;++p){if constexpr(std::is_same_v<std::invoke_result_t<Fn,u64>,bool>){if(f(p))break;}else f(p);}
    }
    // NATIVE_HELPERS
    void RegisterImage(ImageId id){JStarsImageLookup::InvalidateRegions();const auto& info=slot_images[id].info;JStarsImageLookup::InvalidateTarget(info.guest_address);events.push_back("register:"+std::to_string(id));ForEachPage(info.guest_address,info.guest_size,[&](u64 page){page_table.data[page].entries.push_back({u32(info.guest_address>>8),info.guest_size,id});});}
    void FreeImage(ImageId id){JStarsImageLookup::InvalidateRegions();events.push_back("free:"+std::to_string(id));const auto& info=slot_images[id].info;JStarsImageLookup::InvalidateTarget(info.guest_address);ForEachPage(info.guest_address,info.guest_size,[&](u64 page){auto& es=page_table.data[page].entries;std::erase_if(es,[&](auto e){return e.id==id;});});slot_images[id].alive=false;}
    void TouchImage(Image& image){++image.touched;image.gpu_hash=0;events.push_back("touch");}
    std::tuple<ImageId,int,int>ResolveOverlap(const Info& info,int,ImageId cached,ImageId merged){events.push_back("overlap:"+std::to_string(cached));const auto& have=slot_images[cached].info;
      if(overlap_enabled&&have.guest_address<=info.guest_address&&have.guest_address+have.guest_size>=info.guest_address+info.guest_size)return{cached,1,2};
      return{merged,-1,-1};}
    ImageId Seed(Info info){auto id=slot_images.Insert(0,0,0,info);RegisterImage(id);return id;}
    void ClearTrace(){events.clear();page_table.lookups=0;}
};
struct ReferenceCache:MockCache{ImageId FindImage(ImageDesc& desc,bool exact_fmt=false);
    void AssociateStencil(ImageId depth_id,const ImageInfo& depth_info);
};
struct FastCache:MockCache{ImageId FindImage(ImageDesc& desc,bool exact_fmt=false);
    void AssociateStencil(ImageId depth_id,const ImageInfo& depth_info);
};
// REFERENCE_FUNCTION
// CANDIDATE_FUNCTION
// REFERENCE_STENCIL
// CANDIDATE_STENCIL
unsigned checks{};
void Check(bool good){++checks;if(!good){std::fprintf(stderr,"FAILED check %u\n",checks);std::abort();}}
void Compare(ReferenceCache& a,FastCache& b,Info request,bool exact=false,BindingType type=TextureBinding){
    a.ClearTrace();b.ClearTrace();ImageDesc x{request,type},y{request,type};
    auto ax=a.FindImage(x,exact),by=b.FindImage(y,exact);
    Check(ax==by);Check(x.view_info.range.base.level==y.view_info.range.base.level&&x.view_info.range.base.layer==y.view_info.range.base.layer);
    Check(a.events==b.events);Check(a.slot_images.images.size()==b.slot_images.images.size());
    for(size_t i=1;i<a.slot_images.images.size();++i){const auto& p=a.slot_images.images[i];const auto& q=b.slot_images.images[i];
       Check(p.alive==q.alive);if(p.alive)Check(p.info==q.info&&p.touched==q.touched&&p.tick_accessed_last==q.tick_accessed_last&&p.gpu_hash==q.gpu_hash);}
}
Info Texture(VAddr address,u32 size=1024,int fmt=10){Info info;info.guest_address=address;info.guest_size=size;info.pixel_format=fmt;info.size={16,16,1};return info;}
void PairSeed(ReferenceCache& a,FastCache& b,const Info& info){Check(a.Seed(info)==b.Seed(info));}
void CompareStencil(ReferenceCache& a,FastCache& b,ImageId depth_id,const Info& request){
    a.ClearTrace();b.ClearTrace();
    a.AssociateStencil(depth_id,request);b.AssociateStencil(depth_id,request);
    Check(a.events==b.events);
    Check(a.slot_images.images.size()==b.slot_images.images.size());
    for(size_t i=1;i<a.slot_images.images.size();++i){
        const auto& p=a.slot_images.images[i];
        const auto& q=b.slot_images.images[i];
        Check(p.alive==q.alive);
        if(p.alive)Check(p.info==q.info&&p.touched==q.touched&&p.depth_id==q.depth_id&&p.depth_uid==q.depth_uid);
    }
}
int main(){
    {
      // Cross-thread invalidation and owner-address reuse can never reuse the
      // old list. The cache retains metadata only, at most 256 x 16 IDs.
      int owner{},other{};std::vector<ImageId> result;unsigned scans{};
      auto collect=[&](const void* identity){result.clear();JStarsImageLookup::CollectRegion<ImageId>(identity,0x100000,4096,result,[&]{++scans;result.push_back(scans);});};
      collect(&owner);collect(&owner);Check(scans==1&&result[0]==1);
      std::thread mutation([]{JStarsImageLookup::InvalidateRegions();});mutation.join();
      collect(&owner);Check(scans==2&&result[0]==2);
      collect(&other);Check(scans==3&&result[0]==3);
      JStarsImageLookup::InvalidateRegions();collect(&owner);Check(scans==4&&result[0]==4);
      const auto overflow=JStarsImageLookup::totals.region_overflows;
      for(unsigned i=0;i<2;++i){result.clear();JStarsImageLookup::CollectRegion<ImageId>(&owner,0x300000,4096,result,[&]{for(unsigned id=1;id<=17;++id)result.push_back(id);});}
      Check(JStarsImageLookup::totals.region_overflows==overflow+2);
    }
    {
      ReferenceCache a;FastCache b;Info request=Texture(0x100000,2<<20);
      PairSeed(a,b,request);Compare(a,b,request);Check(b.page_table.lookups<a.page_table.lookups);
      // Same address and compatible format: preserve last-match ordering.
      auto compatible=request;compatible.pixel_format=11;PairSeed(a,b,compatible);
      Compare(a,b,request,false);Compare(a,b,request,true);
      // Different type must miss unless requested dimensions are 1x1x1.
      auto other=request;other.type=AmdGpu::ImageType::Color3D;PairSeed(a,b,other);Compare(a,b,request);
      request.size={1,1,1};PairSeed(a,b,request);other=request;other.type=AmdGpu::ImageType::Cube;PairSeed(a,b,other);Compare(a,b,request);
      // Resource insufficiency still frees/re-registers via the common tail.
      request.resources={8,2};Compare(a,b,request);Check(std::find_if(a.events.begin(),a.events.end(),[](auto s){return s.starts_with("free:");})!=a.events.end());
      // Unregister and reuse a slot: no remembered image ID can be stale.
      a.FreeImage(1);b.FreeImage(1);auto replacement=Texture(0x300000,4096,20);PairSeed(a,b,replacement);Compare(a,b,replacement);
      auto alias=replacement;alias.guest_address+=256;alias.guest_size=1024;Compare(a,b,alias);
      Compare(a,b,alias); // cached ordered candidate list, native overlap effects
      a.FreeImage(1);b.FreeImage(1);auto reused=Texture(0x900000,4096,20);PairSeed(a,b,reused);
      Compare(a,b,alias); // prior candidate ID was removed/reused
      // Invalid ranges are not admitted by the exact-address prepass.
      auto unaligned=Texture(0x700003,1024);PairSeed(a,b,unaligned);Compare(a,b,unaligned);
      auto tiny=Texture(0x7100ff,1);PairSeed(a,b,tiny);Compare(a,b,tiny);
      auto high=Texture(0x10000010000ULL,1024);PairSeed(a,b,high);Compare(a,b,high);
      auto end40=Texture(0xffffffff00ULL,256);PairSeed(a,b,end40);Compare(a,b,end40);
      auto zero=Texture(0x800000,0);Compare(a,b,zero);
      auto wrap=Texture(std::numeric_limits<VAddr>::max()-7,32);Compare(a,b,wrap);
    }
    std::mt19937 random(0x4a535441);
    for(unsigned round=0;round<5000;++round){
      ReferenceCache a;FastCache b;std::vector<Info>seed;
      for(unsigned i=0;i<12;++i){auto info=Texture(0x100000+(random()%32)*256,256u<<(random()%6),10+random()%14);
        info.resources={uint16_t(1+random()%5),uint16_t(1+random()%3)};
        info.type=AmdGpu::ImageType(random()%3);if(random()%4==0)info.size={1,1,1};seed.push_back(info);PairSeed(a,b,info);}
      auto request=seed[random()%seed.size()];
      switch(random()%8){case 0:request.guest_address+=256;break;case 1:request.guest_size*=2;break;case 2:++request.size.width;break;case 3:request.pixel_format=10+random()%14;break;case 4:request.type=AmdGpu::ImageType(random()%3);break;case 5:request.resources={8,8};break;default:break;}
      const bool exact=random()%2;
      Compare(a,b,request,exact,RenderTarget);Compare(a,b,request,exact,RenderTarget);Compare(a,b,request,random()%2,DepthTarget);
    }
    ReferenceCache a;FastCache b;auto request=Texture(0x100000,64<<20);request.size={4096,4096,1};PairSeed(a,b,request);
    constexpr unsigned repeats=1000;
    auto bench=[&](auto& cache){cache.ClearTrace();auto start=std::chrono::steady_clock::now();for(unsigned i=0;i<repeats;++i){ImageDesc desc{request};cache.FindImage(desc);}return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();};
    auto original_ms=bench(a),candidate_ms=bench(b);
    const auto exact_native_lookups=a.page_table.lookups,exact_candidate_lookups=b.page_table.lookups;
    u64 target_lookups{};
    {
      ReferenceCache native;FastCache cached;
      auto color=Texture(0x200000,8<<20);auto depth=Texture(0x1800000,8<<20,20);
      PairSeed(native,cached,color);PairSeed(native,cached,depth);
      Compare(native,cached,color,false,RenderTarget);
      Compare(native,cached,depth,false,DepthTarget);
      for(unsigned i=0;i<repeats;++i){
        Compare(native,cached,color,false,RenderTarget);target_lookups+=cached.page_table.lookups;
        Compare(native,cached,depth,false,DepthTarget);target_lookups+=cached.page_table.lookups;
      }
      Check(target_lookups==0);
      auto newer=color;newer.pixel_format=11;PairSeed(native,cached,newer);
      Compare(native,cached,color,false,RenderTarget);Check(cached.page_table.lookups==1);
      Compare(native,cached,color,true,RenderTarget);Check(cached.page_table.lookups==1);
      native.FreeImage(1);cached.FreeImage(1);PairSeed(native,cached,Texture(0x7000000));
      Compare(native,cached,color,true,RenderTarget);
      Compare(native,cached,depth,false,DepthTarget);
      depth.resources={8,2};Compare(native,cached,depth,false,DepthTarget);
      Compare(native,cached,depth,false,DepthTarget);Check(cached.page_table.lookups==1);
      Compare(native,cached,depth,false,DepthTarget);Check(cached.page_table.lookups==0);
      auto material=Texture(0x4003000);
      PairSeed(native,cached,material);
      Compare(native,cached,material);Check(cached.page_table.lookups==1);
      for(unsigned i=0;i<50;++i){
        // A separate short-lived resource cannot invalidate a scene target or texture.
        auto transient=Texture(0x4100000+(i%8)*256);
        PairSeed(native,cached,transient);
        Compare(native,cached,depth,false,DepthTarget);Check(cached.page_table.lookups==0);
        Compare(native,cached,material);Check(cached.page_table.lookups==0);
      }
      std::thread mutation([]{JStarsImageLookup::InvalidateTargets();});mutation.join();
      Compare(native,cached,depth,false,DepthTarget);Check(cached.page_table.lookups==1);
    }
    // A stable overlapping subresource never meets the exact-image prepass.
    // Execute the actual adapted FindImage, keeping ResolveOverlap and TouchImage.
    request.guest_address+=256;request.guest_size=32<<20;Compare(a,b,request);
    const auto region_hits=JStarsImageLookup::totals.region_hits;
    const auto region_scans=JStarsImageLookup::totals.region_scans;
    const auto overlap_native_ms=bench(a),overlap_candidate_ms=bench(b);
    Check(JStarsImageLookup::totals.region_hits==region_hits);
    Check(JStarsImageLookup::totals.region_scans==region_scans);
    Check(b.page_table.lookups==a.page_table.lookups+repeats);
    // More than 16 candidates bypasses caching, preserving all native candidates.
    {
      ReferenceCache c;FastCache d;
      for(unsigned i=0;i<18;++i)PairSeed(c,d,Texture(0x100000,65536+i*256));
      auto sub=Texture(0x100100,4096);const auto before=JStarsImageLookup::totals.region_overflows;
      Compare(c,d,sub);Compare(c,d,sub);Check(JStarsImageLookup::totals.region_overflows==before);
    }
    u64 stencil_native_pages{},stencil_candidate_pages{};
    {
        ReferenceCache native;FastCache fast;
        const auto address=VAddr{0x4000000};
        auto depth=Texture(0x100000,3840u*2160u*4);
        depth.size={3840,2160,1};
        depth.stencil_addr=address;depth.stencil_size=3840u*2160u;
        PairSeed(native,fast,depth);
        native.slot_images[1].image_uid=fast.slot_images[1].image_uid=77;
        CompareStencil(native,fast,1,depth); // missing surface uses original allocation
        Check(native.slot_images[2].depth_uid==77);
        auto wrong=Texture(address,depth.stencil_size,21);
        PairSeed(native,fast,wrong);
        auto overlapping=Texture(address-256,depth.stencil_size+256,11);
        PairSeed(native,fast,overlapping);
        auto later=Texture(address+256,depth.stencil_size-256,11);
        PairSeed(native,fast,later);
        auto compatible=Texture(address,depth.stencil_size/2,11);
        PairSeed(native,fast,compatible);
        PairSeed(native,fast,wrong);
        for(unsigned i=0;i<repeats;++i){
            CompareStencil(native,fast,1,depth);
            Check(native.slot_images[6].touched==i+1); // last eligible entry, not the last entry
            stencil_native_pages+=native.page_table.lookups;
            stencil_candidate_pages+=fast.page_table.lookups;
        }
        Check(stencil_native_pages==32*repeats && stencil_candidate_pages==repeats);
        native.FreeImage(6);fast.FreeImage(6);
        CompareStencil(native,fast,1,depth);
        Check(native.slot_images[2].touched==2);
        auto malformed=depth;
        malformed.stencil_addr=depth.guest_address;
        CompareStencil(native,fast,1,malformed);
        Check(native.page_table.lookups==0&&fast.page_table.lookups==0);
        malformed.stencil_addr=0;
        CompareStencil(native,fast,1,malformed);
        auto unaligned=Texture(address+3,1024,11);
        PairSeed(native,fast,unaligned);
        malformed.stencil_addr=unaligned.guest_address;malformed.stencil_size=unaligned.guest_size;
        CompareStencil(native,fast,1,malformed);
        Check(native.page_table.lookups==fast.page_table.lookups);
        const auto near_limit=(VAddr{1}<<40)-256;
        auto high=Texture(near_limit,256,11);
        PairSeed(native,fast,high);
        malformed.stencil_addr=near_limit;malformed.stencil_size=512;
        CompareStencil(native,fast,1,malformed);
        Check(native.page_table.lookups==fast.page_table.lookups);
    }
    std::printf("{\"differential_checks\":%u,\"random_cases\":5000,\"iterations\":%u,\"exact_native_page_lookups\":%llu,\"exact_candidate_page_lookups\":%llu,\"exact_native_ms\":%.3f,\"exact_candidate_ms\":%.3f,\"overlap_native_page_lookups\":%llu,\"overlap_candidate_page_lookups\":%llu,\"overlap_native_ms\":%.3f,\"overlap_candidate_ms\":%.3f,\"hits\":%llu,\"fallbacks\":%llu,\"region_cache_hits\":%llu,\"region_native_scans\":%llu,\"target_repeated_binds\":%u,\"target_repeated_page_lookups\":%llu,\"stencil_native_page_lookups\":%llu,\"stencil_candidate_page_lookups\":%llu,\"game_launched\":false}\n",checks,repeats,(unsigned long long)exact_native_lookups,(unsigned long long)exact_candidate_lookups,original_ms,candidate_ms,(unsigned long long)a.page_table.lookups,(unsigned long long)b.page_table.lookups,overlap_native_ms,overlap_candidate_ms,(unsigned long long)JStarsImageLookup::totals.hits,(unsigned long long)JStarsImageLookup::totals.fallbacks,(unsigned long long)JStarsImageLookup::totals.region_hits,(unsigned long long)JStarsImageLookup::totals.region_scans,2*repeats,(unsigned long long)target_lookups,(unsigned long long)stencil_native_pages,(unsigned long long)stencil_candidate_pages);
}
'''
harness=harness.replace('// NATIVE_HELPERS',native_helpers)
harness=harness.replace('// REFERENCE_FUNCTION',reference.replace('TextureCache::','ReferenceCache::'))
harness=harness.replace('// CANDIDATE_FUNCTION',candidate.replace('TextureCache::','FastCache::'))
harness=harness.replace('// REFERENCE_STENCIL',native_stencil.replace('TextureCache::','ReferenceCache::'))
harness=harness.replace('// CANDIDATE_STENCIL',adapted_stencil.replace('TextureCache::','FastCache::'))
(out/'differential.cpp').write_text(harness)
env=windows_environment();exe=out/'differential.exe'
cmd=[tool('clang-cl',env),'/nologo','/std:c++20','/EHsc','/O2','/I'+str(source),str(out/'differential.cpp'),'/Fe:'+str(exe),'/Fo:'+str(out/'differential.obj')]
r=subprocess.run(cmd,cwd=out,env=env,text=True,capture_output=True);(out/'build.log').write_text(r.stdout+r.stderr)
if r.returncode:raise RuntimeError(r.stdout+r.stderr)
r=subprocess.run([str(exe)],cwd=out,text=True,capture_output=True,timeout=30)
(out/'test.log').write_text(r.stdout+r.stderr)
if r.returncode:raise RuntimeError(str(r.returncode)+' '+r.stdout+r.stderr)
result=json.loads(r.stdout);result['source_preservation_checks']=4
(out/'results.json').write_text(json.dumps(result,indent=2)+'\n')
print(json.dumps(result,indent=2))
