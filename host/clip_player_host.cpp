// spot5 - The clip player on the PC, over a stand-in for the console's decoder.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The stand-in decodes nothing: picture n of a round is painted, brighter with n, red in its top quarter and
// blue below. It gives pictures out three calls late, as the console's decoder does.

#include "../src/platform/ps5/clip_player.cpp"

#include <cstdlib>

namespace
{
int g_in = 0, g_out = 0;

int put_out(FrameBuffer *frame, OutputInfo *out)
{
    constexpr int kPitch = 128, kRows = 128; // the picture is 72 wide
    auto *p = static_cast<std::uint8_t *>(frame->buffer);
    std::memset(p, 80 + g_out * 6, kPitch * kRows);
    for (int y = 0; y < kRows / 2; ++y)
        for (int x = 0; x < kPitch; x += 2)
        {
            p[(kRows + y) * kPitch + x] = y < kRows / 8 ? 90 : 220;
            p[(kRows + y) * kPitch + x + 1] = y < kRows / 8 ? 220 : 90;
        }
    ++g_out;
    frame->accepted = 1;
    out->valid = out->picture_count = 1;
    out->width = 80;
    out->pitch = out->pitch_bytes = kPitch;
    out->height = kRows;
    out->buffer = p;
    return 0;
}
} // namespace

extern "C"
{
    int sceSysmoduleLoadModule(std::uint16_t) { return 0; }
    std::int64_t sceKernelGetDirectMemorySize() { return 1ll << 32; }
    int sceKernelAllocateDirectMemory(std::int64_t, std::int64_t, std::size_t, std::size_t, int, std::int64_t *at)
    {
        *at = 0;
        return 0;
    }
    int sceKernelMapDirectMemory(void **at, std::size_t n, int, int, std::int64_t, std::size_t)
    {
        *at = std::calloc(1, n);
        return 0;
    }
    int sceKernelReleaseDirectMemory(std::int64_t, std::size_t) { return 0; }
    int sceKernelMapNamedFlexibleMemory(void **at, std::size_t n, int, int, const char *)
    {
        *at = std::calloc(1, n);
        return 0;
    }
    int sceKernelMunmap(void *at, std::size_t)
    {
        std::free(at);
        return 0;
    }
    int sceVideodec2QueryComputeMemoryInfo(ComputeMemory *m)
    {
        m->cpu_gpu_size = 1 << 16;
        return 0;
    }
    int sceVideodec2AllocateComputeQueue(const ComputeConfig *, const ComputeMemory *, void **queue)
    {
        *queue = &g_in;
        return 0;
    }
    int sceVideodec2ReleaseComputeQueue(void *) { return 0; }
    int sceVideodec2QueryDecoderMemoryInfo(const ConfigInfo *c, MemoryInfo *m)
    {
        m->cpu_size = m->gpu_size = m->cpu_gpu_size = 1 << 16;
        m->max_frame_size = std::max(128 * 128, c->max_width * c->max_height) * 3 / 2;
        return 0;
    }
    int sceVideodec2CreateDecoder(const ConfigInfo *, const MemoryInfo *, void **decoder)
    {
        g_in = g_out = 0;
        *decoder = &g_in;
        return 0;
    }
    int sceVideodec2DeleteDecoder(void *) { return 0; }
    int sceVideodec2Reset(void *)
    {
        g_in = g_out = 0;
        return 0;
    }
    int sceVideodec2Decode(void *, InputData *in, FrameBuffer *frame, OutputInfo *out)
    {
        static const std::uint8_t start[5] = {0, 0, 0, 1, 0x67};
        if (g_in == 0 && std::memcmp(in->au, start, 5) != 0)
            return -1; // a round starts with the headers
        return ++g_in > 3 ? put_out(frame, out) : 0;
    }
    int sceVideodec2Flush(void *, FrameBuffer *frame, OutputInfo *out) { return g_out < g_in ? put_out(frame, out) : 0; }
}
