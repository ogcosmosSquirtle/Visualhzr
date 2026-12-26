// The Mac and Linux side of GpuDevice.h: OpenGL 3.2, with no window.  Included once, by suite_core_gpu.cpp.
#pragma once
#include "GpuDevice.h"
#include "GpuPasses.h"
#include <cstddef>
#include <dlfcn.h>

namespace suite::gpu
{

/** An OpenGL context with no window of its own, and the functions it offers (looked up at run time: the
    plugin does not link to OpenGL, so a computer without it still loads the plugin). */
class OffscreenContext
{
public:
    ~OffscreenContext() { close(); }

    bool open (std::string& why)
    {
       #ifdef __APPLE__
        library = dlopen ("/System/Library/Frameworks/OpenGL.framework/OpenGL", RTLD_LAZY | RTLD_LOCAL);
        if (library == nullptr) { why = "OpenGL is missing"; return false; }
        auto choose  = (int (*) (const int*, void**, int*)) dlsym (library, "CGLChoosePixelFormat");
        auto create  = (int (*) (void*, void*, void**)) dlsym (library, "CGLCreateContext");
        auto current = (int (*) (void*)) dlsym (library, "CGLSetCurrentContext");
        auto drop    = (int (*) (void*)) dlsym (library, "CGLDestroyPixelFormat");
        if (choose == nullptr || create == nullptr || current == nullptr || drop == nullptr) { why = "OpenGL is damaged"; return false; }
        void* format = nullptr;
        int found = 0;
        // profile 3.2 core (99, 0x3200); accelerated (73); the integrated card is welcome too (96)
        const int real[] = { 99, 0x3200, 73, 96, 0 }, any[] = { 99, 0x3200, 0 };
        if (choose (real, &format, &found) != 0 || format == nullptr)
            if (choose (any, &format, &found) != 0 || format == nullptr) { why = "no graphics card with OpenGL 3.2"; return false; }
        const bool made = create (format, nullptr, &context) == 0 && context != nullptr;
        drop (format);
        if (! made || current (context) != 0) { why = "the graphics driver refused to start"; return false; }
        return true;

       #else
        library = dlopen ("libEGL.so.1", RTLD_LAZY | RTLD_LOCAL);
        if (library == nullptr) { why = "OpenGL is missing"; return false; }
        auto display    = (void* (*) (void*)) dlsym (library, "eglGetDisplay");
        auto initialise = (unsigned (*) (void*, int*, int*)) dlsym (library, "eglInitialize");
        auto bind       = (unsigned (*) (unsigned)) dlsym (library, "eglBindAPI");
        auto choose     = (unsigned (*) (void*, const int*, void**, int, int*)) dlsym (library, "eglChooseConfig");
        auto create     = (void* (*) (void*, void*, void*, const int*)) dlsym (library, "eglCreateContext");
        auto pbuffer    = (void* (*) (void*, void*, const int*)) dlsym (library, "eglCreatePbufferSurface");
        auto current    = (unsigned (*) (void*, void*, void*, void*)) dlsym (library, "eglMakeCurrent");
        getExtension    = (void* (*) (const char*)) dlsym (library, "eglGetProcAddress");
        if (! (display && initialise && bind && choose && create && pbuffer && current && getExtension)) { why = "OpenGL is damaged"; return false; }
        dpy = display (nullptr);
        const int wanted[] = { 0x3033, 0x0001, 0x3040, 0x0008, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3038 };   // a pbuffer, OpenGL, 8 bits
        const int version[] = { 0x3098, 3, 0x30FB, 2, 0x30FD, 1, 0x3038 };                                   // 3.2 core
        const int size[] = { 0x3057, 8, 0x3056, 8, 0x3038 };
        void* config = nullptr;
        int found = 0;
        if (dpy == nullptr || ! initialise (dpy, nullptr, nullptr) || ! bind (0x30A2) || ! choose (dpy, wanted, &config, 1, &found) || found < 1)
            { why = "no graphics card with OpenGL 3.2"; return false; }
        context = create (dpy, config, nullptr, version);
        surface = pbuffer (dpy, config, size);
        if (context == nullptr || surface == nullptr || ! current (dpy, surface, surface, context)) { why = "the graphics driver refused to start"; return false; }
        return true;
       #endif
    }

