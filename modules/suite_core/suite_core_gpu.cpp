// The graphics-card side of the suite, compiled on its own: it needs the operating systems' headers.
// Nothing here is loaded, and no graphics driver is touched, until a RoadRenderer is made.
#include "suite_core.h"
#include "gui/GpuScene.h"
#include "gui/GpuRoadShaders.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #define SUITE_GL __stdcall
#else
 #include <dlfcn.h>
 #define SUITE_GL
#endif

namespace suite::gpu
{

//==============================================================================
/** An OpenGL context with no window of its own, and the functions it offers (looked up at run time: the
    plugin does not link to OpenGL, so a computer without it still loads the plugin). */
class OffscreenContext
{
public:
    ~OffscreenContext() { close(); }

    bool open (juce::String& why)
    {
       #if JUCE_WINDOWS
        library = LoadLibraryW (L"opengl32.dll");
        if (library == nullptr) { why = "OpenGL is missing"; return false; }
        auto create  = (HGLRC (WINAPI*) (HDC)) (void*) GetProcAddress (library, "wglCreateContext");
        auto current = (BOOL (WINAPI*) (HDC, HGLRC)) (void*) GetProcAddress (library, "wglMakeCurrent");
        getExtension = (PROC (WINAPI*) (LPCSTR)) (void*) GetProcAddress (library, "wglGetProcAddress");
        if (create == nullptr || current == nullptr || getExtension == nullptr) { why = "OpenGL is damaged"; return false; }

        // a window nobody sees: message-only, so that the system's broadcasts never wait for this thread
        className = L"VisualhzrGpu" + std::to_wstring ((juce::uint64) (juce::pointer_sized_uint) this);
        WNDCLASSW wc {};
        wc.style = CS_OWNDC;
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW (nullptr);
        wc.lpszClassName = className.c_str();
        RegisterClassW (&wc);
        for (HWND parent : { (HWND) HWND_MESSAGE, (HWND) nullptr })
        {
            window = CreateWindowExW (0, className.c_str(), L"", WS_POPUP, 0, 0, 8, 8, parent, nullptr, wc.hInstance, nullptr);
            if (window == nullptr) continue;
            dc = GetDC (window);
            PIXELFORMATDESCRIPTOR pf {};
            pf.nSize = sizeof (pf); pf.nVersion = 1;
            pf.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL;
            pf.iPixelType = PFD_TYPE_RGBA; pf.cColorBits = 32;
            if (const int format = ChoosePixelFormat (dc, &pf); format != 0 && SetPixelFormat (dc, format, &pf))
                context = create (dc);
            if (context != nullptr) break;
            ReleaseDC (window, dc); DestroyWindow (window);
            dc = nullptr; window = nullptr;
        }
        if (context == nullptr || ! current (dc, context)) { why = "the graphics driver refused to start"; return false; }
        return true;

       #elif JUCE_MAC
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
       #if JUCE_WINDOWS
        auto p = (void*) getExtension (name);
        const auto n = (juce::pointer_sized_int) p;
        if (n >= -1 && n <= 3) p = (void*) GetProcAddress (library, name);         // (1, 2, 3 and -1 also mean "none")
        return p;
       #elif JUCE_MAC
        return dlsym (library, name);
       #else
        return getExtension (name);
       #endif
    }

