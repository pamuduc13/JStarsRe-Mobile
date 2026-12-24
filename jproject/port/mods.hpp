// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace JStarsMods {
namespace fs=std::filesystem;
using Json=nlohmann::json;
inline constexpr char Hash[]="d43b7b5db10b5808c06691b27ef0ce1b5d27da6b1e07d811db5bea125ceaed54";
inline void Require(bool ok,const std::string& message){if(!ok)throw std::runtime_error("J-Stars mods: "+message);}
inline std::string Lower(std::string s){for(auto& c:s)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));return s;}
inline Json ReadJson(const fs::path& path){
    Require(fs::is_regular_file(path)&&fs::file_size(path)<=1024*1024,"missing/oversized JSON: "+path.string());
    std::ifstream f(path);Require(bool(f),"cannot read JSON");return Json::parse(f);
}
inline bool Id(const std::string& s){return !s.empty()&&s.size()<=64&&std::all_of(s.begin(),s.end(),[](char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_';});}
inline fs::path Relative(const std::string& s){
    Require(!s.empty()&&s.size()<240&&s.find_first_of("\\:")==std::string::npos&&s.find("//")==std::string::npos&&std::none_of(s.begin(),s.end(),[](unsigned char c){return c<32;}),"unsafe relative path");
    fs::path p=fs::u8path(s);Require(!p.is_absolute()&&!p.has_root_path(),"absolute path rejected");
    for(auto& part:p){auto a=part.string();auto base=Lower(a.substr(0,a.find('.')));
        Require(!a.empty()&&a!="."&&a!=".."&&a.back()!='.'&&a.back()!=' ',"unsafe path component");
        Require(a.find_first_of("*?\"<>|") == std::string::npos,"invalid path component");
        Require(base!="con"&&base!="prn"&&base!="aux"&&base!="nul"&&!(base.size()==4&&(base.starts_with("com")||base.starts_with("lpt"))&&base[3]>='0'&&base[3]<='9'),"device name rejected");
    }return p;
}
inline fs::path SafeFile(const fs::path& root,const std::string& relative){
    auto p=fs::absolute(root).lexically_normal();
    auto verify=[](const fs::path& q){auto a=GetFileAttributesW(q.c_str());Require(a!=INVALID_FILE_ATTRIBUTES&&!(a&FILE_ATTRIBUTE_REPARSE_POINT),"missing or reparse-point resource: "+q.string());};
    // Reject junctions/symlinks in the root ancestry as well as its children.
    for(auto q=p;!q.empty()&&q!=q.parent_path();q=q.parent_path())verify(q);
    for(auto& part:Relative(relative)){p/=part;verify(p);}
    Require(fs::is_regular_file(p),"resource is not a file");std::ifstream f(p,std::ios::binary);Require(bool(f),"inaccessible resource");return p;
}
inline std::vector<unsigned char> Hex(const std::string& s){
    Require(!s.empty()&&s.size()<=8192&&s.size()%2==0,"invalid patch byte count");std::vector<unsigned char>b;
    auto digit=[](char c)->int{if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;};
    for(size_t i=0;i<s.size();i+=2){int a=digit(s[i]),d=digit(s[i+1]);Require(a>=0&&d>=0,"invalid hex bytes");b.push_back(static_cast<unsigned char>(a*16+d));}return b;
}
struct Patch {std::string owner;size_t rva;std::vector<unsigned char> before,after;};
struct Override {std::string owner,target;fs::path source;};
struct Plan {std::vector<std::string> order;std::vector<Patch> patches;std::vector<Override> files;};
inline Plan Load(const fs::path& config){
    Plan out;if(config.empty())return out;auto c=ReadJson(config);Require(c.at("schema")==1,"config schema mismatch");
    auto enabled=c.at("enabled").get<std::vector<std::string>>();Require(enabled.size()<=128,"too many mods");
    std::map<std::string,Json> mods;std::map<std::string,fs::path> roots;
    for(auto& rel:enabled){auto path=SafeFile(config.parent_path(),rel);auto m=ReadJson(path);auto id=m.at("id").get<std::string>();
        Require(m.at("schema")==1&&Id(id),"invalid manifest schema/ID");Require(m.at("version").is_string()&&!m.at("version").get<std::string>().empty(),"missing mod version");
        auto t=m.at("target");Require(t.at("title_id")=="CUSA01593"&&t.at("app_version")=="01.02"&&t.at("sha256")==Hash,"executable identity mismatch: "+id);
        Require(mods.emplace(id,m).second,"duplicate mod ID: "+id);roots[id]=path.parent_path();
    }
    std::map<std::string,int> marks;std::function<void(const std::string&)> visit=[&](const std::string& id){
        Require(mods.contains(id),"missing dependency: "+id);Require(marks[id]!=1,"dependency cycle: "+id);if(marks[id]==2)return;marks[id]=1;
        auto deps=mods[id].value("requires",std::vector<std::string>{});std::sort(deps.begin(),deps.end());for(auto& d:deps)visit(d);
        for(auto& conflict:mods[id].value("conflicts",std::vector<std::string>{}))Require(!mods.contains(conflict),"conflicting mods: "+id+" / "+conflict);
        marks[id]=2;out.order.push_back(id);
    };
    for(auto& [id,m]:mods)visit(id);
    std::set<std::string> targets;
    for(auto& id:out.order){auto& m=mods[id];
        for(auto& p:m.value("patches",Json::array())){
            Require(p.at("module")=="eboot.bin"&&p.at("feature").is_string()&&!p.at("feature").get<std::string>().empty(),"patch requires eboot.bin module and semantic feature");
            Require(p.at("rva").is_number_unsigned(),"RVA must be an unsigned JSON integer");
            auto r=p.at("rva").get<uint64_t>();Require(r<=SIZE_MAX,"RVA overflow");
            Patch v{id,static_cast<size_t>(r),Hex(p.at("expected")),Hex(p.at("replacement"))};
            Require(v.before.size()==v.after.size()&&v.rva<=SIZE_MAX-v.before.size(),"patch length/overflow");out.patches.push_back(std::move(v));
        }
        for(auto& f:m.value("overrides",Json::array())){
            auto name=f.at("path").get<std::string>();auto path=Relative(name);
            Require(path.begin()->string()=="data"&&std::distance(path.begin(),path.end())>1,"overrides limited to data/ assets");
            name=path.generic_string();Require(targets.insert(Lower(name)).second,"duplicate override target: "+name);
            out.files.push_back({id,name,SafeFile(roots[id],f.at("source"))});
        }
    }
    Require(out.patches.size()<=1024&&out.files.size()<=4096,"mod plan too large");
    std::sort(out.patches.begin(),out.patches.end(),[](auto&a,auto&b){return a.rva<b.rva;});
    for(size_t i=1;i<out.patches.size();++i)Require(out.patches[i-1].rva+out.patches[i-1].before.size()<=out.patches[i].rva,"overlapping patches");
    return out;
}

// A pre-entry byte transaction, not a live hook/trampoline installer. The caller
// supplies authoritative executable segments from the existing loader.
class Transaction {
    struct Protection {void* address;size_t size;DWORD flags;};
    struct Saved {unsigned char* address;std::vector<unsigned char> before,after;std::vector<Protection> protections;};
    std::vector<Saved> saved;
    static void Restore(const Saved& p){for(auto& q:p.protections){DWORD ignored{};Require(VirtualProtect(q.address,q.size,q.flags,&ignored)!=0,"cannot restore original transaction permissions");}}
    static void Write(unsigned char* at,const std::vector<unsigned char>& bytes){
        // Protect each homogeneous VirtualQuery region separately, restoring its
        // exact protection before returning. Never leave an executable page RWX.
        size_t offset=0;
        while(offset<bytes.size()){
            MEMORY_BASIC_INFORMATION q{};Require(VirtualQuery(at+offset,&q,sizeof(q))==sizeof(q),"memory query failed");
            size_t n=std::min(bytes.size()-offset,reinterpret_cast<uintptr_t>(q.BaseAddress)+q.RegionSize-reinterpret_cast<uintptr_t>(at+offset));
            DWORD old{},ignored{};Require(VirtualProtect(at+offset,n,PAGE_READWRITE,&old)!=0,"write permission denied");
            std::memcpy(at+offset,bytes.data()+offset,n);
            Require(VirtualProtect(at+offset,n,old,&ignored)!=0,"cannot restore memory permissions");offset+=n;
        }
        Require(FlushInstructionCache(GetCurrentProcess(),at,bytes.size())!=0,"instruction cache flush failed");
        Require(std::memcmp(at,bytes.data(),bytes.size())==0,"patch write verification failed");
    }
public:
    void Apply(uintptr_t base,size_t size,const std::vector<std::pair<uintptr_t,size_t>>& executable,const std::vector<Patch>& patches,int fail_after=-1){
        Require(saved.empty(),"transaction already active");std::vector<Saved> prepared;size_t last=0;bool first=true;
        for(auto& p:patches){Require(p.before.size()==p.after.size()&&!p.before.empty(),"invalid transaction bytes");Require(p.rva<=size&&p.before.size()<=size-p.rva&&base<=UINTPTR_MAX-p.rva,"patch outside module");
            Require(first||last<=p.rva,"overlap/unsorted patch transaction");first=false;last=p.rva+p.before.size();
            auto at=base+p.rva;Require(at<=UINTPTR_MAX-p.before.size(),"address overflow");bool inside=false;
            for(auto [a,n]:executable)if(at>=a&&at-a<=n&&p.before.size()<=n-(at-a))inside=true;
            Require(inside,"patch outside executable segment");
            std::vector<Protection> protections;
            for(size_t off=0;off<p.before.size();){MEMORY_BASIC_INFORMATION q{};Require(VirtualQuery(reinterpret_cast<void*>(at+off),&q,sizeof(q))==sizeof(q)&&q.State==MEM_COMMIT&&!(q.Protect&(PAGE_GUARD|PAGE_NOACCESS)),"inaccessible patch memory");
                Require((q.Protect&0xff)==PAGE_EXECUTE_READ||(q.Protect&0xff)==PAGE_EXECUTE_READWRITE||(q.Protect&0xff)==PAGE_EXECUTE_WRITECOPY,"patch memory is not readable executable memory");
                auto n=std::min(p.before.size()-off,reinterpret_cast<uintptr_t>(q.BaseAddress)+q.RegionSize-(at+off));protections.push_back({reinterpret_cast<void*>(at+off),n,q.Protect});off+=n;}
            Require(p.before.size()==p.after.size()&&!p.before.empty(),"invalid transaction bytes");
            Require(std::memcmp(reinterpret_cast<void*>(at),p.before.data(),p.before.size())==0,"expected bytes mismatch: "+p.owner);
            prepared.push_back({reinterpret_cast<unsigned char*>(at),p.before,p.after,std::move(protections)});
        }
        try{for(auto& p:prepared){saved.push_back(p);Write(p.address,p.after);if(fail_after>=0&&static_cast<int>(saved.size())==fail_after)throw std::runtime_error("injected fixture transaction failure");}}
        catch(...){Rollback();throw;}
    }
    void Rollback(){for(auto p=saved.rbegin();p!=saved.rend();++p){try{Write(p->address,p->before);}catch(...){Restore(*p);throw;}Restore(*p);}saved.clear();}
    size_t Count()const{return saved.size();}
};
inline Plan plan;
inline Transaction transaction;
inline fs::path overlay;
inline void Snapshot(const fs::path& source,const fs::path& destination){
    // Hold a read-only handle with no write/delete sharing while copying, and
    // verify its resolved path; a junction swap cannot redirect the read.
    HANDLE h=CreateFileW(source.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    Require(h!=INVALID_HANDLE_VALUE,"cannot lock override source");
    struct Close {HANDLE h;~Close(){CloseHandle(h);}} close{h};
    FILE_ATTRIBUTE_TAG_INFO tag{};Require(GetFileInformationByHandleEx(h,FileAttributeTagInfo,&tag,sizeof(tag))&&!(tag.FileAttributes&FILE_ATTRIBUTE_REPARSE_POINT),"reparse source rejected");
    std::vector<wchar_t> name(32768);DWORD n=GetFinalPathNameByHandleW(h,name.data(),static_cast<DWORD>(name.size()),FILE_NAME_NORMALIZED);
    Require(n>0&&n<name.size(),"cannot resolve override handle");
    auto expected=L"\\\\?\\"+fs::absolute(source).lexically_normal().wstring();
    Require(_wcsicmp(expected.c_str(),name.data())==0,"override handle escaped admitted path");
    Require(!fs::exists(destination),"snapshot destination already exists");
    std::ofstream out(destination,std::ios::binary);Require(bool(out),"cannot create override snapshot");std::vector<char> block(1024*1024);
    for(;;){DWORD got{};Require(ReadFile(h,block.data(),static_cast<DWORD>(block.size()),&got,nullptr)!=0,"override read failed");if(!got)break;out.write(block.data(),got);Require(bool(out),"override snapshot write failed");}
    out.flush();Require(bool(out),"override snapshot flush failed");
}
inline void Configure(const fs::path& config,const fs::path& session){
    plan=Load(config);overlay.clear();
    if(!plan.files.empty()){
        overlay=session/"asset-overrides";Require(!fs::exists(overlay),"override snapshot already exists");fs::create_directories(overlay);
        for(auto& f:plan.files){auto out=overlay/Relative(f.target);fs::create_directories(out.parent_path());Snapshot(f.source,out);}
    }
}
inline void Apply(uintptr_t base,size_t size,const std::vector<std::pair<uintptr_t,size_t>>& executable){transaction.Apply(base,size,executable,plan.patches);}
inline fs::path Overlay(){return overlay;}
}
