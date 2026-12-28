// SPDX-License-Identifier: GPL-3.0-or-later
// Loader of the sound worker and Control Center card: sent to elfldr by the core (helper/core.cpp).
// Extracts the card's PNGs, resolves SceShellUI's functions, injects the worker ELF safely
// alongside nexHEN and Dcord, and reports status. From Dcord's control-center/src/parent.cpp.
#include "assets.h"
#include "loader_control.h"
#include "protocol.hpp"
#include "log_rotation.hpp"
#include "shellui_lock.hpp"
#include "stable_shellui_injector.hpp"

#include <ps5/kernel.h>
#include <ps5/nid.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <sys/user.h>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

extern "C" {
extern const unsigned char spot5_worker_blob[];
extern const unsigned int spot5_worker_blob_size;
int overlay_abort_requested = 0;
int sceKernelSetProcessName(const char* name);
const char* pt_trouble(void); // pt.c
}

using namespace spot5_shell;

namespace {

constexpr unsigned kLockWaitMs = 15000;

FILE* g_log = nullptr;
char g_log_path[256];

void note(const char* fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    std::fprintf(stderr, "[shell-loader] %s\n", line);
    g_log = overlay::rotate_log(g_log, g_log_path);
    if (g_log) {
        std::fprintf(g_log, "[shell-loader pid=%d ms=%llu] %s\n", getpid(), (unsigned long long)now_ms(), line);
        std::fflush(g_log);
    }
}

bool find_shellui(Request& r) {
    int mib[] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    std::size_t n = 0;
    if (sysctl(mib, 4, nullptr, &n, nullptr, 0) || !n || n > 16 * 1024 * 1024) return false;
    auto* data = static_cast<unsigned char*>(std::malloc(n));
    if (!data) return false;
    unsigned matches = 0;
    if (!sysctl(mib, 4, data, &n, nullptr, 0)) {
        for (std::size_t at = 0; at + sizeof(kinfo_proc) <= n;) {
            auto* info = reinterpret_cast<kinfo_proc*>(data + at);
            if (info->ki_structsize < int(sizeof(kinfo_proc)) || std::size_t(info->ki_structsize) > n - at) break;
            if (std::strcmp(info->ki_comm, "SceShellUI") == 0) {
                r.pid = info->ki_pid;
                r.epoch = std::uint64_t(info->ki_start.tv_sec) * 1000000ULL + info->ki_start.tv_usec;
                matches++;
            }
            at += info->ki_structsize;
        }
    }
    std::free(data);
    return matches == 1 && r.pid > 1 && r.epoch != 0;
}

bool extract_asset(const spot5_asset& asset) {
    char p[256];
    if (!join_path(p, sizeof p, kParentDir, asset.name)) return false;
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;
    std::size_t off = 0;
    while (off < asset.size) {
        ssize_t w = write(fd, asset.data + off, asset.size - off);
        if (w <= 0) { close(fd); return false; }
        off += std::size_t(w);
    }
    close(fd);
    chmod(p, 0644);
    return true;
}

std::uint64_t resolve_from_handle(pid_t pid, std::uint32_t handle, const char* name) {
    if (!handle) return 0;
    std::uint64_t addr = kernel_dynlib_dlsym(pid, handle, name);
    if (!valid_addr(addr)) {
        char nid[12]{};
        if (nid_encode(name, nid)) addr = kernel_dynlib_resolve(pid, handle, nid);
    }
    return valid_addr(addr) ? addr : 0;
}

bool publish_pool(void* ctx, std::uintptr_t pool, std::size_t size) {
    Request copy = *static_cast<const Request*>(ctx);
    copy.trampoline_pool = pool;
    copy.trampoline_pool_size = size;
    return write_pod(kParentDir, "request.bin", copy);
}

// One load per SceShellUI process: its hooks stay until it ends.
bool already_loaded(const Request& r) {
    Attempt prior{};
    if (!read_pod(kParentDir, "attempt.bin", prior) || prior.signature != kMagic || prior.pid != r.pid || prior.epoch != r.epoch) return false;
    note("REFUSED: already injected into SceShellUI pid=%d epoch=%llu", r.pid, (unsigned long long)r.epoch);
    return true;
}

} // namespace