    void close()
    {
       #if JUCE_WINDOWS
        if (context != nullptr)
        {
            if (auto current = (BOOL (WINAPI*) (HDC, HGLRC)) (void*) GetProcAddress (library, "wglMakeCurrent")) current (nullptr, nullptr);
            if (auto drop = (BOOL (WINAPI*) (HGLRC)) (void*) GetProcAddress (library, "wglDeleteContext")) drop (context);
            context = nullptr;
        }
        if (window != nullptr) { ReleaseDC (window, dc); DestroyWindow (window); window = nullptr; }
        if (! className.empty()) UnregisterClassW (className.c_str(), GetModuleHandleW (nullptr));
        if (library != nullptr) { FreeLibrary (library); library = nullptr; }
       #elif JUCE_MAC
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

    /** Windows: a thread that owns a window must look after its messages. */
    static void pump()
    {
       #if JUCE_WINDOWS
        MSG m;
        while (PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW (&m);
       #endif
    }

private:
   #if JUCE_WINDOWS
    HMODULE library = nullptr;
    HWND window = nullptr;
    HDC dc = nullptr;
    HGLRC context = nullptr;
    PROC (WINAPI* getExtension) (LPCSTR) = nullptr;
    std::wstring className;
   #else
    void* library = nullptr;
    void* context = nullptr;
    void* dpy = nullptr;
    void* surface = nullptr;
    void* (*getExtension) (const char*) = nullptr;
   #endif
};

//==============================================================================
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
        PACK_ROW_LENGTH = 0x0D02, PACK_ALIGNMENT = 0x0D05, UNPACK_ALIGNMENT = 0x0CF5, UNPACK_ROW_LENGTH = 0x0CF2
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
        X (void, Uniform1fv, (int, int, const float*)) \
        X (void, Uniform2fv, (int, int, const float*)) \
        X (void, Uniform3fv, (int, int, const float*)) \
        X (void, Uniform4fv, (int, int, const float*))

   #define X(result, name, args) result (SUITE_GL* name) args = nullptr;
    SUITE_GL_FUNCTIONS (X)
   #undef X

    bool load (const OffscreenContext& c)
    {
        bool all = true;
       #define X(result, name, args) name = (result (SUITE_GL*) args) c.find ("gl" #name); all = all && name != nullptr;
        SUITE_GL_FUNCTIONS (X)
       #undef X
        return all;
    }
   #undef SUITE_GL_FUNCTIONS
};

/** A picture on the card that can be drawn into. */
struct Target
{
    GL::uint texture = 0, buffer = 0;
    int w = 0, h = 0;

    bool make (GL& gl, int width, int height, bool wide)
    {
        if (texture != 0 && w == width && h == height) return true;
        drop (gl);
        w = width; h = height;
        gl.GenTextures (1, &texture);
        gl.BindTexture (GL::TEXTURE_2D, texture);
        gl.TexImage2D (GL::TEXTURE_2D, 0, (int) (wide ? GL::RGBA16F : GL::RGBA8), w, h, 0, GL::RGBA, wide ? GL::FLOAT : GL::UNSIGNED_BYTE, nullptr);
        for (auto f : { GL::MIN_FILTER, GL::MAG_FILTER }) gl.TexParameteri (GL::TEXTURE_2D, f, (int) GL::LINEAR);
        for (auto f : { GL::WRAP_S, GL::WRAP_T })         gl.TexParameteri (GL::TEXTURE_2D, f, (int) GL::CLAMP_TO_EDGE);
        gl.GenFramebuffers (1, &buffer);
        gl.BindFramebuffer (GL::FRAMEBUFFER, buffer);
        gl.FramebufferTexture2D (GL::FRAMEBUFFER, GL::COLOR_ATTACHMENT0, GL::TEXTURE_2D, texture, 0);
        return gl.CheckFramebufferStatus (GL::FRAMEBUFFER) == GL::FRAMEBUFFER_COMPLETE;
    }
    void drop (GL& gl)
    {
        if (buffer != 0)  gl.DeleteFramebuffers (1, &buffer);
        if (texture != 0) gl.DeleteTextures (1, &texture);
        buffer = texture = 0; w = h = 0;
    }
    void begin (GL& gl) const
    {
        gl.BindFramebuffer (GL::FRAMEBUFFER, buffer);
        gl.Viewport (0, 0, w, h);
    }
};

struct Program
{
    GL::uint id = 0;