    /** A function of the driver's; null if it has none by that name. */
    void* find (const char* name) const
    {
       #ifdef __APPLE__
        return dlsym (library, name);
       #else
        return getExtension (name);
       #endif
    }

    void close()
    {
       #ifdef __APPLE__
        if (context != nullptr)
        {
            if (auto current = (int (*) (void*)) dlsym (library, "CGLSetCurrentContext")) current (nullptr);
            if (auto drop = (int (*) (void*)) dlsym (library, "CGLDestroyContext")) drop (context);
            context = nullptr;
        }
        if (library != nullptr) { dlclose (library); library = nullptr; }
       #else
        if (dpy != nullptr)
        {
            // (the display itself is shared by the whole process: other parts of a DAW may be using it)
            if (auto current = (unsigned (*) (void*, void*, void*, void*)) dlsym (library, "eglMakeCurrent")) current (dpy, nullptr, nullptr, nullptr);
            if (auto drop = (unsigned (*) (void*, void*)) dlsym (library, "eglDestroySurface"); drop != nullptr && surface != nullptr) drop (dpy, surface);
            if (auto drop = (unsigned (*) (void*, void*)) dlsym (library, "eglDestroyContext"); drop != nullptr && context != nullptr) drop (dpy, context);
            dpy = nullptr; context = nullptr; surface = nullptr;
        }
        library = nullptr;          // (Mesa does not like being unloaded while threads of its own may still end)
       #endif
    }

private:
    void* library = nullptr;
    void* context = nullptr;
   #ifndef __APPLE__
    void* dpy = nullptr;
    void* surface = nullptr;
    void* (*getExtension) (const char*) = nullptr;
   #endif
};

/** The few OpenGL functions used, and their constants (names as in the specification, without the GL_). */
struct GL
{
    using uint = unsigned int;
    enum : uint
    {
        TEXTURE_2D = 0x0DE1, TEXTURE0 = 0x84C0, MIN_FILTER = 0x2801, MAG_FILTER = 0x2800, WRAP_S = 0x2802, WRAP_T = 0x2803,
        LINEAR = 0x2601, LINEAR_MIPMAP_LINEAR = 0x2703, CLAMP_TO_EDGE = 0x812F, RGBA16F = 0x881A, RGBA8 = 0x8058, RGBA = 0x1908, BGRA = 0x80E1,
        UNSIGNED_BYTE = 0x1401, FLOAT = 0x1406, UNSIGNED_INT_8_8_8_8_REV = 0x8367, FRAMEBUFFER = 0x8D40, COLOR_ATTACHMENT0 = 0x8CE0,
        FRAMEBUFFER_COMPLETE = 0x8CD5, VERTEX_SHADER = 0x8B31, FRAGMENT_SHADER = 0x8B30, COMPILE_STATUS = 0x8B81, LINK_STATUS = 0x8B82,
        TRIANGLES = 0x0004, RENDERER = 0x1F01, VERSION = 0x1F02, BLEND = 0x0BE2, DEPTH_TEST = 0x0B71, SCISSOR_TEST = 0x0C11,
        PACK_ROW_LENGTH = 0x0D02, PACK_ALIGNMENT = 0x0D05, UNPACK_ALIGNMENT = 0x0CF5, UNPACK_ROW_LENGTH = 0x0CF2,
        RGBA16 = 0x805B, UNSIGNED_SHORT = 0x1403, REPEAT = 0x2901, RGBA32F = 0x8814, NEAREST = 0x2600,
        PIXEL_PACK_BUFFER = 0x88EB, STREAM_READ = 0x88E1, MAP_READ_BIT = 0x0001, SYNC_GPU_COMMANDS_COMPLETE = 0x9117,
        SYNC_FLUSH_COMMANDS_BIT = 0x00000001, TIMEOUT_EXPIRED = 0x911B, WAIT_FAILED = 0x911D, TIME_ELAPSED = 0x88BF, QUERY_RESULT = 0x8866
    };

