// The crash log's system side, compiled on its own: it needs the operating systems' headers.
#include "suite_core.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

namespace suite::crashlog
{

namespace
{
    // everything that is needed at the time is there already: memory may be what is broken
    struct Kept
    {
        char path[1024] {}, program[256] {};
       #if JUCE_WINDOWS
        wchar_t widePath[1024] {};
       #endif
        struct Note { std::atomic<unsigned> number { 0 }; juce::uint32 when = 0; char text[120] {}; };
        std::array<Note, 96> notes;
        std::atomic<unsigned> count { 0 };
        std::atomic<bool> writing { false };
        juce::uint32 started = 0;
    };
    Kept& kept()    { static Kept k; return k; }

    struct Writer
    {
       #if JUCE_WINDOWS
        HANDLE out = INVALID_HANDLE_VALUE;
        explicit Writer (const Kept& k)     { out = CreateFileW (k.widePath, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); }
        ~Writer()                           { if (out != INVALID_HANDLE_VALUE) { FlushFileBuffers (out); CloseHandle (out); } }
        void put (const char* text)         { DWORD done = 0; if (out != INVALID_HANDLE_VALUE) WriteFile (out, text, (DWORD) std::strlen (text), &done, nullptr); std::fputs (text, stderr); }
       #else
        std::FILE* out = nullptr;
        explicit Writer (const Kept& k)     { out = std::fopen (k.path, "w"); }
        ~Writer()                           { if (out != nullptr) std::fclose (out); std::fflush (stderr); }
        void put (const char* text)         { if (out != nullptr) std::fputs (text, out); std::fputs (text, stderr); }
       #endif
        template <typename... Args> void line (const char* format, Args... args)
        {
            char text[700];
            std::snprintf (text, sizeof (text), format, args...);
            put (text);
        }
    };

   #if JUCE_WINDOWS
    BOOL (WINAPI* nameOf) (HANDLE, DWORD64, DWORD64*, void*) = nullptr;
    /** "Visualhzr.exe+0x12345": the place in the file on disk, the same in every start. */
    void place (Writer& w, const void* address)
    {
        HMODULE module = nullptr;
        char name[MAX_PATH] {};
        if (GetModuleHandleExA (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR) address, &module) && module != nullptr)
        {
            GetModuleFileNameA (module, name, MAX_PATH - 1);
            const char* file = std::strrchr (name, '\\');
            w.line ("  %s+0x%llx", file != nullptr ? file + 1 : name, (unsigned long long) ((const char*) address - (const char*) module));
            if (nameOf != nullptr)                  // (the tools, that have their symbols beside them)
            {
                struct { ULONG SizeOfStruct, TypeIndex; ULONG64 Reserved[2]; ULONG Index, Size; ULONG64 ModBase; ULONG Flags; ULONG64 Value, Address; ULONG Register, Scope, Tag, NameLen, MaxNameLen; char Name[300]; } s {};
                s.SizeOfStruct = 88; s.MaxNameLen = 299;
                DWORD64 past = 0;
                if (nameOf (GetCurrentProcess(), (DWORD64) (size_t) address, &past, &s)) { w.put ("  "); w.put (s.Name); w.line (" +0x%llx", (unsigned long long) past); }
            }
            w.put ("\n");
        }
        else w.line ("  0x%llx\n", (unsigned long long) (size_t) address);
    }
   #endif

