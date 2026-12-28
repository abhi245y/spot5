// spot5 - Plays a short H.264 clip in a loop, without sound, into a texture (Canvas).
// SPDX-License-Identifier: GPL-3.0-or-later
// Struct layouts, codec numbers and call order of the decoder: PS5 React, created by half144 and PS5 React
// contributors (https://github.com/half144/ps5-react, native/ps5/video_decoder.cpp, GPL-3.0-or-later with an
// attribution term), who credit ProsperoLight and EVO Player.

#include "platform/ps5/clip_player.hpp"

#include "gfx/canvas.hpp"
#include "gfx/gl_program.hpp"
#include "platform/ps5/system.hpp"
#include "service/h264_size.hpp"
#include "service/mp4.hpp"

#include <GL/glcorearb.h>

#include <algorithm>
#include <cstring>
#include <optional>
#include <vector>

namespace
{

// ---- the decoder's interface: it refuses a struct whose `size` is not the one it knows ----
struct ConfigInfo
{
    std::uint64_t size;
    std::uint32_t resource_type, codec_type, profile, max_level;
    std::int32_t max_width, max_height, max_dpb_frames;
    std::uint32_t pipeline_depth;
    std::uint64_t compute_queue, cpu_affinity;
    std::int32_t cpu_priority;
    std::uint32_t optimize_progressive, check_memory_type, reserved;
};
struct MemoryInfo
{
    std::uint64_t size, cpu_size;
    void *cpu;
    std::uint64_t gpu_size;
    void *gpu;
    std::uint64_t cpu_gpu_size;
    void *cpu_gpu;
    std::uint64_t max_frame_size;
    std::uint32_t frame_alignment, reserved;
};
struct ComputeConfig
{
    std::uint64_t size;
    std::uint16_t pipe_id, queue_id;
    std::uint8_t check_memory_type, reserved0;
    std::uint16_t reserved1;
};
struct ComputeMemory
{
    std::uint64_t size, cpu_gpu_size;
    void *cpu_gpu;
};
struct InputData
{
    std::uint64_t size;
    void *au;
    std::uint64_t au_size, pts, dts, attached;
};
struct FrameBuffer
{
    std::uint64_t size;
    void *buffer;
    std::uint64_t buffer_size;
    std::uint32_t accepted, reserved;
};
struct OutputInfo
{
    std::uint64_t size;
    std::uint8_t valid, error, picture_count, padding;
    std::uint32_t codec, width, pitch, height, reserved;
    void *buffer;
    std::uint64_t buffer_size;
    std::uint32_t frame_format, pitch_bytes;
};
static_assert(sizeof(ConfigInfo) == 72 && sizeof(MemoryInfo) == 72 && sizeof(ComputeConfig) == 16 &&
              sizeof(ComputeMemory) == 24 && sizeof(InputData) == 48 && sizeof(FrameBuffer) == 32 &&
              sizeof(OutputInfo) == 56);

} // namespace

extern "C"
{
    int sceSysmoduleLoadModule(std::uint16_t id);
    int sceKernelAllocateDirectMemory(std::int64_t start, std::int64_t end, std::size_t length, std::size_t alignment,
                                      int type, std::int64_t *physical);
    int sceKernelMapDirectMemory(void **address, std::size_t length, int protection, int flags, std::int64_t physical,
                                 std::size_t alignment);
    int sceKernelReleaseDirectMemory(std::int64_t physical, std::size_t length);
    int sceKernelMapNamedFlexibleMemory(void **address, std::size_t length, int protection, int flags, const char *name);
    int sceKernelMunmap(void *address, std::size_t length);
    std::int64_t sceKernelGetDirectMemorySize();
    // The Makefile builds the stub for these: a name added here goes there too.
    int sceVideodec2QueryComputeMemoryInfo(ComputeMemory *memory);
    int sceVideodec2AllocateComputeQueue(const ComputeConfig *config, const ComputeMemory *memory, void **queue);
    int sceVideodec2ReleaseComputeQueue(void *queue);
    int sceVideodec2QueryDecoderMemoryInfo(const ConfigInfo *config, MemoryInfo *memory);
    int sceVideodec2CreateDecoder(const ConfigInfo *config, const MemoryInfo *memory, void **decoder);
    int sceVideodec2DeleteDecoder(void *decoder);
    int sceVideodec2Reset(void *decoder);
    int sceVideodec2Decode(void *decoder, InputData *input, FrameBuffer *frame, OutputInfo *output);
    int sceVideodec2Flush(void *decoder, FrameBuffer *frame, OutputInfo *output);
}