   #define SUITE_GL_FUNCTIONS(X) \
        X (const unsigned char*, GetString, (uint)) \
        X (uint, GetError, ()) \
        X (void, Viewport, (int, int, int, int)) \
        X (void, Disable, (uint)) \
        X (void, GenTextures, (int, uint*)) \
        X (void, DeleteTextures, (int, const uint*)) \
        X (void, BindTexture, (uint, uint)) \
        X (void, TexParameteri, (uint, uint, int)) \
        X (void, TexImage2D, (uint, int, int, int, int, int, uint, uint, const void*)) \
        X (void, TexSubImage2D, (uint, int, int, int, int, int, uint, uint, const void*)) \
        X (void, PixelStorei, (uint, int)) \
        X (void, ReadPixels, (int, int, int, int, uint, uint, void*)) \
        X (void, DrawArrays, (uint, int, int)) \
        X (void, ActiveTexture, (uint)) \
        X (void, GenerateMipmap, (uint)) \
        X (void, GenFramebuffers, (int, uint*)) \
        X (void, DeleteFramebuffers, (int, const uint*)) \
        X (void, BindFramebuffer, (uint, uint)) \
        X (void, FramebufferTexture2D, (uint, uint, uint, uint, int)) \
        X (uint, CheckFramebufferStatus, (uint)) \
        X (void, GenVertexArrays, (int, uint*)) \
        X (void, DeleteVertexArrays, (int, const uint*)) \
        X (void, BindVertexArray, (uint)) \
        X (uint, CreateShader, (uint)) \
        X (void, ShaderSource, (uint, int, const char* const*, const int*)) \
        X (void, CompileShader, (uint)) \
        X (void, GetShaderiv, (uint, uint, int*)) \
        X (void, GetShaderInfoLog, (uint, int, int*, char*)) \
        X (void, DeleteShader, (uint)) \
        X (uint, CreateProgram, ()) \
        X (void, AttachShader, (uint, uint)) \
        X (void, LinkProgram, (uint)) \
        X (void, GetProgramiv, (uint, uint, int*)) \
        X (void, GetProgramInfoLog, (uint, int, int*, char*)) \
        X (void, DeleteProgram, (uint)) \
        X (void, UseProgram, (uint)) \
        X (int,  GetUniformLocation, (uint, const char*)) \
        X (void, Uniform1i, (int, int)) \
        X (void, Uniform4fv, (int, int, const float*)) \
        X (void, GenBuffers, (int, uint*)) \
        X (void, DeleteBuffers, (int, const uint*)) \
        X (void, BindBuffer, (uint, uint)) \
        X (void, BufferData, (uint, std::ptrdiff_t, const void*, uint)) \
        X (void*, MapBufferRange, (uint, std::ptrdiff_t, std::ptrdiff_t, uint)) \
        X (unsigned char, UnmapBuffer, (uint)) \
        X (void*, FenceSync, (uint, uint)) \
        X (uint, ClientWaitSync, (void*, uint, unsigned long long)) \
        X (void, DeleteSync, (void*))

    // (newer than OpenGL 3.2: without them the card's own time is not known)
    void (*GenQueries) (int, uint*) = nullptr;
    void (*BeginQuery) (uint, uint) = nullptr;
    void (*EndQuery) (uint) = nullptr;
    void (*GetQueryObjectui64v) (uint, uint, unsigned long long*) = nullptr;

   #define X(result, name, args) result (*name) args = nullptr;
    SUITE_GL_FUNCTIONS (X)
   #undef X

    bool load (const OffscreenContext& c)
    {
        bool all = true;
       #define X(result, name, args) name = (result (*) args) c.find ("gl" #name); all = all && name != nullptr;
        SUITE_GL_FUNCTIONS (X)
       #undef X
        GenQueries = (decltype (GenQueries)) c.find ("glGenQueries");
        BeginQuery = (decltype (BeginQuery)) c.find ("glBeginQuery");
        EndQuery = (decltype (EndQuery)) c.find ("glEndQuery");
        GetQueryObjectui64v = (decltype (GetQueryObjectui64v)) c.find ("glGetQueryObjectui64v");
        return all;
    }
   #undef SUITE_GL_FUNCTIONS
};

struct OpenGL final : Device
{
    OffscreenContext context;
    GL gl;
    struct Pass { GL::uint id = 0; int numbers = -1; } passes[maxPasses];
    struct Picture { GL::uint texture = 0, buffer = 0; int w = 0, h = 0; Points points = Points::bytes; } pictures[maxPictures];
    /** A picture on its way: its copy, how to hear that it is there, and the time that its two halves took. */
    struct Way { GL::uint copy = 0, times[2] {}; void* done = nullptr; int w = 0, h = 0; bool timed = false; } ways[maxUnderWay];
    int oldest = 0, underWay = 0;
    GL::uint corners = 0;

