#include "platform.h"
#include "fatal.h"
#include "nand_recover.h"
#include <aurora/thread_role.hpp>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/appmgr.h>
#ifdef MH3_PGO_GENERATE
#include <psp2/io/fcntl.h>
#include <atomic>
#endif
#include <csignal>
#include <cstdio>
#include <unwind.h>
#include <algorithm>
#include <cstdlib>
#include <string>
#include <string_view>
#include <stdexcept>
#include <vector>

// All allocations in this heap are committed by newlib at startup. Guest RAM
// and GXM buffers have separate bounded memblocks; leave room for them within
// the retail main-memory budget (with 112 MiB a retail Vita still had 62 MiB of
// main RAM free in the field; the model converter's ~30 MiB workspace takes
// its own block of that from the first model conversion on).
extern "C" {
unsigned int _newlib_heap_size_user = 128 * 1024 * 1024;
unsigned int _pthread_stack_default_user = 1024 * 1024;
unsigned int _sceUserMainThreadStackSize = 2 * 1024 * 1024;
}

namespace {
_Unwind_Reason_Code PrintFrame(_Unwind_Context* context, void* count) {
    sceClibPrintf("MH3 abort:   pc 0x%08X\n", unsigned(_Unwind_GetIP(context)));
    return ++*static_cast<int*>(count) < 32 ? _URC_NO_REASON : _URC_END_OF_STACK;
}

// abort() on a thread that reports nothing itself (libstdc++ without
// exceptions aborts on a std::system_error with no message): the thread and
// its stack, through the kernel's TTY rather than the C library's streams.
// Then abort goes on (raise again, without this handler).
void ReportAbort(int) {
    SceKernelThreadInfo info{};
    info.size = sizeof(info);
    const SceUID thread = sceKernelGetThreadId();
    sceKernelGetThreadInfo(thread, &info);
    sceClibPrintf("MH3 abort on thread %s (0x%08X), stack 0x%08X+0x%X\n", info.name, unsigned(thread), unsigned(uintptr_t(info.stack)), unsigned(info.stackSize));
    int frames = 0;
    _Unwind_Backtrace(PrintFrame, &frames);
    std::signal(SIGABRT, SIG_DFL);
}

#ifdef MH3_PGO_GENERATE
extern "C" {
uint64_t __llvm_profile_get_size_for_buffer(void);
int __llvm_profile_write_buffer(char* buffer);
}

std::atomic<uint64_t> pgoReadyTime{0};
uint64_t pgoStartTime = 0;

void DumpVitaPgoProfileAndExit(const char* path) {
    const uint64_t size = __llvm_profile_get_size_for_buffer();
    if (!size) {
        std::fprintf(stderr, "MH3 pgo: empty profile buffer\n");
        sceKernelExitProcess(1);
    }

    const unsigned aligned = unsigned((size + 0xFFFu) & ~uint64_t(0xFFFu));
    const SceUID block = sceKernelAllocMemBlock("mh3-pgo", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, aligned, nullptr);
    void* base = nullptr;
    if (block < 0 || sceKernelGetMemBlockBase(block, &base) < 0 || !base) {
        std::fprintf(stderr, "MH3 pgo: failed to allocate %lu bytes (block 0x%08x)\n", static_cast<unsigned long>(aligned), unsigned(block));
        sceKernelExitProcess(1);
    }

    const int rc = __llvm_profile_write_buffer(static_cast<char*>(base));
    if (rc != 0) {
        std::fprintf(stderr, "MH3 pgo: __llvm_profile_write_buffer failed (%d)\n", rc);
        sceKernelFreeMemBlock(block);
        sceKernelExitProcess(1);
    }

    const SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0) {
        std::fprintf(stderr, "MH3 pgo: sceIoOpen(%s) failed (0x%08x)\n", path, unsigned(fd));
        sceKernelFreeMemBlock(block);
        sceKernelExitProcess(1);
    }

