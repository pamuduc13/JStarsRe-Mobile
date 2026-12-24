"""Replace only the pinned Windows AccurateSleep backend; preserve timer arithmetic."""
from pathlib import Path

def adapt_thread(text):
    # The generated source lives outside src/common; preserve its local include.
    text=text.replace('#include "ntapi.h"','#include "common/ntapi.h"')
    original='''    const auto begin_sleep = std::chrono::high_resolution_clock::now();

    LARGE_INTEGER interval{
        .QuadPart = -1 * (duration.count() / 100u),
    };
    HANDLE timer = ::CreateWaitableTimer(NULL, TRUE, NULL);
    SetWaitableTimer(timer, &interval, 0, NULL, NULL, 0);
    const auto ret = WaitForSingleObjectEx(timer, INFINITE, interruptible);
    ::CloseHandle(timer);

    if (remaining) {
        const auto end_sleep = std::chrono::high_resolution_clock::now();
        const auto sleep_time = end_sleep - begin_sleep;
        *remaining = duration > sleep_time ? duration - sleep_time : std::chrono::nanoseconds(0);
    }
    return ret == WAIT_OBJECT_0;'''
    if text.count(original)!=1:raise RuntimeError('Pinned Windows AccurateSleep backend changed')
    header=Path(__file__).with_name('windows_accurate_sleep.hpp').as_posix()
    return '#ifdef _WIN32\n#include "'+header+'"\n#endif\n'+text.replace(original,
        '    return JStarsWindowsTiming::Sleep(duration, remaining, interruptible);')