    // (pictures and passes go with the context)

    bool open (bool allowPretend, std::string& why)
    {
        if (! context.open (why)) return false;
        if (auto getString = (const unsigned char* (*) (GL::uint)) context.find ("glGetString"))
            if (auto* name = getString (GL::RENDERER)) card = (const char*) name;
        for (auto* p : { "llvmpipe", "softpipe", "Software", "SwiftShader" })
            if (card.find (p) != std::string::npos) pretend = true;
        if (pretend && ! allowPretend) { why = "no graphics driver in use here (" + card + ")"; return false; }
        if (! gl.load (context)) { why = "the graphics card has no OpenGL 3.2"; return false; }
        gl.GenVertexArrays (1, &corners);
        gl.BindVertexArray (corners);
        for (auto f : { GL::BLEND, GL::DEPTH_TEST, GL::SCISSOR_TEST }) gl.Disable (f);
        return true;
    }

    bool prepare (int pass, std::string& why) override
    {
        auto compile = [&] (GL::uint kind, const std::vector<const char*>& parts) -> GL::uint
        {
            const auto s = gl.CreateShader (kind);
            gl.ShaderSource (s, (int) parts.size(), parts.data(), nullptr);
            gl.CompileShader (s);
            int ok = 0;
            gl.GetShaderiv (s, GL::COMPILE_STATUS, &ok);
            if (ok != 0) return s;
            char log[2048] {};
            gl.GetShaderInfoLog (s, (int) sizeof (log) - 1, nullptr, log);
            why = log;
            gl.DeleteShader (s);
            return 0;
        };
        std::vector<const char*> parts { shaders::glsl };
        for (auto* part : passText (pass)) parts.push_back (part);
        const auto v = compile (GL::VERTEX_SHADER, { shaders::glslVertex });
        const auto f = v != 0 ? compile (GL::FRAGMENT_SHADER, parts) : 0;
        if (f == 0) { if (v != 0) gl.DeleteShader (v); return false; }
        const auto id = gl.CreateProgram();
        gl.AttachShader (id, v); gl.AttachShader (id, f);
        gl.LinkProgram (id);
        gl.DeleteShader (v); gl.DeleteShader (f);
        int ok = 0;
        gl.GetProgramiv (id, GL::LINK_STATUS, &ok);
        if (ok == 0)
        {
            char log[2048] {};
            gl.GetProgramInfoLog (id, (int) sizeof (log) - 1, nullptr, log);
            why = log;
            gl.DeleteProgram (id);
            return false;
        }
        passes[pass] = { id, gl.GetUniformLocation (id, "uData") };
        gl.UseProgram (id);
        const char* const names[] = { "uTexture0", "uTexture1", "uTexture2" };
        for (int i = 0; i < 3; ++i)
            if (const int at = gl.GetUniformLocation (id, names[i]); at >= 0) gl.Uniform1i (at, i);
        return true;
    }

    bool make (int id, int width, int height, Points points) override
    {
        auto& p = pictures[id];
        if (p.texture != 0 && p.w == width && p.h == height && p.points == points) return true;
        drop (p);
        p.w = width; p.h = height; p.points = points;
        const bool wide = points != Points::bytes;
        gl.GenTextures (1, &p.texture);
        gl.BindTexture (GL::TEXTURE_2D, p.texture);
        gl.TexImage2D (GL::TEXTURE_2D, 0, (int) (points == Points::exact ? GL::RGBA32F : (wide ? GL::RGBA16F : GL::RGBA8)), width, height, 0, GL::RGBA, wide ? GL::FLOAT : GL::UNSIGNED_BYTE, nullptr);
        smoothEdges (GL::LINEAR);
        if (points == Points::exact) for (auto f : { GL::MIN_FILTER, GL::MAG_FILTER }) gl.TexParameteri (GL::TEXTURE_2D, f, (int) GL::NEAREST);
        gl.GenFramebuffers (1, &p.buffer);
        gl.BindFramebuffer (GL::FRAMEBUFFER, p.buffer);
        gl.FramebufferTexture2D (GL::FRAMEBUFFER, GL::COLOR_ATTACHMENT0, GL::TEXTURE_2D, p.texture, 0);
        return gl.CheckFramebufferStatus (GL::FRAMEBUFFER) == GL::FRAMEBUFFER_COMPLETE;
    }