    const char* bytes = static_cast<const char*>(base);
    uint64_t written = 0;
    while (written < size) {
        const unsigned chunk = unsigned(std::min<uint64_t>(size - written, 256u * 1024u));
        const int n = sceIoWrite(fd, bytes + written, chunk);
        if (n <= 0) {
            std::fprintf(stderr, "MH3 pgo: sceIoWrite(%s) failed at %lu/%lu (%d)\n", path, static_cast<unsigned long>(written), static_cast<unsigned long>(size), n);
            sceIoClose(fd);
            sceKernelFreeMemBlock(block);
            sceKernelExitProcess(1);
        }
        written += uint64_t(n);
    }

    sceIoClose(fd);
    sceKernelFreeMemBlock(block);
    std::fprintf(stderr, "MH3 pgo: wrote %s (%lu bytes)\n", path, static_cast<unsigned long>(written));
    std::fflush(stderr);
    sceKernelExitProcess(0);
}

void TickVitaPgo(uint64_t now) {
    const char* outPath = std::getenv("MH3_PGO_OUT");
    if (!outPath || !*outPath)
        return;

    if (!pgoStartTime)
        pgoStartTime = now;

    const char* secsEnv = std::getenv("MH3_PGO_SECONDS");
    const uint64_t activeUs = uint64_t(secsEnv && *secsEnv ? std::strtoul(secsEnv, nullptr, 10) : 20ul) * 1000000ull;
    const char* maxEnv = std::getenv("MH3_PGO_MAX_SECONDS");
    const uint64_t maxUs = uint64_t(maxEnv && *maxEnv ? std::strtoul(maxEnv, nullptr, 10) : 150ul) * 1000000ull;
    const char* immediateEnv = std::getenv("MH3_PGO_IMMEDIATE");
    if (immediateEnv && *immediateEnv && *immediateEnv != '0') {
        uint64_t expected = 0;
        pgoReadyTime.compare_exchange_strong(expected, now, std::memory_order_relaxed);
    }

    const uint64_t readyAt = pgoReadyTime.load(std::memory_order_relaxed);
    if ((readyAt && now >= readyAt && now - readyAt >= activeUs) || (now - pgoStartTime >= maxUs))
        DumpVitaPgoProfileAndExit(outPath);
}
#endif
} // namespace

#ifdef MH3_PGO_GENERATE
void NotifyVitaPgoSceneReady() {
    uint64_t expected = 0;
    const uint64_t now = sceKernelGetProcessTimeWide();
    if (pgoReadyTime.compare_exchange_strong(expected, now, std::memory_order_relaxed))
        std::fprintf(stderr, "MH3 pgo: scene ready\n");
}
#endif

void InitializeVitaPlatform(int& argc, char**& argv) {
    aurora::pin_current_thread(aurora::ThreadRole::Game);
    std::signal(SIGABRT, ReportAbort);

    // SceAppMgr supplies an empty argv[0], the SELF path and its own options.
    // Preserve the game's option/value pairs and give the shared parser a
    // conventional argv[0].
    static char program[] = "MH3";
    static std::vector<char*> arguments;
    arguments = {program};

    for (int i = 0; i < argc; ++i) {
        if (!argv[i] || !argv[i][0])
            continue;

        const std::string_view value(argv[i]);

        if (value.ends_with("eboot.bin")) {
            arguments[0] = argv[i];
            continue;
        }

        bool launchOption = false;

        for (const char* option : {"-budget", "-memsize", "-phcontmemsize", "-la_type", "-titleid", "-param", "-exit_to"}) {
            if (value == option) {
                launchOption = true;
                ++i;
                break;
            }
        }

        if (launchOption || value == "-livearea_off" || value == "-nonsuspendable" || value == "-usecdlg")
            continue;

        if (const size_t eq = value.find('='); eq != std::string_view::npos && value.starts_with("MH3_")) {
            const std::string key(value.substr(0, eq));
            const std::string val(value.substr(eq + 1));
            setenv(key.c_str(), val.c_str(), 1);
            continue;
        }

        arguments.push_back(argv[i]);
    }

    argc = arguments.size();
    arguments.push_back(nullptr);
    argv = arguments.data();
    setenv("MH3_DISC_DIR", "ux0:/data/mh3-wii", 0);
    setenv("MH3_USER_DIR", "ux0:/data/mh3-wii/saves", 0);
#ifdef MH3_DEVELOPMENT
    // The log goes to the Vita's TTY, whole lines.
    std::setvbuf(stderr, nullptr, _IOLBF, 1024);
    std::fprintf(stderr, "MH3 Vita: main thread core 2, heap 112 MiB, argv0=%s\n", argc ? argv[0] : "");

    for (int i = 1; i < argc; ++i)
        std::fprintf(stderr, "MH3 Vita: argv[%d]=%s\n", i, argv[i]);

    SceKernelFreeMemorySizeInfo memory{};
    memory.size = sizeof(memory);

    if (sceKernelGetFreeMemorySize(&memory) >= 0)
        std::fprintf(stderr, "MH3 Vita: free main %.2f MiB, CDRAM %.2f MiB, phycont %.2f MiB before guest RAM\n", memory.size_user / 1048576.0, memory.size_cdram / 1048576.0,
                     memory.size_phycont / 1048576.0);
#else
    (void)argc;
    (void)argv;
#endif
    // Before the launcher lists saves or a quest launch reads one.
    RecoverNandSaves();

    // The highest clocks ScePower offers.
    const int armClock = scePowerSetArmClockFrequency(444);
    const int busClock = scePowerSetBusClockFrequency(222);
    const int gpuClock = scePowerSetGpuClockFrequency(222);
    const int xbarClock = scePowerSetGpuXbarClockFrequency(166);
    std::fprintf(stderr, "MH3 Vita clocks: CPU %d, bus %d, GPU %d, crossbar %d MHz (set %d/%d/%d/%d)\n", scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency(),
                 scePowerGetGpuXbarClockFrequency(), armClock, busClock, gpuClock, xbarClock);
    ReportVitaMemory();
}