int main() {
    sceKernelSetProcessName("spot5-shell.elf");
    (void)mkdir("/data/spot5", 0755);
    if (mkdir(kParentDir, 0755) != 0 && errno != EEXIST) return 1;
    chmod(kParentDir, 0755);

    (void)mkdir(kParentLogs, 0700);
    if (join_path(g_log_path, sizeof g_log_path, kParentLogs, "shell-loader.log")) {
        g_log = std::fopen(g_log_path, "a");
    }

    note("START firmware=%08x", kernel_get_fw_version());

    Request r{};
    if (!find_shellui(r)) {
        note("REFUSED: unique SceShellUI process not found");
        return 1;
    }

    if (already_loaded(r)) return 1;

    // The home screen that has just started is still loading: leave it alone for a while.
    // Dcord's loaders come at 15 s and give up when another holds the lock: they go first.
    for (timeval now{}; gettimeofday(&now, nullptr) == 0;) {
        const std::uint64_t up = std::uint64_t(now.tv_sec) * 1000000ULL + now.tv_usec - r.epoch;
        if (up >= 25000000ULL) break; // also when the clock was set back
        usleep(500000);
    }

    unsigned extracted = 0;
    for (unsigned i = 0; i < spot5_asset_count; ++i) {
        if (extract_asset(spot5_assets[i])) extracted++;
        else note("WARN: could not extract %s (errno=%d)", spot5_assets[i].name, errno);
    }
    note("extracted %u/%u assets to %s", extracted, spot5_asset_count, kParentDir);

    std::uint32_t mono = 0, kernel = 0, web = 0, libc = 0, audio = 0;
    if (kernel_dynlib_handle(r.pid, "libmonosgen-2.0.sprx", &mono) || !mono)
        (void)kernel_dynlib_handle(r.pid, "libmonosgen-2.0.0.sprx", &mono);
    (void)kernel_dynlib_handle(r.pid, "libkernel_sys.sprx", &kernel);
    (void)kernel_dynlib_handle(r.pid, "libkernel_web.sprx", &web);
    (void)kernel_dynlib_handle(r.pid, "libSceLibcInternal.sprx", &libc);
    (void)kernel_dynlib_handle(r.pid, "libSceAudioOut.sprx", &audio);

    r.card = 1;
    for (unsigned i = 0; i < FunctionCount; ++i) {
        std::uint32_t from[3] = {mono, 0, 0};
        if (i == TargetMmap || i == TargetMunmap) { from[0] = web; from[1] = libc; from[2] = kernel; }
        else if (i == QueryProtection || i == TargetMprotect) from[0] = kernel;
        else if (i >= AudioOutInit && i <= AudioOutClose) from[0] = audio;
        else if (i >= NetSocket) { from[0] = 0x1; from[1] = 0x2001; } // libkernel, as the injector's own lookups
        for (std::uint32_t h : from)
            if (!r.functions[i]) r.functions[i] = resolve_from_handle(r.pid, h, kSymbols[i]);
        if (r.functions[i] || is_optional(i)) continue;
        if (i >= kCardFunctions) {
            note("REFUSED: missing required symbol %s", kSymbols[i]);
            return 1;
        }
        note("no Control Center card: %s not found", kSymbols[i]);
        r.card = 0;
    }

    // Without the core's word that the card is on: only the thread for the sound, no hooks at all.
    // Turned on later, it comes with the next start of the home screen.
    char on[256];
    if (!join_path(on, sizeof on, kParentDir, "card-on") || access(on, F_OK) != 0) r.card = 0;

    // Somebody else is loading: let them finish, and their Control Center reload settle.
    const std::uint64_t asked = now_ms();
    { overlay::ShelluiLock theirs(kLockWaitMs); }
    if (now_ms() - asked > 200) usleep(3000000);

    overlay::ShelluiLock turn(kLockWaitMs);
    if (turn.result != overlay::ShelluiLock::Result::held) { // never beside another loader
        note("REFUSED: shellui-coord lock %s",
             turn.result == overlay::ShelluiLock::Result::timed_out ? "busy" : "unavailable");
        return 1;
    }

    Request check{};
    if (!find_shellui(check) || check.pid != r.pid || check.epoch != r.epoch) {
        note("REFUSED: SceShellUI identity changed before injection");
        return 1;
    }
    if (already_loaded(r)) return 1; // another loader had the turn before us

    r.token = (now_ms() << 17) ^ std::uint64_t(getpid());
    if (!write_pod(kParentDir, "request.bin", r)) {
        note("FAILED: could not write request.bin");
        return 1;
    }
    Status fresh{}; // Waiting: the core must not take an earlier menu's status for this one
    fresh.token = r.token;
    if (!write_pod(kParentDir, "status.bin", fresh)) {
        note("REFUSED: could not reset status.bin (errno=%d)", errno);
        return 1;
    }
    Attempt a{};
    a.pid = r.pid;
    a.epoch = r.epoch;
    a.token = r.token;
    std::int32_t loads = 0; // the core clears it once a menu stayed, and stops at two
    errno = 0;
    if (!read_pod(kParentDir, "loads.bin", loads) || loads < 0 || loads > 99) loads = errno == ENOENT ? 0 : 1; // there but unreadable: one
    if (!write_pod(kParentDir, "loads.bin", ++loads)) {
        note("REFUSED: could not count this load (errno=%d)", errno);
        return 1;
    }
    if (!write_pod(kParentDir, "attempt.bin", a)) { // without it a second load could follow
        note("REFUSED: could not mark this home screen (errno=%d)", errno);
        return 1;
    }
    note("LOAD pid=%d epoch=%llu token=%llu unproven=%d", r.pid, (unsigned long long)r.epoch, (unsigned long long)r.token, loads);

    auto res = common_fps::ps5::inject_shellui_stable(
        r.pid, spot5_worker_blob, spot5_worker_blob_size,
        common_fps::ps5::StableInjectionMode::StartRendererThread,
        r.epoch, publish_pool, &r);

    note("INJECT pid=%d mapped=%u thread=%u detached=%u restored=%u ended=%u auth=%u unresolved=%u pool=%u first=%s",
         r.pid, res.elf_loaded, res.pthread_create_ok, res.detached,
         res.registers_restored, res.target_ended, res.auth_restored, res.imports_unresolved,
         res.trampoline_pool_ready, res.first_unresolved ? res.first_unresolved : "");
    note("INJECT %s", pt_trouble());

    if (!res.elf_loaded || !res.pthread_create_ok || !res.detached ||
        !res.registers_restored || !res.auth_restored || res.imports_unresolved) {
        turn.release();
        return 1;
    }

    // Hold lock until worker reports Ready/Failed (up to 3s: Dcord's loader waits 5), then
    // release and wait for Reloaded.
    const std::uint64_t deadline = now_ms() + 15000;
    const std::uint64_t lock_deadline = now_ms() + 3000;
    bool saw_ready = false;
    while (now_ms() < deadline) {
        if (now_ms() >= lock_deadline) turn.release();
        Status s{};
        if (read_pod(kParentDir, "status.bin", s) && s.signature == kMagic && s.token == r.token) {
            if (s.state == State::Failed) {
                turn.release();
                note("WORKER FAILED error=%d", s.error_code);
                return 1;
            }
            if (s.state == State::Ready && !saw_ready) {
                saw_ready = true;
                turn.release();
                note("WORKER READY run_script=%d reload_queued=%d",
                     s.run_script_hooked, s.reload_queued);
                if (!s.reload_queued) return 0;
            }
            if (s.state == State::Reloaded) {
                turn.release();
                note("SUCCESS: Control Center (NPXS40003) injected (%d time(s)). Open Control Center (PS button)!",
                     s.control_center_injected);
                return 0;
            }
        }
        usleep(150000);
    }
    turn.release();

    if (saw_ready) {
        note("READY (hooks active; open Control Center or wait for NPXS40003 reload)");
        return 0;
    }
    note("TIMEOUT waiting for worker status; check %s/shell-worker.log", kParentLogs);
    return 1;
}
