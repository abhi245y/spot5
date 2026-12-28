// spot5 - Process-level runtime shims for the OpenGL runtime.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// From ps5-homebrew-ui src/runtime/runtime_shims.c (Copyright (C) 2026
// BlackBearReloaded, GPL-3.0-or-later), log path changed. Adapted from ps5-opengl native-app/runtime_shims.c: the app log receipt,
// the never-return main policy, and libc entry points the clean-room libc
// shim does not provide but the statically linked Mesa runtime references.

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern int sceKernelUsleep(uint32_t microseconds);
extern uint64_t sceKernelGetProcessTime(void);

/* The log goes into the title's own storage; while the title runs, FTP reads it
 * at /mnt/sandbox/<TITLE_ID>_000/download0/spt/app.log. Not into the install
 * folder: every byte logged was one slow write there, which held up the whole
 * app, the picture stood still for seconds. The log of the run before is
 * copied there in one go, so people can fetch it by FTP:
 * /data/homebrew/<TITLE_ID>/logs/app.log. */
#define HUI_LOG_LIMIT (2 * 1024 * 1024)

static const char *hui_log_path = "/download0/spt/app.log";

/* open and write, not stdio: an unbuffered FILE here writes byte by byte, and
 * in the install folder every write takes milliseconds.
 * 0: the old log was not copied whole, so it has to stay. */
static int hui_publish_log(void)
{
    const int from = open(hui_log_path, O_RDONLY);
    if (from < 0)
        return errno == ENOENT;
    int whole = 0;
    mkdir("/app0/logs", 0777);
    const int to = open("/app0/logs/app.log", O_WRONLY | O_CREAT | O_TRUNC, 0666);
    char *text = (char *)malloc(2 * HUI_LOG_LIMIT);
    if (to >= 0 && text != NULL)
    {
        size_t size = 0;
        ssize_t got = 0;
        while (size < 2 * HUI_LOG_LIMIT && (got = read(from, text + size, 2 * HUI_LOG_LIMIT - size)) > 0)
            size += (size_t)got;
        ssize_t put;
        size_t done = 0;
        while (done < size && (put = write(to, text + done, size - done)) > 0)
            done += (size_t)put;
        whole = got == 0 && done == size;
    }
    free(text);
    if (to >= 0 && close(to) != 0)
        whole = 0;
    close(from);
    return whole;
}

__attribute__((constructor)) static void hui_open_log(void)
{
    mkdir("/download0/spt", 0755);
    FILE *stream = freopen(hui_log_path, hui_publish_log() ? "w" : "a", stdout);
    /* Start a fresh receipt, then make both streams append-only and unbuffered
     * so the log survives a shell close or a GPU fail-stop. */
    if (stream != NULL)
        stream = freopen(hui_log_path, "a", stdout);
    if (stream != NULL)
        setvbuf(stream, NULL, _IONBF, 0);
    stream = freopen(hui_log_path, "a", stderr);
    if (stream != NULL)
        setvbuf(stream, NULL, _IONBF, 0);
}

/* Called now and then: a log past the limit starts over (the streams append,
 * so they go on at the new end). */
void hui_limit_log(void)
{
    if (ftell(stdout) < HUI_LOG_LIMIT)
        return;
    FILE *stream = fopen(hui_log_path, "w");
    if (stream == NULL)
        return;
    fclose(stream);
    fputs("[HUI] log passed 2 MB and started over\n", stdout);
}

/* Returning from main or calling exit() crashes a native title; stay alive
 * until the shell closes the title. */
__attribute__((noreturn)) void catchReturnFromMain(int status)
{
    printf("[HUI] main returned status=%d\n", status);
    fflush(NULL);
    for (;;)
        sceKernelUsleep(100000);
}

void hui_glapi_tls_context_init(void) __asm__("_ZTH23_mesa_glapi_tls_Context");

void hui_glapi_tls_context_init(void)
{
}

__attribute__((noreturn)) void __assert(const char *function, const char *file, int line,
                                        const char *expression)
{
    fprintf(stderr, "[HUI] assertion failed: %s (%s:%d, %s)\n", expression, file, line, function);
    abort();
}

/* The OpenGL runtime's shader cache (PS5_SHADER_CACHE_DIR) writes through
 * mkstemp(). The SDK binds mkstemp and isatty to libScePosixForWebKit, a
 * system library a native title does not load: a call jumps to address 0, and
 * an app that sets the cache folder stops at its first shader. These
 * definitions are linked instead of those imports. */
int mkstemps(char *template_name, int suffix_length)
{
    static const char letters[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    static unsigned counter;
    const size_t length = template_name ? strlen(template_name) : 0;

    if (suffix_length < 0 || length < (size_t)suffix_length + 6u)
    {
        errno = EINVAL;
        return -1;
    }
    char *name = template_name + length - (size_t)suffix_length - 6u;
    for (int i = 0; i < 6; ++i)
    {
        if (name[i] != 'X')
        {
            errno = EINVAL;
            return -1;
        }
    }
    for (int attempt = 0; attempt < 100; ++attempt)
    {
        uint64_t value = sceKernelGetProcessTime() +
                         (uint64_t)__atomic_add_fetch(&counter, 1u, __ATOMIC_RELAXED) *
                             UINT64_C(0x9E3779B97F4A7C15);
        for (int i = 0; i < 6; ++i)
        {
            name[i] = letters[value % 36u];
            value /= 36u;
        }
        const int file = open(template_name, O_RDWR | O_CREAT | O_EXCL, 0600);
        if (file >= 0 || errno != EEXIST)
            return file;
    }
    errno = EEXIST;
    return -1;
}

int mkstemp(char *template_name)
{
    return mkstemps(template_name, 0);
}

int isatty(int descriptor)
{
    (void)descriptor;
    errno = ENOTTY;
    return 0;
}

/* The console's splash picture stays up until the app has presented its first
 * frame. The OpenGL runtime asks to hide it as soon as the display opens,
 * which leaves a black screen while programs build and fonts load (several
 * seconds at 4K). The build routes every such call here (--wrap), and
 * sys::hide_splash_screen() lets them through. */
extern int __real_sceSystemServiceHideSplashScreen(void);
static int hui_splash_released;

void hui_release_splash(void)
{
    hui_splash_released = 1;
}

int __wrap_sceSystemServiceHideSplashScreen(void)
{
    return hui_splash_released ? __real_sceSystemServiceHideSplashScreen() : 0;
}

/* openlog: provided by the SDK's libc.a, which this app links (for libc++
 * locales); the no-op that ps5-homebrew-ui defines here would clash. */

FILE *popen(const char *command, const char *mode)
{
    (void)command;
    (void)mode;
    errno = ENOSYS;
    return NULL;
}

int pclose(FILE *stream)
{
    (void)stream;
    errno = ENOSYS;
    return -1;
}
