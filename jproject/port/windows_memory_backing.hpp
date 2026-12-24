// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#ifdef _WIN32
#include <windows.h>
#include <memoryapi.h>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace JStarsMemory {
// The unnamed section remains private to this process. Shared writable views
// preserve the aliases used by the normal pagefile-backed path.
inline HANDLE CreateTemporaryBacking(uint64_t size) {
    wchar_t directory[MAX_PATH]{},path[MAX_PATH]{};
    const DWORD length=GetTempPathW(MAX_PATH,directory);
    if(!length)return nullptr;
    if(length>=MAX_PATH){SetLastError(ERROR_BUFFER_OVERFLOW);return nullptr;}
    if(!GetTempFileNameW(directory,L"jre",0,path))return nullptr;
    const HANDLE file=CreateFileW(path,GENERIC_READ|GENERIC_WRITE|GENERIC_EXECUTE|DELETE,
        FILE_SHARE_DELETE,nullptr,TRUNCATE_EXISTING,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
    if(file==INVALID_HANDLE_VALUE){
        const DWORD error=GetLastError();
        DeleteFileW(path);
        SetLastError(error);
        return nullptr;
    }
    const HANDLE mapping=CreateFileMapping2(file,nullptr,FILE_MAP_ALL_ACCESS,
        PAGE_EXECUTE_READWRITE,0,size,nullptr,nullptr,0);
    const DWORD error=mapping?ERROR_SUCCESS:GetLastError();
    CloseHandle(file);
    SetLastError(error);
    return mapping;
}
}
#endif