namespace hui::ps5
{

namespace
{

constexpr std::size_t kFrames = 8, kInputs = 4; // buffers of the decoder
constexpr int kStages = 2;                      // working stages: each holds a picture back
constexpr std::uint32_t kMostWidth = 3840, kMostHeight = 2176;

std::size_t align16k(std::size_t n)
{
    return (n + 0x3fff) & ~std::size_t(0x3fff);
}

struct Direct // direct memory, mapped for the CPU and the GPU
{
    void *at = nullptr;
    std::int64_t physical = -1;
    std::size_t size = 0;

    int allocate(std::size_t n)
    {
        if (!n)
            return 0;
        size = align16k(n);
        int rc = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), size, 0x4000, 12, &physical);
        if (rc != 0)
        {
            physical = -1;
            return rc;
        }
        rc = sceKernelMapDirectMemory(&at, size, 0x33, 0, physical, 0x4000);
        if (rc != 0)
            at = nullptr;
        return rc;
    }
    int release()
    {
        int rc = at ? sceKernelMunmap(at, size) : 0;
        if (physical >= 0)
            rc |= sceKernelReleaseDirectMemory(physical, size);
        *this = {};
        return rc;
    }
};

// A decoded picture: brightness rows, then colour rows, both `pitch` bytes apart.
struct Picture
{
    const std::uint8_t *data = nullptr;
    std::uint32_t pitch = 0, rows = 0;
};

struct Decoder
{
    service::VideoSize video;
    Direct compute, gpu, cpu_gpu, input, frames;
    void *cpu = nullptr, *queue = nullptr, *handle = nullptr;
    std::size_t cpu_size = 0, frame_size = 0, input_size = 0;
    unsigned sent = 0, next = 0;

    bool failed(const char *what, int rc)
    {
        sys::log("[CLIP] decoder: %s 0x%08x", what, static_cast<unsigned>(rc));
        return false;
    }

    // For pictures of at most width x height, each at most `most_input` bytes. After a failure: close().
    bool open(const service::VideoSize &v, std::uint32_t width, std::uint32_t height, std::size_t most_input)
    {
        video = v;
        sent = next = 0;
        input_size = align16k(most_input);
        int rc = 0;
        ComputeMemory cm{};
        cm.size = sizeof cm;
        if ((rc = sceVideodec2QueryComputeMemoryInfo(&cm)) != 0)
            return failed("compute size", rc);
        if ((rc = compute.allocate(cm.cpu_gpu_size)) != 0)
            return failed("compute memory", rc);
        cm.cpu_gpu = compute.at;
        cm.cpu_gpu_size = compute.size;
        ComputeConfig cc{};
        cc.size = sizeof cc;
        if ((rc = sceVideodec2AllocateComputeQueue(&cc, &cm, &queue)) != 0)
        {
            queue = nullptr;
            return failed("compute queue", rc);
        }
        ConfigInfo c{};
        c.size = sizeof c;
        c.resource_type = 1;
        c.codec_type = 1; // H.264
        c.profile = 100;
        c.max_level = 52;
        c.max_width = static_cast<std::int32_t>(width);
        c.max_height = static_cast<std::int32_t>(height);
        c.max_dpb_frames = -1; // the decoder's own choice
        c.pipeline_depth = kStages;
        c.compute_queue = reinterpret_cast<std::uint64_t>(queue);
        c.cpu_affinity = 0x3f;
        c.cpu_priority = 700;
        c.optimize_progressive = 1;
        MemoryInfo m{};
        m.size = sizeof m;
        if ((rc = sceVideodec2QueryDecoderMemoryInfo(&c, &m)) != 0)
            return failed("sizes", rc);
        constexpr std::uint64_t most = 512u << 20;
        if (m.max_frame_size < std::uint64_t(v.coded_w) * v.coded_h * 3 / 2 || m.max_frame_size > 32u << 20 ||
            !m.cpu_size || m.cpu_size > most || m.gpu_size > most || m.cpu_gpu_size > most)
            return failed("sizes out of range", -1);
        cpu_size = align16k(m.cpu_size);
        frame_size = align16k(m.max_frame_size);
        if ((rc = sceKernelMapNamedFlexibleMemory(&cpu, cpu_size, 3, 0, "Spot5Clip")) != 0)
        {
            cpu = nullptr;
            return failed("flexible memory", rc);
        }
        if ((rc = gpu.allocate(m.gpu_size)) != 0 || (rc = cpu_gpu.allocate(m.cpu_gpu_size)) != 0 ||
            (rc = input.allocate(kInputs * input_size)) != 0 || (rc = frames.allocate(kFrames * frame_size)) != 0)
            return failed("direct memory", rc);
        m.cpu = cpu;
        m.gpu = gpu.at;
        m.gpu_size = gpu.size;
        m.cpu_gpu = cpu_gpu.at;
        m.cpu_gpu_size = cpu_gpu.size;
        if ((rc = sceVideodec2CreateDecoder(&c, &m, &handle)) != 0 || !handle)
        {
            handle = nullptr;
            return failed("create", rc);
        }
        sys::log("[CLIP] decoder for up to %ux%u: %zu MB, and %zu MB direct", width, height, cpu_size >> 20,
                 (compute.size + gpu.size + cpu_gpu.size + input.size + frames.size) >> 20);
        return true;
    }