    bool make (GL& gl, std::initializer_list<const char*> fragment, juce::String& log)
    {
        auto compile = [&] (GL::uint kind, const char* const* parts, int num) -> GL::uint
        {
            const auto s = gl.CreateShader (kind);
            gl.ShaderSource (s, num, parts, nullptr);
            gl.CompileShader (s);
            int ok = 0;
            gl.GetShaderiv (s, GL::COMPILE_STATUS, &ok);
            if (ok != 0) return s;
            char text[2048] {};
            gl.GetShaderInfoLog (s, (int) sizeof (text) - 1, nullptr, text);
            log = juce::String::fromUTF8 (text);
            gl.DeleteShader (s);
            return 0;
        };
        const auto v = compile (GL::VERTEX_SHADER, &shaders::vertex, 1);
        const auto f = v != 0 ? compile (GL::FRAGMENT_SHADER, fragment.begin(), (int) fragment.size()) : 0;
        if (f == 0) { if (v != 0) gl.DeleteShader (v); return false; }
        id = gl.CreateProgram();
        gl.AttachShader (id, v); gl.AttachShader (id, f);
        gl.LinkProgram (id);
        gl.DeleteShader (v); gl.DeleteShader (f);
        int ok = 0;
        gl.GetProgramiv (id, GL::LINK_STATUS, &ok);
        if (ok != 0) return true;
        char text[2048] {};
        gl.GetProgramInfoLog (id, (int) sizeof (text) - 1, nullptr, text);
        log = juce::String::fromUTF8 (text);
        return false;
    }

    int at (GL& gl, const char* name)
    {
        auto [it, isNew] = places.try_emplace (name, -1);
        if (isNew) it->second = gl.GetUniformLocation (id, name);
        return it->second;
    }
    void set (GL& gl, const char* n, int v)                                  { gl.Uniform1i (at (gl, n), v); }
    void set (GL& gl, const char* n, float a)                                { gl.Uniform1fv (at (gl, n), 1, &a); }
    void set (GL& gl, const char* n, float a, float b)                       { const float v[] = { a, b }; gl.Uniform2fv (at (gl, n), 1, v); }
    void set (GL& gl, const char* n, float a, float b, float c)              { const float v[] = { a, b, c }; gl.Uniform3fv (at (gl, n), 1, v); }
    void set (GL& gl, const char* n, float a, float b, float c, float d)     { const float v[] = { a, b, c, d }; gl.Uniform4fv (at (gl, n), 1, v); }

private:
    std::map<std::string, int> places;
};

//==============================================================================
struct RoadRenderer::Impl
{
    mutable juce::CriticalSection lock;         // guards what the two threads share, never held while drawing
    RoadFrame next;
    bool waiting = false;
    juce::Image shown;
    Status status;

    juce::Image signs;                          // drawn on the message thread (fonts), sent to the card once
    std::vector<juce::Image> pool;              // drawing thread only

    juce::Image freeImage (int w, int h)
    {
        for (auto& i : pool)
            if (i.getWidth() == w && i.getHeight() == h && i.getReferenceCount() == 1) return i;
        pool.erase (std::remove_if (pool.begin(), pool.end(), [=] (const juce::Image& i) { return i.getWidth() != w || i.getHeight() != h; }), pool.end());
        pool.push_back (juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType()));
        return pool.back();
    }