    bool load (int id, const void* pixels, int bytesPerLine, int width, int height) override
    {
        auto& p = pictures[id];
        drop (p);
        p.w = width; p.h = height; p.points = Points::bytes;
        gl.GenTextures (1, &p.texture);
        gl.BindTexture (GL::TEXTURE_2D, p.texture);
        gl.PixelStorei (GL::UNPACK_ALIGNMENT, 4);
        gl.PixelStorei (GL::UNPACK_ROW_LENGTH, bytesPerLine / 4);
        gl.TexImage2D (GL::TEXTURE_2D, 0, (int) GL::RGBA8, width, height, 0, GL::BGRA, GL::UNSIGNED_INT_8_8_8_8_REV, pixels);
        gl.PixelStorei (GL::UNPACK_ROW_LENGTH, 0);
        gl.GenerateMipmap (GL::TEXTURE_2D);
        smoothEdges (GL::LINEAR_MIPMAP_LINEAR);
        return gl.GetError() == 0;
    }

    bool feed (int id, const unsigned short* figures, int width, int height, bool tiles) override
    {
        auto& p = pictures[id];
        const bool same = p.texture != 0 && p.w == width && p.h == height;
        if (! same) { drop (p); p.w = width; p.h = height; p.points = Points::bytes; gl.GenTextures (1, &p.texture); }
        gl.BindTexture (GL::TEXTURE_2D, p.texture);
        gl.PixelStorei (GL::UNPACK_ALIGNMENT, 4);
        if (same) gl.TexSubImage2D (GL::TEXTURE_2D, 0, 0, 0, width, height, GL::RGBA, GL::UNSIGNED_SHORT, figures);
        else      gl.TexImage2D (GL::TEXTURE_2D, 0, (int) GL::RGBA16, width, height, 0, GL::RGBA, GL::UNSIGNED_SHORT, figures);
        if (tiles) gl.GenerateMipmap (GL::TEXTURE_2D);
        smoothEdges (tiles ? GL::LINEAR_MIPMAP_LINEAR : GL::LINEAR, tiles);
        return gl.GetError() == 0;
    }

    void draw (int pass, int to, std::initializer_list<int> from, const float (&numbers)[numNumbers][4]) override
    {
        const auto& t = pictures[to];
        gl.BindFramebuffer (GL::FRAMEBUFFER, t.buffer);
        gl.Viewport (0, 0, t.w, t.h);
        gl.UseProgram (passes[pass].id);
        GL::uint unit = GL::TEXTURE0;
        for (int f : from)
        {
            gl.ActiveTexture (unit++);
            gl.BindTexture (GL::TEXTURE_2D, pictures[f].texture);
        }
        gl.ActiveTexture (GL::TEXTURE0);
        gl.Uniform4fv (passes[pass].numbers, numNumbers, &numbers[0][0]);
        gl.DrawArrays (GL::TRIANGLES, 0, 3);
    }

    void begin() override
    {
        auto& way = ways[(oldest + underWay) % maxUnderWay];
        way.timed = false;
        if (gl.GenQueries == nullptr || gl.BeginQuery == nullptr || gl.EndQuery == nullptr || gl.GetQueryObjectui64v == nullptr) return;
        if (way.times[0] == 0) gl.GenQueries (2, way.times);
        if (way.times[0] == 0) return;
        gl.BeginQuery (GL::TIME_ELAPSED, way.times[0]);
        way.timed = true;
    }

    void worldDone() override
    {
        auto& way = ways[(oldest + underWay) % maxUnderWay];
        if (! way.timed) return;
        gl.EndQuery (GL::TIME_ELAPSED);
        gl.BeginQuery (GL::TIME_ELAPSED, way.times[1]);
    }