    // Everything back. False when the console kept something: its memory then stays until the app ends.
    bool close()
    {
        int rc = handle ? sceVideodec2DeleteDecoder(handle) : 0;
        if (rc == 0 && queue)
            rc = sceVideodec2ReleaseComputeQueue(queue);
        if (rc != 0)
        {
            failed("close", rc);
            // Not usable again, and not freed: the decoder may still write there.
            *this = {};
            return false;
        }
        if (cpu)
            rc |= sceKernelMunmap(cpu, cpu_size);
        rc |= gpu.release() | cpu_gpu.release() | input.release() | frames.release() | compute.release();
        *this = {};
        return rc == 0 || failed("memory not given back", rc);
    }

    // Hands in the next picture, or with none asks for those held back. *got is what came out: an earlier
    // one, or nothing.
    bool step(const std::vector<std::uint8_t> *au, Picture *got)
    {
        *got = {};
        FrameBuffer fb{};
        fb.size = sizeof fb;
        fb.buffer = static_cast<std::uint8_t *>(frames.at) + (next % kFrames) * frame_size;
        fb.buffer_size = frame_size;
        OutputInfo o{};
        o.size = sizeof o;
        int rc = 0;
        if (au)
        {
            if (au->size() > input_size)
                return failed("a picture too large", -1);
            auto *in = static_cast<std::uint8_t *>(input.at) + (sent % kInputs) * input_size;
            std::memcpy(in, au->data(), au->size());
            InputData id{};
            id.size = sizeof id;
            id.au = in;
            id.au_size = au->size();
            id.pts = sent++;
            id.dts = UINT64_MAX;
            rc = sceVideodec2Decode(handle, &id, &fb, &o);
        }
        else if (sceVideodec2Flush(handle, &fb, &o) != 0)
            return true; // nothing left
        next += fb.accepted != 0;
        if (rc != 0 || o.error)
            return failed("decode", rc ? rc : o.error);
        if (!o.valid || !o.picture_count)
            return true;
        const auto *b = static_cast<const std::uint8_t *>(o.buffer), *low = static_cast<const std::uint8_t *>(frames.at);
        const std::uint32_t pitch = o.pitch_bytes ? o.pitch_bytes : o.pitch;
        // Inside our buffers, and the whole picture inside one of them.
        const bool ours = b && b >= low && b < low + kFrames * frame_size;
        const std::size_t from = ours ? static_cast<std::size_t>(b - low) % frame_size : 0;
        if (!ours || pitch < video.left + video.w || pitch > 8192 || pitch % 4 || o.height < video.top + video.h ||
            o.height > kMostWidth || o.height % 2 || from + std::size_t(pitch) * o.height * 3 / 2 > frame_size)
        {
            sys::log("[CLIP] a picture of %ux%u, pitch %u, where %ux%u was announced", o.width, o.height, pitch,
                     video.w, video.h);
            return false;
        }
        *got = {b, pitch, o.height};
        return true;
    }
};

