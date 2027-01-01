#pragma once
// Overwrites the start of a function that other threads may be running at this very moment (D75).
// UE4SS hooks the game's functions while the game starts. Its hook library (PolyHook) just copied its jump over the first instructions, so a thread that
// was between two of them went on in the middle of the jump: the game closed in its first seconds. Here all other threads are paused for the copy, and
// only once none of them stands inside the bytes. cmake/patch_polyhook.cmake puts this into PolyHook.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>

#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace e33 {

class OtherThreads {
public:
    OtherThreads()
    {
        const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap == INVALID_HANDLE_VALUE) return;
        THREADENTRY32 e{};
        e.dwSize = sizeof(e);
        for (BOOL ok = Thread32First(snap, &e); ok; ok = Thread32Next(snap, &e)) {
            if (e.th32OwnerProcessID != GetCurrentProcessId() || e.th32ThreadID == GetCurrentThreadId()) continue;
            if (HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, e.th32ThreadID)) threads_.push_back({t, false});
        }
        CloseHandle(snap);
    }
    ~OtherThreads() { for (auto& t : threads_) CloseHandle(t.handle); }
    OtherThreads(const OtherThreads&) = delete;
    OtherThreads& operator=(const OtherThreads&) = delete;

    // Copies size bytes to dest, which must be writable. True if no thread stood inside them; after about a second of trying it copies anyway, as PolyHook did.
    bool copy(uint64_t dest, const uint8_t* bytes, size_t size)
    {
        static std::mutex one_at_a_time;   // two threads that pause each other would both stay paused
        const std::lock_guard lock(one_at_a_time);
        for (int i = 0;; ++i) {
            // From here to resume() nothing may take a lock (no heap, no log): a paused thread could hold it.
            const bool free = pause(dest, size);
            const bool write = free || i >= 500;
            if (write) std::memcpy(reinterpret_cast<void*>(dest), bytes, size);
            resume();
            if (write) {
                FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(dest), size);
                return free;
            }
            ++waits_;
            Sleep(1);
        }
    }

    // How often a thread stood inside the bytes, and the copy had to wait for it.
    long long waits() const { return waits_; }

private:
    long long waits_ = 0;
    struct Thread { HANDLE handle; bool paused; };
    std::vector<Thread> threads_;

    bool pause(uint64_t dest, size_t size)
    {
        bool free = true;
        for (auto& t : threads_) {
            t.paused = SuspendThread(t.handle) != static_cast<DWORD>(-1);
            if (!t.paused) continue;
            CONTEXT c{};
            c.ContextFlags = CONTEXT_CONTROL;
            // Also what makes sure that the thread has really stopped: SuspendThread only asks for it. At dest itself nothing has run yet, that is fine.
            if (GetThreadContext(t.handle, &c) && c.Rip > dest && c.Rip < dest + size) free = false;
        }
        return free;
    }
    void resume()
    {
        for (auto& t : threads_) if (t.paused) { ResumeThread(t.handle); t.paused = false; }
    }
};

// Instead of PolyHook's ZydisDisassembler::writeEncoding(insts) for the function [start, start + size). What lies elsewhere (the jump's address) is written first.
template <class Insts>
void live_write(const Insts& insts, uint64_t start, size_t size)
{
    const auto* now = reinterpret_cast<const uint8_t*>(start);
    std::vector<uint8_t> bytes(now, now + size);
    for (const auto& i : insts) {
        const uint64_t at = i.getAddress();
        if (at >= start && at + i.size() <= start + size) std::memcpy(bytes.data() + (at - start), i.getBytes().data(), i.size());
        else std::memcpy(reinterpret_cast<void*>(at), i.getBytes().data(), i.size());
    }
    OtherThreads().copy(start, bytes.data(), size);
}

} // namespace e33
