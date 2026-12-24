// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "mods.hpp"
#include <iostream>
#include "core/file_sys/fs.h"
#include "common/logging/log.h"
inline int JStarsModFsTest(const std::filesystem::path& root){
    using namespace JStarsMods;
    Require(!fs::exists(root),"fixture directory must be new");fs::create_directories(root/"base/data");fs::create_directories(root/"override/data");
    std::ofstream(root/"base/data/a")<<"original";std::ofstream(root/"base/data/b")<<"fallback";
    std::ofstream(root/"override/data/a")<<"modded";
    Common::Log::Setup("mod-filesystem-test.log");
    Core::FileSys::MntPoints mounts;Core::FileSys::MntPoints::ignore_game_patches=true;
    int passed=0;
    auto check=[&](bool b){Require(b,"upstream filesystem fixture failed at check "+std::to_string(passed+1));++passed;};
    auto read=[&](const char* p){auto b=mounts.ReadFile(p);Require(b.has_value(),"fixture read failed");return std::string(b->begin(),b->end());};
    overlay=root/"override";mounts.Mount(root/"base","/app0",true);
    check(read("/app0/data/a")=="modded");check(read("/app0/data/b")=="fallback");
    check(mounts.Exists("/app0/data/a"));Core::FileSys::FileStat st{};check(mounts.Stat("/app0/data/a",st));
    check(!mounts.Open("/app0/data/a",true));check(!mounts.Open("/app0/data/new",true));
    check(!mounts.Open("/app0/../../outside"));
    int entries=0;mounts.IterateDirectory("/app0/data",[&](const fs::path&,bool is_file){if(is_file)++entries;});check(entries==2);
    mounts.UnmountAll();overlay.clear();mounts.Mount(root/"base","/app0",true);
    check(read("/app0/data/a")=="original");check(read("/app0/data/b")=="fallback");
    std::cout<<"UPSTREAM_FILESYSTEM_CHECKS_PASSED="<<passed<<std::endl;return 0;
}