    static juce::Image drawSigns()
    {
        constexpr int w = 768, h = 256;
        juce::Image img (juce::Image::ARGB, w, h * 2, true, juce::SoftwareImageType());
        juce::Graphics g (img);
        const char* const texts[] = { "A1  NORTE", "SAIDA 12" };
        for (int k = 0; k < 2; ++k)
        {
            const auto r = juce::Rectangle<int> (0, k * h, w, h).toFloat();
            g.setColour (juce::Colour (0xff0e6a3c));
            g.fillRect (r);
            g.setColour (juce::Colour (0xffeef2ee));
            g.drawRoundedRectangle (r.reduced (14.0f), 18.0f, 9.0f);
            g.setFont (labelFont (104.0f, true));
            g.drawFittedText (texts[k], r.reduced (40.0f, 0.0f).withTrimmedBottom (62.0f).withTrimmedTop (20.0f).toNearestInt(), juce::Justification::centred, 1);
            juce::Path arrow;
            const auto a = r.withTrimmedTop (170.0f).withTrimmedBottom (34.0f).withSizeKeepingCentre (74.0f, 50.0f);
            arrow.addTriangle (a.getX(), a.getY(), a.getRight(), a.getY(), a.getCentreX(), a.getBottom());
            g.fillPath (arrow);
        }
        return img;
    }
};

RoadRenderer::RoadRenderer() : juce::Thread ("Visualhzr graphics card"), impl (std::make_unique<Impl>())
{
    impl->signs = Impl::drawSigns();
    startThread (juce::Thread::Priority::normal);
}

RoadRenderer::~RoadRenderer()
{
    signalThreadShouldExit();
    notify();
    stopThread (20000);         // (a driver may take seconds to prepare the scene the first time)
}

void RoadRenderer::submit (const RoadFrame& f)
{
    {
        const juce::ScopedLock sl (impl->lock);
        impl->next = f;
        impl->waiting = true;
    }
    notify();
}

static juce::CriticalSection& reportLock()      { static juce::CriticalSection l; return l; }
static juce::String& reportText()               { static juce::String s; return s; }

juce::String RoadRenderer::report()             { const juce::ScopedLock sl (reportLock()); return juce::String (reportText().toRawUTF8()); }

static void setReport (const juce::String& s)   { const juce::ScopedLock sl (reportLock()); reportText() = s; }

juce::Image RoadRenderer::latest() const                    { const juce::ScopedLock sl (impl->lock); return impl->shown; }
RoadRenderer::Status RoadRenderer::status() const           { const juce::ScopedLock sl (impl->lock); return impl->status; }

void RoadRenderer::run()
{
    OffscreenContext context;
    GL gl;
    juce::String why, card;
    auto fail = [&] (const juce::String& reason)
    {
        const juce::ScopedLock sl (impl->lock);
        impl->status.state = Status::State::unavailable;
        impl->status.card = card;
        impl->status.why = reason;
        impl->shown = {};
        setReport ((card.isEmpty() ? juce::String() : card + ": ") + "not possible, " + reason);
    };

    if (! context.open (why)) { fail (why); return; }
    if (auto getString = (const unsigned char* (SUITE_GL*) (GL::uint)) context.find ("glGetString"))
        if (auto* name = getString (GL::RENDERER)) card = juce::String::fromUTF8 ((const char*) name);
    for (auto* pretend : { "GDI Generic", "llvmpipe", "softpipe", "Software", "SwiftShader", "Basic Render" })
        if (! allowSoftware && card.containsIgnoreCase (pretend)) { fail ("no graphics driver in use here (" + card + ")"); return; }
    if (! gl.load (context)) { fail ("the graphics card has no OpenGL 3.2"); return; }

    Program scene, shrink, blur, film;
    if (! scene.make (gl, { shaders::roadHead, shaders::roadBody, shaders::roadSurface, shaders::roadLights }, why)
         || ! shrink.make (gl, { shaders::shrink }, why) || ! blur.make (gl, { shaders::blur }, why) || ! film.make (gl, { shaders::film }, why))
    {
        fail ("the graphics driver does not accept the scene: " + why.upToFirstOccurrenceOf ("\n", false, false).substring (0, 160));
        return;
    }

    GL::uint corners = 0, signs = 0;
    gl.GenVertexArrays (1, &corners);
    gl.BindVertexArray (corners);
    for (auto f : { GL::BLEND, GL::DEPTH_TEST, GL::SCISSOR_TEST }) gl.Disable (f);
    {
        const juce::Image::BitmapData px (impl->signs, juce::Image::BitmapData::readOnly);
        gl.GenTextures (1, &signs);
        gl.BindTexture (GL::TEXTURE_2D, signs);
        gl.PixelStorei (GL::UNPACK_ALIGNMENT, 4);
        gl.PixelStorei (GL::UNPACK_ROW_LENGTH, px.lineStride / 4);
        gl.TexImage2D (GL::TEXTURE_2D, 0, (int) GL::RGBA8, px.width, px.height, 0, GL::BGRA, GL::UNSIGNED_INT_8_8_8_8_REV, px.data);
        gl.PixelStorei (GL::UNPACK_ROW_LENGTH, 0);
        gl.GenerateMipmap (GL::TEXTURE_2D);
        gl.TexParameteri (GL::TEXTURE_2D, GL::MIN_FILTER, (int) GL::LINEAR_MIPMAP_LINEAR);
        gl.TexParameteri (GL::TEXTURE_2D, GL::MAG_FILTER, (int) GL::LINEAR);
        for (auto f : { GL::WRAP_S, GL::WRAP_T })         gl.TexParameteri (GL::TEXTURE_2D, f, (int) GL::CLAMP_TO_EDGE);
    }

    Target picture, glow[2], wide[2], result;
    auto use = [&] (int unit, GL::uint texture)
    {
        gl.ActiveTexture (GL::TEXTURE0 + (GL::uint) unit);
        gl.BindTexture (GL::TEXTURE_2D, texture);
    };
    auto draw = [&] { gl.DrawArrays (GL::TRIANGLES, 0, 3); };

    // how many pixels are drawn per pixel shown: more on a fast card (smooth edges), fewer on a slow one
    constexpr float details[] = { 0.4f, 0.5f, 0.6f, 0.75f, 0.85f, 1.0f, 1.25f, 1.5f, 2.0f };
    int detail = 5, highest = 8, sinceChange = 0, reportIn = 1;
    float ms = 0.0f;
    // (a processor pretending to be a card is only for looking at the picture)
    const bool adapts = ! card.containsIgnoreCase ("llvmpipe") && ! card.containsIgnoreCase ("softpipe");

    while (! threadShouldExit())
    {
        RoadFrame f;
        bool go = false;
        {
            const juce::ScopedLock sl (impl->lock);
            std::swap (go, impl->waiting);
            if (go) f = impl->next;
        }
        OffscreenContext::pump();
        if (! go || f.width < 2 || f.height < 2) { wait (250); continue; }

        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const float k = details[detail];
        const int w = juce::jlimit (16, 3840, juce::roundToInt ((float) f.width * k)), h = juce::jlimit (16, 2400, juce::roundToInt ((float) f.height * k));
        bool ok = picture.make (gl, w, h, true) && result.make (gl, f.width, f.height, false);
        for (auto& t : glow) ok = ok && t.make (gl, juce::jmax (4, f.width / 3), juce::jmax (4, f.height / 3), true);
        for (auto& t : wide) ok = ok && t.make (gl, juce::jmax (4, f.width / 12), juce::jmax (4, f.height / 12), true);
        if (! ok) { fail ("the graphics card is out of memory for this window"); return; }

        // 1. the world
        {
            picture.begin (gl);
            gl.UseProgram (scene.id);
            scene.set (gl, "uRes", (float) w, (float) h);
            scene.set (gl, "uLens", f.centreX, f.horizon, f.focal, f.pivotY);
            // (every distance along the road repeats within 10920 m: 42, 12, 8, 6, 4 and 520)
            scene.set (gl, "uCam", f.camX, f.lean, std::fmod (f.travelled, 10920.0f), f.speed);
            scene.set (gl, "uTime", f.seconds, f.level, 0.0f, 0.0f);
            scene.set (gl, "uSound", f.level, f.low, f.high, f.beat);
            auto light = [] (juce::Colour c) { return std::array<float, 3> { std::pow (c.getFloatRed(), 2.2f), std::pow (c.getFloatGreen(), 2.2f), std::pow (c.getFloatBlue(), 2.2f) }; };
            const auto beam = light (f.beam), accent = light (f.accent);
            scene.set (gl, "uBeam", beam[0], beam[1], beam[2]);
            scene.set (gl, "uAccent", accent[0], accent[1], accent[2]);
            scene.set (gl, "uMoon", f.moon.x, f.moon.y, f.moonSize);
            gl.Uniform1fv (scene.at (gl, "uBands"), 24, f.bands.data());
            std::array<float, 4 * RoadFrame::maxCars> cars {};
            std::array<float, 3 * RoadFrame::maxCars> paint {};
            const int n = juce::jlimit (0, RoadFrame::maxCars, f.numCars);
            for (int i = 0; i < n; ++i)
            {
                const auto& c = f.cars[(size_t) i];
                const float seed = 1.0f + (float) (c.seed % 997);
                const float v[] = { c.x, c.z, c.brake, c.truck ? -seed : seed };
                std::copy (std::begin (v), std::end (v), cars.begin() + 4 * i);
                const auto p = light (c.colour);
                std::copy (p.begin(), p.end(), paint.begin() + 3 * i);
            }
            gl.Uniform4fv (scene.at (gl, "uCars"), RoadFrame::maxCars, cars.data());
            gl.Uniform3fv (scene.at (gl, "uPaint"), RoadFrame::maxCars, paint.data());
            scene.set (gl, "uNumCars", n);
            scene.set (gl, "uSigns", 0);
            use (0, signs);
            draw();
        }
        // 2. what is bright, blurred: near and far
        auto smaller = [&] (const Target& from, const Target& to, float cut)
        {
            to.begin (gl);
            gl.UseProgram (shrink.id);
            use (0, from.texture);
            shrink.set (gl, "uImage", 0);
            shrink.set (gl, "uTexel", 0.25f * (float) from.w / (float) to.w / (float) from.w, 0.25f * (float) from.h / (float) to.h / (float) from.h);
            shrink.set (gl, "uOut", (float) to.w, (float) to.h);
            shrink.set (gl, "uCut", cut);
            draw();
        };
        auto soften = [&] (Target (&t)[2], int times)
        {
            gl.UseProgram (blur.id);
            blur.set (gl, "uImage", 0);
            blur.set (gl, "uOut", (float) t[0].w, (float) t[0].h);
            for (int i = 0; i < times * 2; ++i)
            {
                const bool across = i % 2 == 0;
                t[across ? 1 : 0].begin (gl);
                use (0, t[across ? 0 : 1].texture);
                blur.set (gl, "uStep", across ? 1.0f / (float) t[0].w : 0.0f, across ? 0.0f : 1.0f / (float) t[0].h);
                draw();
            }
        };
        smaller (picture, glow[0], 0.55f);
        soften (glow, 1);
        smaller (glow[0], wide[0], 0.0f);
        soften (wide, 2);
        // 3. the film
        {
            result.begin (gl);
            gl.UseProgram (film.id);
            use (0, picture.texture); use (1, glow[0].texture); use (2, wide[0].texture);
            film.set (gl, "uImage", 0); film.set (gl, "uGlow", 1); film.set (gl, "uWide", 2);
            film.set (gl, "uOut", (float) f.width, (float) f.height);
            film.set (gl, "uVanish", f.centreX * (float) f.height / (float) f.width, f.horizon);
            film.set (gl, "uLook", f.speed / 90.0f, 1.55f, f.seconds, f.beat);
            draw();
        }
        auto image = impl->freeImage (f.width, f.height);
        {
            const juce::Image::BitmapData px (image, juce::Image::BitmapData::writeOnly);
            gl.PixelStorei (GL::PACK_ALIGNMENT, 4);
            gl.PixelStorei (GL::PACK_ROW_LENGTH, px.lineStride / 4);
            gl.ReadPixels (0, 0, f.width, f.height, GL::BGRA, GL::UNSIGNED_INT_8_8_8_8_REV, px.data);
        }
        if (gl.GetError() != 0) { fail ("the graphics driver reported an error"); return; }

        const auto took = (float) (juce::Time::getMillisecondCounterHiRes() - t0);
        ms = ms <= 0.0f || sinceChange < 2 ? took : ms + (took - ms) * 0.1f;
        {
            const juce::ScopedLock sl (impl->lock);
            impl->shown = image;
            impl->status = { Status::State::running, card, {}, ms, k };
        }
        if (reportIn-- <= 0)
        {
            reportIn = 60;
            setReport (card + ", " + juce::String (ms, 1) + " ms per picture of " + juce::String (f.width) + "x" + juce::String (f.height) + ", detail " + juce::String (juce::roundToInt (k * 100.0f)) + "%");
        }
        // a frame must be ready well within 1/60 s; a step up that did not hold is not tried again
        if (adapts && ++sinceChange > 45)
        {
            if (ms > 11.0f && detail > 0)                 { highest = juce::jmin (highest, detail - 1); --detail; sinceChange = 0; }
            else if (ms < 4.0f && detail < highest)       { ++detail; sinceChange = 0; }
        }
    }

    // (textures and programs go with the context)
}

} // namespace suite::gpu
