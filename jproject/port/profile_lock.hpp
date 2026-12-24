// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <filesystem>
#include <stdexcept>
// The launcher owns byte 0; the game owns byte 1. A surviving game still
// protects its saves if the Python launcher is closed or crashes.
class JStarsProfileLock {
    HANDLE file=INVALID_HANDLE_VALUE;
    OVERLAPPED range{};
public:
    explicit JStarsProfileLock(const std::filesystem::path& profile){
        file=CreateFileW((profile/"session.lock").c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE)throw std::runtime_error("Cannot open save profile lock");
        range.Offset=1;
        if(!LockFileEx(file,LOCKFILE_EXCLUSIVE_LOCK|LOCKFILE_FAIL_IMMEDIATELY,0,1,0,&range)){
            CloseHandle(file);file=INVALID_HANDLE_VALUE;throw std::runtime_error("A game is already using this save profile");
        }
    }
    JStarsProfileLock(const JStarsProfileLock&)=delete;
    ~JStarsProfileLock(){if(file!=INVALID_HANDLE_VALUE){UnlockFileEx(file,0,1,0,&range);CloseHandle(file);}}
};