    bool send (int id) override
    {
        const auto& p = pictures[id];
        auto& way = ways[(oldest + underWay) % maxUnderWay];
        if (way.copy == 0) gl.GenBuffers (1, &way.copy);
        gl.BindBuffer (GL::PIXEL_PACK_BUFFER, way.copy);
        if (way.w != p.w || way.h != p.h)
        {
            gl.BufferData (GL::PIXEL_PACK_BUFFER, (std::ptrdiff_t) p.w * p.h * 4, nullptr, GL::STREAM_READ);
            way.w = p.w; way.h = p.h;
        }
        gl.BindFramebuffer (GL::FRAMEBUFFER, p.buffer);
        gl.PixelStorei (GL::PACK_ALIGNMENT, 4);
        gl.PixelStorei (GL::PACK_ROW_LENGTH, 0);
        gl.ReadPixels (0, 0, p.w, p.h, GL::BGRA, GL::UNSIGNED_INT_8_8_8_8_REV, nullptr);
        gl.BindBuffer (GL::PIXEL_PACK_BUFFER, 0);
        if (way.timed) gl.EndQuery (GL::TIME_ELAPSED);
        way.done = gl.FenceSync (GL::SYNC_GPU_COMMANDS_COMPLETE, 0);
        ++underWay;
        return way.done != nullptr && gl.GetError() == 0;
    }

    int receive (void* pixels, int bytesPerLine, bool wait, float& world, float& rest) override
    {
        world = rest = -1.0f;
        if (underWay == 0) return -1;
        auto& way = ways[oldest];
        const auto state = gl.ClientWaitSync (way.done, GL::SYNC_FLUSH_COMMANDS_BIT, wait ? 30000000000ull : 0ull);
        if (state == GL::TIMEOUT_EXPIRED && ! wait) return 0;
        gl.DeleteSync (way.done);
        way.done = nullptr;
        oldest = (oldest + 1) % maxUnderWay; --underWay;
        if (state == GL::TIMEOUT_EXPIRED || state == GL::WAIT_FAILED) return -1;
        gl.BindBuffer (GL::PIXEL_PACK_BUFFER, way.copy);
        const auto* from = static_cast<const char*> (gl.MapBufferRange (GL::PIXEL_PACK_BUFFER, 0, (std::ptrdiff_t) way.w * way.h * 4, GL::MAP_READ_BIT));
        if (from != nullptr)
            for (int y = 0; y < way.h; ++y)
                std::memcpy (static_cast<char*> (pixels) + (std::ptrdiff_t) y * bytesPerLine, from + (std::ptrdiff_t) y * way.w * 4, (size_t) way.w * 4);
        gl.UnmapBuffer (GL::PIXEL_PACK_BUFFER);
        gl.BindBuffer (GL::PIXEL_PACK_BUFFER, 0);
        if (way.timed)
        {
            unsigned long long ns[2] {};
            for (int i = 0; i < 2; ++i) gl.GetQueryObjectui64v (way.times[i], GL::QUERY_RESULT, &ns[i]);
            if (ns[0] > 0) { world = (float) ((double) ns[0] * 1.0e-6); rest = (float) ((double) ns[1] * 1.0e-6); }       // (some drivers count nothing)
        }
        return from != nullptr && gl.GetError() == 0 ? 1 : -1;
    }

private:
    void smoothEdges (GL::uint smaller, bool repeats = false)
    {
        gl.TexParameteri (GL::TEXTURE_2D, GL::MIN_FILTER, (int) smaller);
        gl.TexParameteri (GL::TEXTURE_2D, GL::MAG_FILTER, (int) GL::LINEAR);
        for (auto f : { GL::WRAP_S, GL::WRAP_T }) gl.TexParameteri (GL::TEXTURE_2D, f, (int) (repeats ? GL::REPEAT : GL::CLAMP_TO_EDGE));
    }
    void drop (Picture& p)
    {
        if (p.buffer != 0)  gl.DeleteFramebuffers (1, &p.buffer);
        if (p.texture != 0) gl.DeleteTextures (1, &p.texture);
        p.buffer = p.texture = 0;
    }
};

std::vector<std::string> cardNames()        { return {}; }

std::unique_ptr<Device> openDevice (const std::string&, bool allowPretend, std::string& why)
{
    auto d = std::make_unique<OpenGL>();
    if (d->open (allowPretend, why)) return d;
    return nullptr;
}

} // namespace suite::gpu
