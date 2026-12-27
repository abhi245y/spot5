// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace spot5_shell {

constexpr std::uint64_t kMagic = 0x53504F5435534832ULL; // "SPOT5SH2"
constexpr std::uint32_t kVersion = 1;

constexpr const char* kParentDir = "/data/spot5/shell";
constexpr const char* kWorkerDir = "/user/data/spot5/shell";
// The logs people send with a report: menu-loader.log, menu-worker.log and their .prev.log.
constexpr const char* kParentLogs = "/data/spot5/logs";
constexpr const char* kWorkerLogs = "/user/data/spot5/logs";

enum Function : unsigned {
    RootDomain = 0,
    ThreadAttach,
    ThreadDetach,
    AssemblyOpen,
    AssemblyImage,
    ClassFromName,
    ClassParent,
    ClassProperty,
    PropertyGetter,
    MethodFromName,
    CompileMethod,
    RuntimeInvoke,
    StringNew,
    StringToUtf8,
    MonoFree,
    ObjectClass,
    ObjectToString,
    QueryProtection,
    TargetMprotect,
    TargetMmap,
    TargetMunmap,
    GcNew,
    GcTarget,
    GcFree,
    // Sound and sockets. By address like the rest: an import SceShellUI lacks would stop the load.
    AudioOutInit,
    AudioOutOpen,
    AudioOutOutput,
    AudioOutClose,
    NetSocket,
    NetConnect,
    NetSend,
    NetRecv,
    NetPoll,
    NetSetSockOpt,
    FunctionCount
};
constexpr unsigned kCardFunctions = AudioOutInit; // below: only the Control Center card needs them

constexpr bool is_optional(unsigned i) {
    return i == ObjectToString;
}

inline constexpr const char* kSymbols[FunctionCount] = {
    "mono_get_root_domain",
    "mono_thread_attach",
    "mono_thread_detach",
    "mono_domain_assembly_open",
    "mono_assembly_get_image",
    "mono_class_from_name",
    "mono_class_get_parent",
    "mono_class_get_property_from_name",
    "mono_property_get_get_method",
    "mono_class_get_method_from_name",
    "mono_compile_method",
    "mono_runtime_invoke",
    "mono_string_new",
    "mono_string_to_utf8",
    "mono_free",
    "mono_object_get_class",
    "mono_object_to_string",
    "sceKernelQueryMemoryProtection",
    "sceKernelMprotect",
    "mmap",
    "munmap",
    "mono_gchandle_new",
    "mono_gchandle_get_target",
    "mono_gchandle_free",
    "sceAudioOutInit",
    "sceAudioOutOpen",
    "sceAudioOutOutput",
    "sceAudioOutClose",
    "socket",
    "connect",
    "send",
    "recv",
    "poll",
    "setsockopt",
};

enum class State : std::int32_t {
    Waiting = 0,
    Ready = 1,
    Reloaded = 2,
    Failed = -1,
};

struct Attempt {
    std::uint64_t signature = kMagic;
    std::int32_t pid = 0;
    std::int32_t reserved = 0;
    std::uint64_t epoch = 0;
    std::uint64_t token = 0;
};

struct Request {
    std::uint64_t signature = kMagic;
    std::uint64_t token = 0;
    std::uint64_t epoch = 0;
    std::uint32_t protocol = kVersion;
    std::uint32_t size = sizeof(Request);
    std::int32_t pid = 0;
    std::int32_t card = 0; // 1: every function the card needs was found
    std::uint64_t functions[FunctionCount]{};
    std::uint64_t trampoline_pool = 0;
    std::uint64_t trampoline_pool_size = 0;
};

struct Status {
    std::uint64_t signature = kMagic;
    std::uint64_t token = 0;
    std::uint64_t at_ms = 0;
    State state = State::Waiting;
    std::int32_t run_script_hooked = 0;
    std::int32_t reload_queued = 0;
    std::int32_t control_center_injected = 0;
    std::int32_t error_code = 0;
};

inline std::uint64_t now_ms() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return std::uint64_t(ts.tv_sec) * 1000ULL + std::uint64_t(ts.tv_nsec) / 1000000ULL;
}

inline bool join_path(char* out, std::size_t cap, const char* dir, const char* name) {
    int n = std::snprintf(out, cap, "%s/%s", dir, name);
    return n > 0 && std::size_t(n) < cap;
}

template <class T>
inline bool write_pod(const char* dir, const char* name, const T& value, bool durable = true) {
    char p[256], tmp[272];
    if (!join_path(p, sizeof p, dir, name)) return false;
    if (std::snprintf(tmp, sizeof tmp, "%s.tmp", p) >= int(sizeof tmp)) return false;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;
    // durable: to the disk at once. loads.bin has to outlive a console that goes down right after.
    bool ok = write(fd, &value, sizeof value) == ssize_t(sizeof value) && (!durable || fsync(fd) == 0);
    close(fd);
    if (!ok) { unlink(tmp); return false; }
    if (rename(tmp, p) != 0) return false;
    int folder = durable ? open(dir, O_RDONLY) : -1; // the new name too, where the file system lets us
    if (folder >= 0) { (void)fsync(folder); close(folder); }
    return true;
}

template <class T>
inline bool read_pod(const char* dir, const char* name, T& out) {
    char p[256];
    if (!join_path(p, sizeof p, dir, name)) return false;
    int fd = open(p, O_RDONLY);
    if (fd < 0) return false;
    bool ok = read(fd, &out, sizeof out) == ssize_t(sizeof out);
    close(fd);
    return ok;
}

inline bool valid_addr(std::uint64_t a) {
    return a >= 0x100000ULL && a < 0x0000800000000000ULL;
}

} // namespace spot5_shell
