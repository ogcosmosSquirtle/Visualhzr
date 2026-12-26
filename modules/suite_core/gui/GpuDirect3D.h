// The Windows side of GpuDevice.h: Direct3D 11.  The libraries are looked up when a card is opened, never before:
// a computer without them still loads the plugin.  Included once, by suite_core_gpu.cpp.
#pragma once
#include "GpuDevice.h"
#include "GpuPasses.h"
#if SUITE_COMPILED_SHADERS
 #include "GpuPassesCompiled.h"          // made while building, by tools/shaders
#endif
#include <algorithm>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>

namespace suite::gpu
{

template <typename T> struct Com
{
    T* p = nullptr;
    Com() = default;
    Com (const Com&) = delete;
    Com& operator= (const Com&) = delete;
    ~Com()                   { drop(); }
    void drop()              { if (p != nullptr) { p->Release(); p = nullptr; } }
    T** make()               { drop(); return &p; }
    T* operator->() const    { return p; }
    operator T*() const      { return p; }
};

struct Libraries
{
    HMODULE d3d = nullptr, dxgi = nullptr, compiler = nullptr;
    PFN_D3D11_CREATE_DEVICE createDevice = nullptr;
    HRESULT (WINAPI* createFactory) (REFIID, void**) = nullptr;
    pD3DCompile compile = nullptr;

    ~Libraries() { for (auto l : { compiler, d3d, dxgi }) if (l != nullptr) FreeLibrary (l); }