    void crashed (void* data)
    {
        auto& k = kept();
        if (k.writing.exchange (true)) return;              // (another thread, or a fault in here)
        Writer w (k);
        w.line ("%s\nclosed by a fault after %.1f s\n", k.program, (juce::Time::getMillisecondCounter() - k.started) * 0.001);
       #if JUCE_WINDOWS
        const auto* e = static_cast<EXCEPTION_POINTERS*> (data);
        if (e != nullptr && e->ExceptionRecord != nullptr)
        {
            const auto& r = *e->ExceptionRecord;
            w.line ("fault 0x%08lx", (unsigned long) r.ExceptionCode);
            if (r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r.NumberParameters >= 2)
                w.line (" (%s 0x%llx)", r.ExceptionInformation[0] == 1 ? "writing to" : (r.ExceptionInformation[0] == 8 ? "running" : "reading from"), (unsigned long long) r.ExceptionInformation[1]);
            wchar_t* thread = nullptr;
            using Describe = HRESULT (WINAPI*) (HANDLE, PWSTR*);
            if (auto describe = (Describe) (void*) GetProcAddress (GetModuleHandleW (L"kernel32.dll"), "GetThreadDescription"))
                if (SUCCEEDED (describe (GetCurrentThread(), &thread)) && thread != nullptr && thread[0] != 0) w.line (" on the thread \"%ls\"", thread);
            w.put (", at\n");
            place (w, r.ExceptionAddress);
           #if defined (_M_X64)
            w.put ("called from\n");
            CONTEXT c = *e->ContextRecord;
            for (int i = 0; i < 40 && c.Rip != 0; ++i)
            {
                DWORD64 base = 0;
                if (auto* function = RtlLookupFunctionEntry (c.Rip, &base, nullptr))
                {
                    void* handler = nullptr; DWORD64 frame = 0;
                    RtlVirtualUnwind (UNW_FLAG_NHANDLER, base, c.Rip, function, &c, &handler, &frame, nullptr);
                }
                else { c.Rip = *reinterpret_cast<const DWORD64*> (c.Rsp); c.Rsp += 8; }        // (a function that calls no other)
                if (c.Rip == 0) break;
                place (w, (const void*) c.Rip);
            }
           #endif
        }
       #else
        w.line ("signal %d\n", (int) (juce::pointer_sized_int) data);
        w.put (juce::SystemStats::getStackBacktrace().toRawUTF8());
       #endif
        w.put ("before it (seconds after the start)\n");
        const unsigned now = k.count.load();
        for (unsigned i = now > k.notes.size() ? now - (unsigned) k.notes.size() : 0; i < now; ++i)
        {
            const auto& n = k.notes[i % k.notes.size()];
            if (n.number.load() == i + 1) w.line ("  %.2f  %s\n", (n.when - k.started) * 0.001, n.text);
        }
    }
}

void install (const juce::File& file, const juce::String& program)
{
    auto& k = kept();
    file.getParentDirectory().createDirectory();
    file.getFullPathName().copyToUTF8 (k.path, sizeof (k.path));
    program.copyToUTF8 (k.program, sizeof (k.program));
   #if JUCE_WINDOWS
    file.getFullPathName().copyToUTF16 (reinterpret_cast<juce::CharPointer_UTF16::CharType*> (k.widePath), sizeof (k.widePath));
   #endif
    k.started = juce::Time::getMillisecondCounter();
   #if JUCE_WINDOWS
    if (juce::File::getSpecialLocation (juce::File::currentExecutableFile).withFileExtension ("pdb").existsAsFile())
        if (auto help = LoadLibraryExW (L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))
            if (auto start = (BOOL (WINAPI*) (HANDLE, PCSTR, BOOL)) (void*) GetProcAddress (help, "SymInitialize"))
                if (start (GetCurrentProcess(), nullptr, TRUE)) nameOf = (decltype (nameOf)) (void*) GetProcAddress (help, "SymFromAddr");
   #endif
    juce::SystemStats::setApplicationCrashHandler (crashed);
}

void note (const juce::String& what) noexcept
{
    auto& k = kept();
    if (k.path[0] == 0) return;
    const unsigned i = k.count.fetch_add (1);
    auto& n = k.notes[i % k.notes.size()];
    n.number.store (0);
    n.when = juce::Time::getMillisecondCounter();
    what.copyToUTF8 (n.text, sizeof (n.text));
    n.number.store (i + 1);
}

juce::String last()
{
    const auto& k = kept();
    if (k.path[0] == 0) return {};
    const juce::File f (juce::String::fromUTF8 (k.path));
    return f.existsAsFile() ? "crash of " + f.getLastModificationTime().toString (true, true) + "\n" + f.loadFileAsString() : juce::String();
}

} // namespace suite::crashlog