// Into a texture whose first row is the picture's top, as those of the covers.
constexpr const char *kVertex = R"(
out vec2 at;
void main()
{
    at = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    gl_Position = vec4(at * 2.0 - 1.0, 0.0, 1.0);
}
)";
// NV12, BT.709, limited range, out of one storage buffer: texture uploads are slow on this console. One to
// one in brightness; colour is smoothed by hand and lies left, as H.264 has it.
constexpr const char *kFragment = R"(
layout(std430, binding = 0) readonly buffer Planes { uint words[]; };
layout(location = 0) uniform ivec2 plane; // bytes from row to row, rows of brightness
layout(location = 1) uniform ivec4 area;  // left, top, width, height of what is to be seen
in vec2 at;
out vec4 colour;
float sample_byte(int i) { return float((words[i >> 2] >> uint((i & 3) * 8)) & 0xFFu); }
vec2 tint(ivec2 p)
{
    p = clamp(p, area.xy / 2, (area.xy + area.zw - 1) / 2);
    int i = (plane.y + p.y) * plane.x + p.x * 2;
    return vec2(sample_byte(i), sample_byte(i + 1));
}
void main()
{
    ivec2 i = clamp(area.xy + ivec2(at * vec2(area.zw)), area.xy, area.xy + area.zw - 1);
    float y = sample_byte(i.y * plane.x + i.x);
    vec2 q = vec2(float(i.x) * 0.5, float(i.y) * 0.5 - 0.25);
    ivec2 k = ivec2(floor(q));
    vec2 g = q - vec2(k);
    vec2 c = mix(mix(tint(k), tint(k + ivec2(1, 0)), g.x), mix(tint(k + ivec2(0, 1)), tint(k + ivec2(1, 1)), g.x), g.y);
    y = (y - 16.0) / 219.0;
    c = (c - 128.0) / 224.0;
    colour = vec4(clamp(vec3(y + 1.5748 * c.y, y - 0.1873 * c.x - 0.4681 * c.y, y + 1.8556 * c.x), 0.0, 1.0), 1.0);
}
)";

} // namespace

struct ClipPlayer::State
{
    std::shared_ptr<const std::string> file;
    service::mp4::Clip clip;
    Decoder decoder;
    gfx::Canvas target;
    GLuint program = 0, vao = 0, buffer = 0;
    int module = -1;             // what loading the library said, -1 before
    bool unusable = false;       // no decoder in this run of the app
    bool playable = false;       // this file
    bool drawn = false;          // `target` has a picture of it
    std::size_t sent = 0;        // pictures handed in, this time round
    std::size_t out = 0;         // pictures shown, this time round
    Picture ready;               // the next one, waiting for its time
    float at = 0.0f;             // where the clip is, in seconds; below 0 just before it starts again
    std::int64_t last = 0;       // show() was called
    std::vector<std::uint8_t> unit;
    // For the log:
    unsigned shown = 0, rounds = 0;
    std::int64_t slowest = 0;

    void close()
    {
        if (playable)
            sys::log("[CLIP] closed: %u pictures, %u times round, slowest step %lld us", shown, rounds,
                     static_cast<long long>(slowest));
        if (!decoder.close())
            unusable = true;
        file = nullptr;
        ready = {};
        playable = drawn = false;
        sent = out = 0;
        at = 0.0f;
        shown = rounds = 0;
        slowest = 0;
    }

    void refuse() // the cover shows again, and this file is not tried once more
    {
        const auto broken = file;
        close();
        file = broken;
    }

    // Once.
    void prepare()
    {
        if (module == -1)
        {
            module = sceSysmoduleLoadModule(0xCF); // libSceVideodec2
            program = module == 0 ? gfx::build_program("clip", kVertex, kFragment) : 0;
            if (program)
            {
                glGenVertexArrays(1, &vao);
                glGenBuffers(1, &buffer);
            }
            else
                unusable = true;
            sys::log("[CLIP] video library: 0x%08x", static_cast<unsigned>(module));
        }
    }

    bool open()
    {
        const std::int64_t began = sys::monotonic_us();
        prepare();
        if (unusable)
            return false;
        if (!service::mp4::read(*file, clip))
        {
            sys::log("[CLIP] not a clip we can play");
            return false;
        }
        const std::optional<service::VideoSize> v = service::h264_size(clip.headers.data(), clip.headers.size());
        if (!v || v->coded_w > kMostHeight || v->coded_h > kMostHeight)
        {
            sys::log("[CLIP] %ux%u: not a size we can play", v ? v->w : 0, v ? v->h : 0);
            return false;
        }
        std::size_t most = 0;
        for (const service::mp4::Picture &p : clip.pictures)
            most = std::max<std::size_t>(most, p.size);
        most = most * (clip.length_bytes < 4 ? 4 : 1) + clip.headers.size(); // short lengths become start codes of 4
        if (!decoder.open(*v, v->coded_w, v->coded_h, most) || !target.create(static_cast<int>(v->w), static_cast<int>(v->h), 1))
            return false;
        sys::log("[CLIP] %ux%u, %zu pictures in %.2f s, %u kept for reference; opened in %lld ms", v->w, v->h,
                 clip.pictures.size(), static_cast<double>(clip.length), v->references,
                 static_cast<long long>((sys::monotonic_us() - began) / 1000));
        return true;
    }