void ReportVitaMemory() {
    static uint64_t last = 0, peakMain = 0, peakCdram = 0, peakPhycont = 0;
    const uint64_t now = sceKernelGetProcessTimeWide();

    if (last && now - last < 1000000)
        return;

    last = now;
#ifdef MH3_PGO_GENERATE
    TickVitaPgo(now);
#endif
    static bool budgetAvailable = true;

    if (budgetAvailable) {
        SceAppMgrBudgetInfo info{};
        info.size = sizeof(info);
        const int result = sceAppMgrGetBudgetInfo(&info);

        if (result >= 0 && info.total_user_rw_mem && info.free_user_rw <= info.total_user_rw_mem && info.free_extra_mem <= info.total_extra_mem && info.free_cdram_mem <= info.total_cdram_mem &&
            info.free_phycont_mem <= info.total_phycont_mem) {
            const uint64_t main = uint64_t(info.total_user_rw_mem) - info.free_user_rw + uint64_t(info.total_extra_mem) - info.free_extra_mem;
            peakMain = std::max(peakMain, main);
            const uint64_t cdram = uint64_t(info.total_cdram_mem) - info.free_cdram_mem;
            const uint64_t phycont = uint64_t(info.total_phycont_mem) - info.free_phycont_mem;
            peakCdram = std::max(peakCdram, cdram);
            peakPhycont = std::max(peakPhycont, phycont);
            std::fprintf(stderr, "MH3 Vita budget: main %.2f MiB, sampled peak %.2f MiB; CDRAM %.2f MiB, sampled peak %.2f MiB; phycont %.2f MiB, sampled peak %.2f MiB\n", main / 1048576.0,
                         peakMain / 1048576.0, cdram / 1048576.0, peakCdram / 1048576.0, phycont / 1048576.0, peakPhycont / 1048576.0);
#ifndef MH3_PGO_GENERATE
            if (main >= 365000000)
                MH3_THROW(std::runtime_error("Vita main RAM exceeds the 365 MB port limit"));
#endif

            return;
        }

        budgetAvailable = false;
        std::fprintf(stderr, "MH3 Vita: per-app budget unavailable (0x%08x); reporting free partitions only\n", unsigned(result));
    }

    SceKernelFreeMemorySizeInfo memory{};
    memory.size = sizeof(memory);

    if (sceKernelGetFreeMemorySize(&memory) >= 0)
        std::fprintf(stderr, "MH3 Vita free: main %.2f MiB, CDRAM %.2f MiB, phycont %.2f MiB\n", memory.size_user / 1048576.0, memory.size_cdram / 1048576.0, memory.size_phycont / 1048576.0);
}