    bool openCards()
    {
        dxgi = LoadLibraryExW (L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (dxgi != nullptr) createFactory = (decltype (createFactory)) (void*) GetProcAddress (dxgi, "CreateDXGIFactory1");
        return createFactory != nullptr;
    }
    bool openCompiler()
    {
        if (compiler == nullptr) compiler = LoadLibraryExW (L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (compiler != nullptr) compile = (pD3DCompile) (void*) GetProcAddress (compiler, "D3DCompile");
        return compile != nullptr;
    }
    bool openAll()
    {
        d3d = LoadLibraryExW (L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (d3d != nullptr) createDevice = (PFN_D3D11_CREATE_DEVICE) (void*) GetProcAddress (d3d, "D3D11CreateDevice");
        return openCards() && createDevice != nullptr;
    }
};

inline std::string utf8 (const wchar_t* text)
{
    char out[512] {};
    WideCharToMultiByte (CP_UTF8, 0, text, -1, out, (int) sizeof (out) - 1, nullptr, nullptr);
    return out;
}

struct Direct3D final : Device
{
    Libraries lib;                              // (first: it must outlive everything it made)
    Com<ID3D11Device> device;
    Com<ID3D11DeviceContext> context;
    Com<ID3D11VertexShader> corners;
    Com<ID3D11SamplerState> smooth, again;     // (stops at a picture's edge; goes round it)
    Com<ID3D11RasterizerState> flat;
    Com<ID3D11Buffer> numbers;
    Com<ID3D11PixelShader> passes[maxPasses];
    struct Picture
    {
        Com<ID3D11Texture2D> texture;
        Com<ID3D11RenderTargetView> target;
        Com<ID3D11ShaderResourceView> view;
        int w = 0, h = 0;
        Points points = Points::bytes;
    };
    Picture pictures[maxPictures];
    /** A picture on its way: its copy in memory that both sides can read, and the card's own clock before, between and after. */
    struct Way
    {
        Com<ID3D11Texture2D> copy;
        Com<ID3D11Query> clock, start, middle, end;
        int w = 0, h = 0;
        bool timed = false;
    };
    Way ways[maxUnderWay];
    int oldest = 0, underWay = 0;

    ~Direct3D() override { if (context != nullptr) { context->ClearState(); context->Flush(); } }

    bool open (const std::string& wanted, bool allowPretend, std::string& why)
    {
        if (! lib.openAll()) { why = "Direct3D 11 is missing"; return false; }
        Com<IDXGIFactory1> factory;
        if (FAILED (lib.createFactory (__uuidof (IDXGIFactory1), (void**) factory.make()))) { why = "Direct3D 11 refused to start"; return false; }
        why = "no graphics driver in use here";
        // the wanted card first, then the others in the system's order
        for (int round = wanted.empty() ? 1 : 0; round < 2; ++round)
        {
            Com<IDXGIAdapter1> adapter;
            for (UINT i = 0; factory->EnumAdapters1 (i, adapter.make()) == S_OK; ++i)
            {
                DXGI_ADAPTER_DESC1 d {};
                adapter->GetDesc1 (&d);
                const auto name = utf8 (d.Description);
                const bool software = (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0 || (d.VendorId == 0x1414 && d.DeviceId == 0x8c);
                if ((round == 0 && name != wanted) || (software && ! allowPretend)) continue;
                card = name;
                pretend = software;
                if (start (adapter, D3D_DRIVER_TYPE_UNKNOWN)) return true;
                why = "the graphics driver refused to start";
            }
        }
        if (allowPretend && start (nullptr, D3D_DRIVER_TYPE_WARP)) { card = "Windows' own (no card)"; pretend = true; return true; }
        return false;
    }

    bool start (IDXGIAdapter* adapter, D3D_DRIVER_TYPE type)
    {
        const D3D_FEATURE_LEVEL wanted[] = { D3D_FEATURE_LEVEL_11_0 };
        D3D_FEATURE_LEVEL got {};
        if (FAILED (lib.createDevice (adapter, type, nullptr, 0, wanted, 1, D3D11_SDK_VERSION, device.make(), &got, context.make()))) return false;
        // everybody else's pictures first: a DAW, the desktop, a video next to us
        if (Com<IDXGIDevice> ours; SUCCEEDED (device->QueryInterface (__uuidof (IDXGIDevice), (void**) ours.make()))) ours->SetGPUThreadPriority (-2);
        Code code;
        std::string why;
        if (! compile (-1, code, why) || FAILED (device->CreateVertexShader (code.bytes, code.size, nullptr, corners.make()))) return false;
        D3D11_SAMPLER_DESC s {};
        s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        s.MaxLOD = D3D11_FLOAT32_MAX;
        D3D11_SAMPLER_DESC tiled = s;
        tiled.AddressU = tiled.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        D3D11_RASTERIZER_DESC r {};
        r.FillMode = D3D11_FILL_SOLID;
        r.CullMode = D3D11_CULL_NONE;
        r.DepthClipEnable = TRUE;
        D3D11_BUFFER_DESC b {};
        b.ByteWidth = (UINT) (sizeof (float) * 4 * numNumbers);
        b.Usage = D3D11_USAGE_DEFAULT;
        b.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        return SUCCEEDED (device->CreateSamplerState (&s, smooth.make())) && SUCCEEDED (device->CreateSamplerState (&tiled, again.make()))
            && SUCCEEDED (device->CreateRasterizerState (&r, flat.make()))
            && SUCCEEDED (device->CreateBuffer (&b, nullptr, numbers.make()));
    }

    struct Code { Com<ID3DBlob> made; const void* bytes = nullptr; size_t size = 0; };

    /** A pass, ready for the card (-1: the corners of the picture): compiled when the program was built, or here and now. */
    bool compile (int id, Code& code, std::string& why)
    {
       #if SUITE_COMPILED_SHADERS
        const auto ready = compiled::pass (id);
        code.bytes = ready.bytes; code.size = ready.size;
        if (ready.bytes == nullptr) why = "no such pass";
        return ready.bytes != nullptr;
       #else
        if (! lib.openCompiler()) { why = "Direct3D's compiler is missing"; return false; }
        std::string text = id < 0 ? shaders::hlslVertex : shaders::hlsl;
        if (id >= 0) for (auto* part : passText (id)) text += part;
        Com<ID3DBlob> messages;
        const auto result = lib.compile (text.data(), text.size(), nullptr, nullptr, nullptr, id < 0 ? "corner" : "pixel", id < 0 ? "vs_5_0" : "ps_5_0",
                                         D3DCOMPILE_SKIP_OPTIMIZATION, 0, code.made.make(), messages.make());
        if (messages != nullptr) why.assign ((const char*) messages->GetBufferPointer(), messages->GetBufferSize());
        if (FAILED (result)) return false;
        code.bytes = code.made->GetBufferPointer(); code.size = code.made->GetBufferSize();
        return true;
       #endif
    }

    bool prepare (int id, std::string& why) override
    {
        Code code;
        return compile (id, code, why) && SUCCEEDED (device->CreatePixelShader (code.bytes, code.size, nullptr, passes[id].make()));
    }

    bool make (int id, int width, int height, Points points) override
    {
        auto& p = pictures[id];
        if (p.view != nullptr && p.w == width && p.h == height && p.points == points) return true;
        p.view.drop(); p.target.drop(); p.texture.drop();
        p.w = width; p.h = height; p.points = points;
        D3D11_TEXTURE2D_DESC d {};
        d.Width = (UINT) width; d.Height = (UINT) height;
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.Format = points == Points::exact ? DXGI_FORMAT_R32G32B32A32_FLOAT : (points == Points::light ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_B8G8R8A8_UNORM);
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        return SUCCEEDED (device->CreateTexture2D (&d, nullptr, p.texture.make()))
            && SUCCEEDED (device->CreateRenderTargetView (p.texture, nullptr, p.target.make()))
            && SUCCEEDED (device->CreateShaderResourceView (p.texture, nullptr, p.view.make()));
    }

    bool load (int id, const void* pixels, int bytesPerLine, int width, int height) override
    {
        auto& p = pictures[id];
        p.view.drop(); p.target.drop(); p.texture.drop();
        p.w = width; p.h = height; p.points = Points::bytes;
        D3D11_TEXTURE2D_DESC d {};
        d.Width = (UINT) width; d.Height = (UINT) height;
        d.ArraySize = d.SampleDesc.Count = 1;                   // (MipLevels 0: all the smaller copies)
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        if (FAILED (device->CreateTexture2D (&d, nullptr, p.texture.make())) || FAILED (device->CreateShaderResourceView (p.texture, nullptr, p.view.make()))) return false;
        context->UpdateSubresource (p.texture, 0, nullptr, pixels, (UINT) bytesPerLine, 0);
        context->GenerateMips (p.view);
        return true;
    }

    bool feed (int id, const unsigned short* figures, int width, int height, bool tiles) override
    {
        auto& p = pictures[id];
        if (p.view == nullptr || p.w != width || p.h != height)
        {
            p.view.drop(); p.target.drop(); p.texture.drop();
            p.w = width; p.h = height; p.points = Points::bytes;
            D3D11_TEXTURE2D_DESC d {};
            d.Width = (UINT) width; d.Height = (UINT) height;
            d.ArraySize = d.SampleDesc.Count = 1;
            d.MipLevels = tiles ? 0 : 1;
            d.Format = DXGI_FORMAT_R16G16B16A16_UNORM;
            d.BindFlags = D3D11_BIND_SHADER_RESOURCE | (tiles ? D3D11_BIND_RENDER_TARGET : 0);
            d.MiscFlags = tiles ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;
            if (FAILED (device->CreateTexture2D (&d, nullptr, p.texture.make())) || FAILED (device->CreateShaderResourceView (p.texture, nullptr, p.view.make()))) return false;
        }
        context->UpdateSubresource (p.texture, 0, nullptr, figures, (UINT) width * 8, 0);
        if (tiles) context->GenerateMips (p.view);
        return true;
    }

    void draw (int pass, int to, std::initializer_list<int> from, const float (&values)[numNumbers][4]) override
    {
        const auto& t = pictures[to];
        ID3D11ShaderResourceView* views[3] {};
        context->PSSetShaderResources (0, 3, views);            // (what is drawn into now may still be looked at from the last pass)
        ID3D11RenderTargetView* target = t.target;
        context->OMSetRenderTargets (1, &target, nullptr);
        const D3D11_VIEWPORT area { 0.0f, 0.0f, (float) t.w, (float) t.h, 0.0f, 1.0f };
        context->RSSetViewports (1, &area);
        context->RSSetState (flat);
        context->UpdateSubresource (numbers, 0, nullptr, values, 0, 0);
        int n = 0;
        for (int f : from) if (n < 3) views[n++] = pictures[f].view;
        context->PSSetShaderResources (0, 3, views);
        ID3D11Buffer* buffer = numbers;
        context->PSSetConstantBuffers (0, 1, &buffer);
        ID3D11SamplerState* samplers[] = { smooth, again };
        context->PSSetSamplers (0, 2, samplers);
        context->IASetPrimitiveTopology (D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader (corners, nullptr, 0);
        context->PSSetShader (passes[pass], nullptr, 0);
        context->Draw (3, 0);
    }

    void begin() override
    {
        auto& way = ways[(oldest + underWay) % maxUnderWay];
        way.timed = false;
        if (way.clock == nullptr)
        {
            D3D11_QUERY_DESC q { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 }, moment { D3D11_QUERY_TIMESTAMP, 0 };
            if (FAILED (device->CreateQuery (&moment, way.start.make())) || FAILED (device->CreateQuery (&moment, way.middle.make()))
                || FAILED (device->CreateQuery (&moment, way.end.make())) || FAILED (device->CreateQuery (&q, way.clock.make()))) { way.clock.drop(); return; }
        }
        context->Begin (way.clock);
        context->End (way.start);
        way.timed = true;
    }

    void worldDone() override
    {
        if (auto& way = ways[(oldest + underWay) % maxUnderWay]; way.timed) context->End (way.middle);
    }

    bool send (int id) override
    {
        const auto& p = pictures[id];
        auto& way = ways[(oldest + underWay) % maxUnderWay];
        if (way.copy == nullptr || way.w != p.w || way.h != p.h)
        {
            D3D11_TEXTURE2D_DESC d {};
            d.Width = (UINT) p.w; d.Height = (UINT) p.h;
            d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
            d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            d.Usage = D3D11_USAGE_STAGING;
            d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED (device->CreateTexture2D (&d, nullptr, way.copy.make()))) return false;
            way.w = p.w; way.h = p.h;
        }
        context->CopyResource (way.copy, p.texture);
        if (way.timed) { context->End (way.end); context->End (way.clock); }
        context->Flush();
        ++underWay;
        return true;
    }

    int receive (void* pixels, int bytesPerLine, bool wait, float& world, float& rest) override
    {
        world = rest = -1.0f;
        if (underWay == 0) return -1;
        auto& way = ways[oldest];
        D3D11_MAPPED_SUBRESOURCE m {};
        const auto got = context->Map (way.copy, 0, D3D11_MAP_READ, wait ? 0u : (UINT) D3D11_MAP_FLAG_DO_NOT_WAIT, &m);
        if (got == DXGI_ERROR_WAS_STILL_DRAWING) return 0;
        oldest = (oldest + 1) % maxUnderWay; --underWay;
        if (FAILED (got) || m.pData == nullptr) return -1;
        for (int y = 0; y < way.h; ++y)
            std::memcpy (static_cast<char*> (pixels) + y * bytesPerLine, static_cast<const char*> (m.pData) + y * (int) m.RowPitch, (size_t) way.w * 4);
        context->Unmap (way.copy, 0);
        if (way.timed)
        {
            // (the clock was read right after the copy that is here: its answers are there, or a moment away)
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock {};
            UINT64 at[3] {};
            int patience = 60;
            auto told = [&] (ID3D11Query* q, void* answer, UINT size)
            {
                HRESULT r = S_FALSE;
                while ((r = context->GetData (q, answer, size, 0)) == S_FALSE && --patience > 0) Sleep (patience > 20 ? 0 : 1);
                return r == S_OK;
            };
            if (told (way.clock, &clock, sizeof (clock)) && ! clock.Disjoint && clock.Frequency > 0
                && told (way.start, &at[0], sizeof (UINT64)) && told (way.middle, &at[1], sizeof (UINT64)) && told (way.end, &at[2], sizeof (UINT64)) && at[1] >= at[0] && at[2] >= at[1])
            {
                world = (float) (1000.0 * (double) (at[1] - at[0]) / (double) clock.Frequency);
                rest  = (float) (1000.0 * (double) (at[2] - at[1]) / (double) clock.Frequency);
            }
        }
        return device->GetDeviceRemovedReason() == S_OK ? 1 : -1;
    }
};

std::vector<std::string> cardNames()
{
    std::vector<std::string> names;
    Libraries lib;
    if (! lib.openCards()) return names;
    Com<IDXGIFactory1> factory;
    if (FAILED (lib.createFactory (__uuidof (IDXGIFactory1), (void**) factory.make()))) return names;
    Com<IDXGIAdapter1> adapter;
    for (UINT i = 0; factory->EnumAdapters1 (i, adapter.make()) == S_OK; ++i)
    {
        DXGI_ADAPTER_DESC1 d {};
        adapter->GetDesc1 (&d);
        if ((d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0 || (d.VendorId == 0x1414 && d.DeviceId == 0x8c)) continue;
        const auto name = utf8 (d.Description);
        if (std::find (names.begin(), names.end(), name) == names.end()) names.push_back (name);        // (one card may be listed once per screen)
    }
    return names;
}

std::unique_ptr<Device> openDevice (const std::string& wantedCard, bool allowPretend, std::string& why)
{
    auto d = std::make_unique<Direct3D>();
    if (d->open (wantedCard, allowPretend, why)) return d;
    return nullptr;
}

} // namespace suite::gpu