    // One call of the decoder: a picture may be ready after it. At the clip's end it starts again.
    bool step()
    {
        const std::size_t count = clip.pictures.size();
        if (out < count)
        {
            const std::int64_t began = sys::monotonic_us();
            const bool feeding = sent < count;
            if ((feeding && !service::mp4::annex_b(*file, clip, sent, unit)) || !decoder.step(feeding ? &unit : nullptr, &ready))
                return false;
            sent += feeding;
            slowest = std::max(slowest, sys::monotonic_us() - began);
            if (feeding || ready.data)
                return true;
            sys::log("[CLIP] %zu pictures came out of %zu", out, count);
            if (out == 0)
                return false;
        }
        const int rc = sceVideodec2Reset(decoder.handle);
        if (rc != 0)
            return decoder.failed("reset", rc);
        sent = out = 0;
        at = std::max(at - clip.length, -clip.length);
        ++rounds;
        return true;
    }

    void draw()
    {
        const auto bytes = static_cast<GLsizeiptr>(std::size_t(ready.pitch) * ready.rows * 3 / 2);
        const service::VideoSize &v = decoder.video;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffer);
        glBufferData(GL_SHADER_STORAGE_BUFFER, bytes, nullptr, GL_STREAM_DRAW);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, bytes, ready.data);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
        target.bind();
        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);
        glUseProgram(program);
        glBindVertexArray(vao);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buffer);
        glUniform2i(0, static_cast<GLint>(ready.pitch), static_cast<GLint>(ready.rows));
        glUniform4i(1, static_cast<GLint>(v.left), static_cast<GLint>(v.top), static_cast<GLint>(v.w), static_cast<GLint>(v.h));
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        // As the app's renderer expects it.
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
        glBindVertexArray(0);
        glUseProgram(0);
        glEnable(GL_BLEND);
        target.unbind();
        ready = {};
        drawn = true;
        ++shown;
    }
};

ClipPlayer::ClipPlayer() : s_(std::make_unique<State>()) {}
ClipPlayer::~ClipPlayer() = default; // the app ends with it

void ClipPlayer::prepare()
{
    State &s = *s_;
    s.prepare();
    if (s.unusable || s.playable)
        return;
    // The first decoder and the first picture take longer than all later ones: a black one, never shown.
    const std::int64_t began = sys::monotonic_us();
    constexpr std::uint32_t w = 720, h = 1280;
    if (s.decoder.open({w, h, w, h}, w, h, 1 << 20) && s.target.create(w, h, 1))
    {
        std::memset(s.decoder.frames.at, 0, std::size_t(w) * h * 3 / 2);
        s.ready = {static_cast<const std::uint8_t *>(s.decoder.frames.at), w, h};
        s.draw();
    }
    s.close();
    sys::log("[CLIP] ready after %lld ms", static_cast<long long>((sys::monotonic_us() - began) / 1000));
}

ClipPlayer::Shown ClipPlayer::show(const std::shared_ptr<const std::string> &file, bool playing)
{
    State &s = *s_;
    const std::int64_t now = sys::monotonic_us();
    if (file != s.file)
    {
        s.close();
        s.file = file;
        s.playable = file && s.open();
        if (file && !s.playable)
            s.refuse();
        s.last = now;
    }
    if (!s.playable)
        return {};
    if (playing)
        s.at += std::min(static_cast<float>(now - s.last) / 1e6f, 0.1f);
    s.last = now;
    // The next picture is made ready before its time. A few steps a frame at most: the decoder holds
    // pictures back, so the first one takes several.
    for (int steps = 0; steps < 3;)
    {
        if (s.ready.data)
        {
            const float due = s.clip.times[s.out];
            if (s.at < due)
                break;
            s.at = std::min(s.at, due + 0.25f); // too slow: play slower, do not race after it
            s.draw();
            ++s.out;
            continue;
        }
        ++steps;
        if (!s.step())
        {
            s.refuse();
            return {};
        }
    }
    if (!s.drawn)
        return {};
    return {s.target.texture(), s.target.width(), s.target.height()};
}

void ClipPlayer::pump()
{
    if (s_->playable && sys::monotonic_us() - s_->last > 5000000)
        s_->close();
}

} // namespace hui::ps5
