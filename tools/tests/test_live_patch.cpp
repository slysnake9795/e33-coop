// The game's startup crash (D75) in small: threads call a function that starts like FName::FName while its first bytes become a jump and back again.
// test_live_patch: with common/live_patch.hpp, must get through. "unsafe": just copies the bytes, as PolyHook did; that one crashes sooner or later.
#include "live_patch.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <thread>

static uint8_t* g_fn = nullptr;

static LONG WINAPI on_crash(EXCEPTION_POINTERS* x)
{
    std::printf("crash 0x%08lX at function+%lld\n", x->ExceptionRecord->ExceptionCode,
                static_cast<long long>(x->ContextRecord->Rip - reinterpret_cast<uint64_t>(g_fn)));
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_EXECUTE_HANDLER;
}

int main(int argc, char** argv)
{
    const bool unsafe = argc > 1 && std::string_view(argv[1]) == "unsafe";
    SetUnhandledExceptionFilter(on_crash);
    auto* page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!page) return 1;
    // x + 1, with FName::FName's first three instructions (10 bytes).
    static const uint8_t code[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xD9, 0x48, 0x8D, 0x43, 0x01,
                                   0x48, 0x8B, 0x5C, 0x24, 0x40, 0x48, 0x83, 0xC4, 0x30, 0x5F, 0xC3};
    constexpr size_t kHead = 10;
    g_fn = page;
    std::memcpy(g_fn, code, sizeof(code));
    // jmp [rip + d] and the address it reads.
    const auto jump = [](uint8_t* out, const uint8_t* at, uint8_t* holder, const uint8_t* to) {
        const auto d = static_cast<int32_t>(holder - (at + 6));
        const auto t = reinterpret_cast<uint64_t>(to);
        out[0] = 0xFF; out[1] = 0x25;
        std::memcpy(out + 2, &d, 4);
        std::memcpy(holder, &t, 8);
    };
    uint8_t* tramp = page + 1024;   // the first instructions again, then back into the function
    std::memcpy(tramp, code, kHead);
    jump(tramp + kHead, tramp + kHead, page + 2048, g_fn + kHead);
    uint8_t hooked[kHead];
    std::memcpy(hooked, code, kHead);
    jump(hooked, g_fn, page + 2056, tramp);
    hooked[8] = 0x66; hooked[9] = 0x90;

    std::atomic<bool> stop{false};
    std::atomic<long long> calls{0}, wrong{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < 3; ++i) threads.emplace_back([&] {
        const auto fn = reinterpret_cast<uint64_t (*)(uint64_t)>(g_fn);
        for (uint64_t n = 0; !stop; ++n) { if (fn(n) != n + 1) ++wrong; if (n % 1024 == 0) calls += 1024; }
    });
    while (calls < 100000) Sleep(1);

    long long writes = 0, busy = 0, waits = 0;
    {
        e33::OtherThreads others;
        const auto t0 = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - t0 < std::chrono::seconds(10)) {
            const uint8_t* to = writes % 2 ? code : hooked;
            if (unsafe) std::memcpy(g_fn, to, kHead);
            else if (!others.copy(reinterpret_cast<uint64_t>(g_fn), to, kHead)) ++busy;
            if (++writes % 100000 == 0 && unsafe) { std::printf("%lld writes\n", writes); std::fflush(stdout); }
        }
        waits = others.waits();
    }
    stop = true;
    for (auto& t : threads) t.join();
    std::printf("%s: %lld writes, %lld calls, %lld wrong results, waited %lld times for a thread inside, %lld written with one inside\n", unsafe ? "unsafe" : "paused", writes, calls.load(), wrong.load(), waits, busy);
    // Without a single wait the test has shown nothing: each of them is a copy that would have hit a thread in the middle of the bytes.
    return wrong || busy || writes < 1000 || (!unsafe && waits == 0) ? 1 : 0;
}
