// CompileShaders <out.h>: the 3D worlds' passes, compiled for Direct3D 11 while the program is being built.
// On the user's computer this took seconds, each time such a theme was opened; done here, it can also take all the time
// it needs to make the drawing as light as possible.  Windows only (Direct3D's compiler is part of Windows).
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "../../modules/suite_core/gui/GpuDirect3D.h"
#include <cstdio>

int main (int argc, char** argv)
{
    using namespace suite::gpu;
    if (argc < 2) { std::printf ("usage: CompileShaders <out.h>\n"); return 2; }
    Libraries lib;
    if (! lib.openCompiler()) { std::printf ("d3dcompiler_47.dll is missing\n"); return 1; }

    std::string out = "// Made by tools/shaders/CompileShaders.cpp while building. Do not edit.\n#pragma once\nnamespace suite::gpu::compiled\n{\n";
    std::string table = "struct Code { const unsigned char* bytes; size_t size; };\ninline Code pass (int id)\n{\n    switch (id)\n    {\n";
    for (int id = -1; id < numPasses; ++id)             // -1: the corners of the picture
    {
        std::string text = id < 0 ? shaders::hlslVertex : shaders::hlsl;
        if (id >= 0) for (auto* part : passText (id)) text += part;
        Com<ID3DBlob> code, messages;
        const auto from = GetTickCount64();
        if (FAILED (lib.compile (text.data(), text.size(), nullptr, nullptr, nullptr, id < 0 ? "corner" : "pixel", id < 0 ? "vs_5_0" : "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.make(), messages.make())))
        {
            std::printf ("pass %d refused:\n%s\n", id, messages != nullptr ? (const char*) messages->GetBufferPointer() : "");
            return 1;
        }
        const auto* bytes = (const unsigned char*) code->GetBufferPointer();
        const auto size = code->GetBufferSize();
        std::printf ("pass %d: %d bytes, %d ms\n", id, (int) size, (int) (GetTickCount64() - from));
        const auto name = "code" + std::to_string (id + 1);
        out += "static const unsigned char " + name + "[] = {";
        for (size_t i = 0; i < size; ++i)
        {
            if (i % 40 == 0) out += "\n";
            out += std::to_string (bytes[i]) + ",";
        }
        out += "\n};\n";
        table += "        case " + std::to_string (id) + ": return { " + name + ", sizeof (" + name + ") };\n";
    }
    out += table + "        default: return { nullptr, 0 };\n    }\n}\n}\n";
    FILE* f = std::fopen (argv[1], "wb");
    if (f == nullptr) { std::printf ("cannot write %s\n", argv[1]); return 1; }
    const bool ok = std::fwrite (out.data(), 1, out.size(), f) == out.size();
    return std::fclose (f) == 0 && ok ? 0 : 1;
}
