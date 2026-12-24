// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include "frame_rate.hpp"
namespace JStarsFrames {
inline std::atomic<bool> capturing{};
inline std::ofstream output;
inline std::mutex mutex;
inline std::chrono::steady_clock::time_point previous;
inline unsigned long long count=0;
inline void Start(const std::filesystem::path& path){
    std::scoped_lock lock(mutex);
    output.open(path,std::ios::out|std::ios::trunc);
    if(!output)throw std::runtime_error("Cannot create presentation diagnostic CSV");
    output<<"frame,steady_ns,host_present_interval_ms,engine_hz,integer_hz,outer_loop_count,vblank_tick_count,last_interval,opening_movie\n";previous={};count=0;
    capturing.store(true,std::memory_order_release);
}
inline void Present(){
    if(!capturing.load(std::memory_order_acquire))return;
    std::scoped_lock lock(mutex);if(!output)return;
    auto now=std::chrono::steady_clock::now();
    output<<++count<<','<<std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count()<<',';
    if(previous.time_since_epoch().count())output<<std::chrono::duration<double,std::milli>(now-previous).count();
    JStarsRate::Snapshot s;
    if(JStarsRate::Sample(s))output<<','<<s.engine_hz<<','<<s.integer_hz<<','<<s.outer_loops<<','<<s.vblank_ticks<<','<<s.last_interval;
    else output<<",,,,,";
    output<<','<<JStarsRate::movie_active.load()<<'\n';previous=now;if(count%30==0)output.flush();
}
}
