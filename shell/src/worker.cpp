// SPDX-License-Identifier: GPL-3.0-or-later
// Spot5's worker inside SceShellUI: plays the core's sound and carries its Control Center card.
// The card part is Dcord's control-center/src/worker.cpp:
// - mono_compile_method ONLY (never mono_aot_get_method on PS5).
// - Minimal hook surface: ConsoleLog, RunScript and a one-shot Application.Update reload.
// The sound needs none of it and goes on when the card cannot load.
#include "hook.hpp"
#include "link.hpp"
#include "log_rotation.hpp"
#include "protocol.hpp"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

extern "C" {
extern const char spot5_capture_js[];
extern const unsigned int spot5_capture_js_size;
extern const char spot5_shell_js[];
extern const unsigned int spot5_shell_js_size;
}

using namespace spot5_shell;

namespace {

using fn_root_domain = void* (*)();
using fn_thread_attach = void* (*)(void*);
using fn_assembly_open = void* (*)(void*, const char*);
using fn_assembly_image = void* (*)(void*);
using fn_class_from_name = void* (*)(void*, const char*, const char*);
using fn_class_parent = void* (*)(void*);
using fn_class_property = void* (*)(void*, const char*);
using fn_property_getter = void* (*)(void*);
using fn_method_from_name = void* (*)(void*, const char*, int);
using fn_compile_method = void* (*)(void*);
using fn_runtime_invoke = void* (*)(void*, void*, void**, void**);
using fn_string_new = void* (*)(void*, const char*);
using fn_string_to_utf8 = char* (*)(void*);
using fn_mono_free = void (*)(void*);
using fn_gc_new = std::uint32_t (*)(void*, int);
using fn_gc_target = void* (*)(std::uint32_t);
using fn_gc_free = void (*)(std::uint32_t);
using fn_object_class = void* (*)(void*);
using fn_object_to_string = void* (*)(void*, void**);

Request g_req{};
Status g_status{};
void* g_domain = nullptr;
void* g_mono_thread = nullptr;
overlay::TrampolinePool g_pool{};

overlay::Hook g_run_script_hook{};
overlay::Hook g_console_log_hook{};
overlay::Hook g_update_hook{};

using RunScriptFn = void (*)(void* executor, void* bundle);
using ConsoleLogFn = void (*)(void* message, int level, void* error, void* userarg);
using ReloadAppFn = void (*)(void* title_id);
using UpdateFn = void (*)(void* self);

ReloadAppFn g_reload_app = nullptr;
std::uint32_t g_cc_executor = 0; // GC handle; only touched while g_link_busy is held
std::atomic<bool> g_link_busy{false};
struct LinkRelease { ~LinkRelease() { g_link_busy.store(false); } };
std::atomic<std::uintptr_t> g_cc_thread{0};

// The calling thread's own TLS address: unique per live thread and needs no import.
std::uintptr_t this_thread() {
    std::uintptr_t self;
    __asm__ volatile("movq %%fs:0, %0" : "=r"(self));
    return self;
}
std::atomic<bool> g_reload_pending{false};
std::atomic<bool> g_off{false}; // the user turned the menu off: the Control Center starts without it
std::atomic<unsigned> g_run_script_seen{0};

template <class Fn>
Fn sym(Function f) {
    return reinterpret_cast<Fn>(g_req.functions[f]);
}

void log_line(const char* fmt, ...) {
    char p[256];
    if (!join_path(p, sizeof p, kWorkerLogs, "shell-worker.log")) return;
    FILE* f = overlay::rotate_log(std::fopen(p, "a"), p);
    if (!f) return;
    char msg[768];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    std::fprintf(f, "[shell-worker pid=%d token=%llu ms=%llu] %s\n", g_req.pid, (unsigned long long)g_req.token,
                 (unsigned long long)now_ms(), msg);
    std::fclose(f);
}

void hook_step_log(const char* step) {
    log_line("  hook step: %s", step);
}

// From the worker and, once RunScript is hooked, from the JS thread.
void publish_status(State st, int err = 0, bool reload_queued = false) {
    static std::atomic_flag busy = ATOMIC_FLAG_INIT;
    while (busy.test_and_set(std::memory_order_acquire)) usleep(1000);
    if (g_status.state == State::Failed) { // for good: a menu that was starting meanwhile is not one that works
        busy.clear(std::memory_order_release);
        return;
    }
    if (st == State::Reloaded) g_status.control_center_injected++;
    if (st == State::Ready && g_status.control_center_injected) st = State::Reloaded; // it was quicker
    g_status.signature = kMagic;
    g_status.token = g_req.token;
    g_status.at_ms = now_ms();
    g_status.state = st;
    if (err) g_status.error_code = err;
    if (st == State::Ready || g_status.control_center_injected) g_status.run_script_hooked = 1;
    if (reload_queued) g_status.reload_queued = 1;
    (void)write_pod(kWorkerDir, "status.bin", g_status, false); // on the JS thread: no wait for the disk
    busy.clear(std::memory_order_release);
}

void* resolve_method_addr(const char* label, void* method) {
    if (!method) {
        log_line("resolve %s: method handle null", label);
        return nullptr;
    }
    log_line("resolve %s: calling mono_compile_method(%p)", label, method);
    void* addr = sym<fn_compile_method>(CompileMethod)(method);
    log_line("resolve %s: addr=%p", label, addr);
    return addr;
}

void* find_method_in_hierarchy(void* klass, const char* name, int argc) {
    auto get_method = sym<fn_method_from_name>(MethodFromName);
    auto get_parent = sym<fn_class_parent>(ClassParent);
    for (void* k = klass; k; k = get_parent(k)) {
        if (void* m = get_method(k, name, argc)) return m;
    }
    return nullptr;
}

void* find_property_getter(void* klass, const char* name) {
    auto get_prop = sym<fn_class_property>(ClassProperty);
    auto get_getter = sym<fn_property_getter>(PropertyGetter);
    auto get_parent = sym<fn_class_parent>(ClassParent);
    for (void* k = klass; k; k = get_parent(k)) {
        if (void* prop = get_prop(k, name)) {
            if (void* g = get_getter(prop)) return g;
        }
    }
    return nullptr;
}

bool read_mono_string(void* mstr, char* out, std::size_t cap) {
    if (!mstr || !out || !cap) return false;
    out[0] = '\0';
    char* utf8 = sym<fn_string_to_utf8>(StringToUtf8)(mstr);
    if (!utf8) return false;
    std::snprintf(out, cap, "%s", utf8);
    sym<fn_mono_free>(MonoFree)(utf8);
    return true;
}

bool read_string_property(void* obj, const char* prop_name, char* out, std::size_t cap) {
    if (!obj) return false;
    void* klass = sym<fn_object_class>(ObjectClass)(obj);
    if (!klass) return false;
    void* getter = find_property_getter(klass, prop_name);
    if (!getter) return false;
    void* exc = nullptr;
    void* res = sym<fn_runtime_invoke>(RuntimeInvoke)(getter, obj, nullptr, &exc);
    if (exc || !res) return false;
    return read_mono_string(res, out, cap);
}

bool eval_script(void* executor, const char* label, const char* source, const char* url, bool quiet = false) {
    void* klass = sym<fn_object_class>(ObjectClass)(executor);
    if (!klass) return false;
    void* eval = find_method_in_hierarchy(klass, "EvalScript", 2);
    if (!eval) eval = find_method_in_hierarchy(klass, "EvalScript", 3);
    if (!eval) {
        log_line("EvalScript not found on executor for %s", label);
        return false;
    }
    void* msrc = sym<fn_string_new>(StringNew)(g_domain, source);
    void* murl = sym<fn_string_new>(StringNew)(g_domain, url);
    bool is_module = false;
    void* args[3] = {msrc, murl, &is_module};
    void* exc = nullptr;
    sym<fn_runtime_invoke>(RuntimeInvoke)(eval, executor, args, &exc);
    if (exc) {
        char err[256] = "managed exception";
        if (auto to_str = sym<fn_object_to_string>(ObjectToString)) {
            void* inner = nullptr;
            if (void* s = to_str(exc, &inner)) {
                if (!inner) read_mono_string(s, err, sizeof err);
            }
        }
        log_line("EvalScript(%s) threw: %s", label, err);
        return false;
    }
    if (!quiet) log_line("EvalScript(%s) succeeded", label);
    return true;
}

void run_script_detour(void* executor, void* bundle) {
    char path[512]{};
    bool is_control_center = false;
    if (executor && bundle && read_string_property(bundle, "BundlePath", path, sizeof path)) {
        is_control_center = (std::strstr(path, "/NPXS40003/") != nullptr);
    }
    const unsigned seen = g_run_script_seen.fetch_add(1);
    if (is_control_center || seen < 4) {
        log_line("RunScript #%u path=%s cc=%d", seen, path[0] ? path : "<empty>", is_control_center ? 1 : 0);
    }
    if (is_control_center && g_off.load()) {
        g_cc_thread.store(0);
        is_control_center = false;
    }

    if (is_control_center) {
        g_cc_thread.store(0);
        bool held = false; // let a pull that is still running on an old thread finish first
        for (int i = 0; i < 500 && !(held = !g_link_busy.exchange(true)); i++) usleep(1000);
        if (held) {
            LinkRelease release;
            if (g_cc_executor) sym<fn_gc_free>(GcFree)(g_cc_executor);
            g_cc_executor = sym<fn_gc_new>(GcNew)(executor, 0);
            g_cc_thread.store(this_thread());
        } else {
            log_line("core link off: an old pull never finished");
        }
        eval_script(executor, "capture.js", spot5_capture_js, "spot5://capture.js");
    }

    if (g_run_script_hook.trampoline) {
        reinterpret_cast<RunScriptFn>(g_run_script_hook.trampoline)(executor, bundle);
    }

    if (is_control_center) {
        eval_script(executor, "panel.js", spot5_shell_js, "spot5://panel.js");
    }
}

// What the sound thread and the JS thread hand each other.
std::atomic_flag g_mail_busy = ATOMIC_FLAG_INIT;
struct MailLock {
    MailLock() { while (g_mail_busy.test_and_set(std::memory_order_acquire)) usleep(200); }
    ~MailLock() { g_mail_busy.clear(std::memory_order_release); }
};
char g_state[shell_link::kMaxState]; // the newest 'S' frame; nothing while no core is connected
std::size_t g_state_size = 0;
char g_queue[shell_link::kMaxState]; // the newest 'Q' frame, likewise
std::size_t g_queue_size = 0;
char g_commands[8][32]; // for the core; a ninth waiting one is dropped
unsigned g_command_count = 0;

// Answers the card's "[spot5] pull" inside the same console.log call, so on the JS thread.
void answer_pull() {
    if (g_link_busy.exchange(true)) return; // re-entered, or a reload is swapping the executor
    LinkRelease release;
    // An old Control Center instance may still log while a reload starts a new one: never
    // enter the new runtime from the old one's thread.
    if (g_cc_thread.load() != this_thread()) {
        static std::atomic<bool> said{false};
        if (!said.exchange(true)) log_line("pull ignored: not on the Control Center JS thread");
        return;
    }
    void* executor = g_cc_executor ? sym<fn_gc_target>(GcTarget)(g_cc_executor) : nullptr;
    if (!executor) return;
    static char line[sizeof g_state], queue[sizeof g_queue];
    std::size_t n, m;
    {
        MailLock lock;
        const bool off = g_off.load(); // off without a reload: a menu that is still there goes idle
        n = off ? 0 : g_state_size;
        m = off ? 0 : g_queue_size;
        std::memcpy(line, g_state, n);
        std::memcpy(queue, g_queue, m);
    }
    // EvalScript cuts scripts with multi-byte characters short, so send bytes as \xNN.
    static char js[(sizeof line + sizeof queue) * 4 + 64];
    std::size_t at = 0;
    const auto add = [&](const char* text) {
        at += std::size_t(std::snprintf(js + at, sizeof js - at, "%s", text));
    };
    const auto bytes = [&](const char* from, std::size_t count) {
        for (std::size_t i = 0; i < count; i++) at += std::size_t(std::snprintf(js + at, sizeof js - at, "\\x%02x", static_cast<unsigned char>(from[i])));
    };
    add("__spot5Feed(\"");
    bytes(line, n);
    add("\",\"");
    bytes(queue, m);
    add("\")");
    eval_script(executor, "feed", js, "spot5://feed.js", true);
}

void queue_command(const char* text) {
    MailLock lock;
    if (g_command_count == sizeof g_commands / sizeof g_commands[0]) return;
    std::snprintf(g_commands[g_command_count++], sizeof g_commands[0], "%s", text);
}

void console_log_detour(void* message, int level, void* error, void* userarg) {
    if (message) {
        char buf[512]{};
        if (read_mono_string(message, buf, sizeof buf)) {
            if (std::strcmp(buf, "[spot5] pull") == 0) return answer_pull();
            if (std::strncmp(buf, "[spot5] do ", 11) == 0) {
                if (!g_off.load()) queue_command(buf + 11);
                return;
            }
            if (std::strncmp(buf, "[spot5]", 7) == 0) {
                log_line("JS: %s", buf);
                if (std::strncmp(buf, "[spot5] panel active", 20) == 0) publish_status(State::Reloaded); // panel.js's last line
            }
        }
    }
    if (g_console_log_hook.trampoline) {
        reinterpret_cast<ConsoleLogFn>(g_console_log_hook.trampoline)(message, level, error, userarg);
    }
}

void app_update_detour(void* self) {
    if (g_update_hook.trampoline) {
        reinterpret_cast<UpdateFn>(g_update_hook.trampoline)(self);
    }
    if (g_reload_pending.exchange(false)) {
        if (g_reload_app && g_domain) {
            void* tid = sym<fn_string_new>(StringNew)(g_domain, "NPXS40003");
            if (tid) {
                log_line("UI thread calling ReloadApp(NPXS40003)");
                g_reload_app(tid);
            }
        }
    }
}

// Undoes what a hook that could not be finished left behind: our patch, and a page's protection.
// What cannot be taken out only calls the original (g_off).
void take_out(const char* label, overlay::Hook& h) {
    if (!overlay::remove_hook(h, sym<overlay::ProtectionQuery>(QueryProtection)))
        log_line("%s: not restored (installed=%d)", label, h.installed ? 1 : 0);
    overlay::discard_uninstalled_hook(h, sym<overlay::MunmapCall>(TargetMunmap));
}

void start_failed(int code) {
    g_off.store(true);
    take_out("Application.Update", g_update_hook);
    take_out("RunScript", g_run_script_hook);
    take_out("ConsoleLog", g_console_log_hook);
    publish_status(State::Failed, code);
}

bool install_one_hook(const char* label, overlay::Hook& h, void* target, void* replacement) {
    auto query = sym<overlay::ProtectionQuery>(QueryProtection);
    auto mprot = sym<overlay::MprotectCall>(TargetMprotect);
    auto do_mmap = sym<overlay::MmapCall>(TargetMmap);
    auto do_munmap = sym<overlay::MunmapCall>(TargetMunmap);
    log_line("prepare_hook %s at %p", label, target);
    if (!overlay::prepare_hook(h, target, replacement, query, mprot, do_mmap, do_munmap, hook_step_log, &g_pool)) {
        log_line("prepare_hook failed for %s at %p", label, target);
        take_out(label, h);
        return false;
    }
    log_line("install_hook %s (moved=%zu chained=%zu)", label, h.length, h.chained);
    if (!overlay::install_hook(h, query)) {
        take_out(label, h);
        log_line("install_hook failed for %s at %p", label, target);
        return false;
    }
    log_line("hooked %s at %p (moved=%zu chained=%zu)", label, target, h.length, h.chained);
    return true;
}

void* open_image(const char* full_path, const char* bare_name) {
    auto open_asm = sym<fn_assembly_open>(AssemblyOpen);
    auto get_img = sym<fn_assembly_image>(AssemblyImage);
    void* asm_obj = open_asm(g_domain, full_path);
    if (!asm_obj && bare_name) asm_obj = open_asm(g_domain, bare_name);
    void* img = asm_obj ? get_img(asm_obj) : nullptr;
    log_line("open_image %s -> %p", bare_name ? bare_name : full_path, img);
    return img;
}

// The Control Center card: hooks, then a reload of the Control Center so it starts with the card.
void start_card() {
    g_domain = sym<fn_root_domain>(RootDomain)();
    if (!g_domain) {
        log_line("mono_get_root_domain returned null");
        publish_status(State::Failed, 1);
        return;
    }
    g_mono_thread = sym<fn_thread_attach>(ThreadAttach)(g_domain);
    if (!g_mono_thread) {
        log_line("mono_thread_attach returned null");
        publish_status(State::Failed, 2);
        return;
    }

    void* rn_pui = open_image("/system_ex/common_ex/lib/ReactNative.PUI.dll", "ReactNative.PUI.dll");
    void* rn_common = open_image("/system_ex/common_ex/lib/ReactNative.Vsh.Common.dll", "ReactNative.Vsh.Common.dll");
    void* pui_img = open_image("/system_ex/common_ex/lib/Sce.PlayStation.PUI.dll", "Sce.PlayStation.PUI.dll");
    if (!rn_pui) {
        log_line("ReactNative.PUI.dll not loaded");
        publish_status(State::Failed, 3);
        return;
    }

    auto class_from = sym<fn_class_from_name>(ClassFromName);
    void* exec_class = class_from(rn_pui, "ReactNative.JavaScriptCore.Executor", "JSJavaScriptExecutor");
    if (!exec_class) {
        exec_class = class_from(rn_pui, "ReactNative.JavaScriptCore.Executor", "JSCJavaScriptExecutor");
    }
    if (!exec_class) {
        log_line("JSJavaScriptExecutor / JSCJavaScriptExecutor not found");
        publish_status(State::Failed, 4);
        return;
    }

    // First: the card hears of the music only through this one.
    void* log_addr = resolve_method_addr("ConsoleLog", find_method_in_hierarchy(exec_class, "ConsoleLog", 4));
    if (!log_addr || !install_one_hook("ConsoleLog", g_console_log_hook, log_addr, reinterpret_cast<void*>(&console_log_detour)))
        { start_failed(6); return; }

    void* run_addr = resolve_method_addr("RunScript", find_method_in_hierarchy(exec_class, "RunScript", 1));
    if (!run_addr || !install_one_hook("RunScript", g_run_script_hook, run_addr, reinterpret_cast<void*>(&run_script_detour)))
        { start_failed(5); return; }
    bool reload_queued = false;

    if (rn_common && pui_img) {
        if (void* sm_class = class_from(rn_common, "ReactNative.Vsh.Common", "ReactApplicationSceneManager")) {
            g_reload_app = reinterpret_cast<ReloadAppFn>(
                resolve_method_addr("ReloadApp", find_method_in_hierarchy(sm_class, "ReloadApp", 1)));
        }
        if (g_reload_app) {
            if (void* app_class = class_from(pui_img, "Sce.PlayStation.PUI", "Application")) {
                if (void* upd_addr = resolve_method_addr("Application.Update", find_method_in_hierarchy(app_class, "Update", 0))) {
                    if (install_one_hook("Application.Update", g_update_hook, upd_addr, reinterpret_cast<void*>(&app_update_detour))) {
                        reload_queued = true;
                    }
                }
            }
        }
    }

    publish_status(State::Ready, 0, reload_queued);
    log_line("worker ready (reload_queued=%d)", reload_queued ? 1 : 0);
    if (reload_queued) g_reload_pending.store(true);
}

// ---- Sound ----

using SocketFn = int (*)(int, int, int);
using ConnectFn = int (*)(int, const sockaddr*, socklen_t);
using SendFn = ssize_t (*)(int, const void*, std::size_t, int);
using RecvFn = ssize_t (*)(int, void*, std::size_t, int);
using PollFn = int (*)(pollfd*, nfds_t, int);
using SetSockOptFn = int (*)(int, int, int, const void*, socklen_t);

shell_link::Ring g_ring;
shell_link::Reader g_reader;
int g_core = -1;  // socket to the core
int g_port = -1;  // sceAudioOut handle, open only while there is sound
std::uint32_t g_consumed = 0; // frames to report with the next 'K'
std::uint64_t g_last_sound = 0;
constexpr unsigned kMaxPortErrors = 5; // in a row, 2 s apart; then the core hears of it
unsigned g_port_errors = 0;
std::uint64_t g_port_retry_at = 0;
bool g_error_told = false;

bool send_frame(char type, const void* data, std::size_t length) {
    std::uint8_t frame[shell_link::kHeader + 64];
    if (length > 64) return false;
    shell_link::put_header(frame, type, length);
    std::memcpy(frame + shell_link::kHeader, data, length);
    // Blocking: these are tiny and the core always reads.
    return sym<SendFn>(NetSend)(g_core, frame, shell_link::kHeader + length, 0) == ssize_t(shell_link::kHeader + length);
}

bool connect_core() {
    g_core = sym<SocketFn>(NetSocket)(AF_INET, SOCK_STREAM, 0);
    if (g_core < 0) return false;
    const int one = 1;
    const timeval limit{1, 0};
    auto option = sym<SetSockOptFn>(NetSetSockOpt);
    // Without NOSIGPIPE a core that ends would take SceShellUI with it (MSG_NOSIGNAL breaks sends here).
    if (option(g_core, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one) != 0) return false;
    (void)option(g_core, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    (void)option(g_core, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    sockaddr_in to{};
    to.sin_len = sizeof to;
    to.sin_family = AF_INET;
    auto* port = reinterpret_cast<std::uint8_t*>(&to.sin_port);
    port[0] = shell_link::kPort >> 8;
    port[1] = shell_link::kPort & 255;
    auto* ip = reinterpret_cast<std::uint8_t*>(&to.sin_addr);
    ip[0] = 127;
    ip[3] = 1;
    if (sym<ConnectFn>(NetConnect)(g_core, reinterpret_cast<sockaddr*>(&to), sizeof to) != 0) return false;
    std::uint8_t version[4];
    shell_link::put_u32(version, shell_link::kVersion);
    return send_frame('H', version, sizeof version);
}

void close_port() {
    if (g_port < 0) return;
    sym<int (*)(int)>(AudioOutClose)(g_port);
    log_line("sound port closed");
    g_port = -1;
}

void on_frame(char type, const std::uint8_t* data, std::size_t length) {
    if (type == 'P') {
        g_consumed += g_ring.push(data, length);
        g_last_sound = now_ms();
    } else if (type == 'F') {
        g_consumed += g_ring.clear();
    } else if (type == 'S') {
        MailLock lock;
        g_state_size = length <= sizeof g_state ? length : 0;
        std::memcpy(g_state, data, g_state_size);
    } else if (type == 'Q') {
        MailLock lock;
        g_queue_size = length <= sizeof g_queue ? length : 0;
        std::memcpy(g_queue, data, g_queue_size);
    }
}

void port_error() {
    ++g_port_errors;
    g_port_retry_at = now_ms() + 2000;
}

// Plays one grain if there is one. sceAudioOutOutput waits for the port, which paces the loop.
bool play_grain() {
    const std::uint64_t now = now_ms();
    if (!g_ring.ready(now - g_last_sound > 100)) {
        if (g_port >= 0 && now - g_last_sound > 2000) close_port();
        return false;
    }
    if (g_port < 0) {
        if (now < g_port_retry_at) return false;
        (void)sym<int (*)()>(AudioOutInit)(); // already done by SceShellUI: an error that means nothing
        // The main port, as Dcord's call sound: heard at the home screen and over games.
        g_port = sym<int (*)(int, int, int, unsigned, unsigned, unsigned)>(AudioOutOpen)(0xff, 0, 0, shell_link::kGrain, 48000, 1);
        log_line("sound port open rc=0x%08x", unsigned(g_port));
        if (g_port < 0) {
            port_error();
            return false;
        }
    }
    alignas(64) static std::int16_t grain[2 * shell_link::kGrain];
    g_consumed += g_ring.take(grain);
    const int rc = sym<int (*)(int, const void*)>(AudioOutOutput)(g_port, grain);
    if (rc < 0) {
        log_line("sound output rc=0x%08x", unsigned(rc));
        close_port();
        port_error();
    } else {
        g_port_errors = 0;
    }
    return true;
}

// One pass over the link. False: it is gone.
bool step_link() {
    static std::uint8_t bytes[8192];
    static bool played = false; // sceAudioOutOutput waited already
    for (int i = 0; i < 4; ++i) {
        // A quiet link costs no spinning: wait only when there is nothing to play.
        pollfd p{g_core, POLLIN, 0};
        const int ready = sym<PollFn>(NetPoll)(&p, 1, i == 0 && !played ? 20 : 0);
        if (ready <= 0) break;
        const ssize_t n = sym<RecvFn>(NetRecv)(g_core, bytes, sizeof bytes, 0);
        if (n <= 0 || !g_reader.feed(bytes, std::size_t(n), on_frame)) return false;
    }
    played = play_grain();
    if (g_consumed >= 2 * shell_link::kGrain || (g_consumed && !g_ring.count())) {
        std::uint8_t frames[4];
        shell_link::put_u32(frames, g_consumed);
        g_consumed = 0;
        if (!send_frame('K', frames, sizeof frames)) return false;
    }
    if (g_error_told ? g_port_errors == 0 : g_port_errors >= kMaxPortErrors) {
        g_error_told = !g_error_told;
        if (!send_frame('E', g_error_told ? "\1" : "\0", 1)) return false;
    }
    for (;;) {
        char command[sizeof g_commands[0]];
        {
            MailLock lock;
            if (!g_command_count) return true;
            std::memcpy(command, g_commands[0], sizeof command);
            std::memmove(g_commands, g_commands + 1, sizeof g_commands - sizeof command);
            --g_command_count;
        }
        if (!send_frame('C', command, std::strlen(command))) return false;
    }
}

} // namespace

extern "C" void* elf_main(void*) {
    if (!read_pod(kWorkerDir, "request.bin", g_req) ||
        g_req.signature != kMagic || g_req.protocol != kVersion || g_req.size != sizeof(Request)) {
        log_line("invalid or missing request.bin");
        return nullptr;
    }

    // Held until the system UI ends: how the core knows the menu is there. The core tries the
    // lock for a moment every 2 s, so ask more than once.
    char lock_path[256];
    int lock = -1;
    if (join_path(lock_path, sizeof lock_path, kWorkerDir, "worker.lock")) lock = open(lock_path, O_RDWR | O_CREAT, 0644);
    int busy = lock < 0 ? -1 : 0;
    for (int i = 0; lock >= 0 && i < 20 && (busy = flock(lock, LOCK_EX | LOCK_NB)) != 0; i++) usleep(50000);
    if (busy) {
        log_line("worker.lock not taken, not loading");
        if (lock >= 0) close(lock);
        return nullptr;
    }
    struct LockGuard { int fd; ~LockGuard() { close(fd); } } guard{lock};

    g_pool = overlay::TrampolinePool(g_req.trampoline_pool, g_req.trampoline_pool_size);
    log_line("worker started pid=%d card=%d pool=%s", g_req.pid, g_req.card, g_pool.provided() ? "yes" : "no");

    if (g_req.card) {
        start_card();
        // Detached: a garbage collection must not stop the thread that plays the music.
        if (g_mono_thread) sym<void (*)(void*)>(ThreadDetach)(g_mono_thread);
    } else {
        publish_status(State::Ready);
    }

    char on_path[256];
    const bool can_switch = join_path(on_path, sizeof on_path, kWorkerDir, "card-on");
    std::uint64_t looked = 0;
    for (;;) {
        // The card turned off or on in Settings: the Control Center alone starts again.
        if (can_switch && g_req.card && g_status.state != State::Failed && now_ms() - looked > 2000) {
            looked = now_ms();
            const bool off = access(on_path, F_OK) != 0;
            if (g_off.exchange(off) != off) {
                log_line("card turned %s", off ? "off" : "on");
                if (g_status.reload_queued) g_reload_pending.store(true);
            }
        }
        if (g_core < 0) {
            if (connect_core()) {
                log_line("core connected");
            } else {
                if (g_core >= 0) close(g_core);
                g_core = -1;
                usleep(500000);
                continue;
            }
        }
        if (step_link()) continue;
        log_line("core gone");
        close(g_core);
        g_core = -1;
        close_port();
        g_ring.clear();
        g_reader.reset();
        g_consumed = 0;
        g_port_errors = 0;
        g_error_told = false;
        MailLock lock;
        g_state_size = 0;
        g_queue_size = 0;
        g_command_count = 0;
    }
    return nullptr;
}
