#include "bloom.h"
#include "gtao.h"
#include "draw_trace.h"
#include "passes.h"
#include <algorithm>
#include <bcrypt.h>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace lu {
namespace {
#include "ExtractBrick.h"
#include "ExtractVertex.h"
#include "ExtractTexture.h"
#include "ExtractVertexTexture.h"
#include "ComposeAuthored.h"
#include "DebugEmission.h"
#include "MarkUnlit.h"
#include "CombineEmission.h"
#include "Downsample.h"
#include "Blur.h"
#include "MsaaPublish.h"

enum class EmissivePigment { brick, vertex, texture, vertex_texture, unlit };
struct EmissiveMaterial {
    EmissivePigment pigment;
    bool super;
};

struct Workspace {
    struct Targets {
        TextureTarget scene, output, sampled_extract;
        std::array<TextureTarget, 4> levels, horizontal;
        D3DMULTISAMPLE_TYPE samples = D3DMULTISAMPLE_NONE;
        DWORD quality = 0;
    } targets;
    std::array<Com<IDirect3DPixelShader9>, 4> extract;
    Com<IDirect3DPixelShader9> decimate, blur, compose, publish, debug, unlit, combine;
    unsigned idle_frames = 0;
};

constexpr auto float_format = D3DFMT_A16B16G16R16F;

HRESULT check_formats(IDirect3DDevice9* device, const D3DSURFACE_DESC& depth) {
    auto* api = device->lpVtbl;
    D3DCAPS9 caps{};
    D3DDEVICE_CREATION_PARAMETERS params{};
    D3DDISPLAYMODE mode{};
    IDirect3D9* d3d = nullptr;
    if (FAILED(api->GetDeviceCaps(device, &caps)) || caps.PixelShaderVersion < D3DPS_VERSION(3, 0) ||
        FAILED(api->GetCreationParameters(device, &params)) || FAILED(api->GetDisplayMode(device, 0, &mode)) ||
        FAILED(api->GetDirect3D(device, &d3d)) || !d3d) return D3DERR_NOTAVAILABLE;
    const Com<IDirect3D9> factory(d3d);
    for (DWORD slot = 1; slot < caps.NumSimultaneousRTs; ++slot) {
        IDirect3DSurface9* extra = nullptr;
        api->GetRenderTarget(device, slot, &extra);
        const Com<IDirect3DSurface9> retained(extra);
        if (extra) return D3DERR_NOTAVAILABLE;
    }
    const auto format = d3d->lpVtbl->CheckDeviceFormat(d3d, params.AdapterOrdinal, params.DeviceType, mode.Format,
        D3DUSAGE_RENDERTARGET | D3DUSAGE_QUERY_FILTER, D3DRTYPE_TEXTURE, float_format);
    if (FAILED(format)) return format;
    auto hr = d3d->lpVtbl->CheckDepthStencilMatch(d3d, params.AdapterOrdinal, params.DeviceType, mode.Format,
        float_format, depth.Format);
    if (FAILED(hr) || depth.MultiSampleType == D3DMULTISAMPLE_NONE) return hr;
    IDirect3DSwapChain9* raw_chain = nullptr;
    hr = api->GetSwapChain(device,0,&raw_chain);
    const Com<IDirect3DSwapChain9> chain(raw_chain);
    D3DPRESENT_PARAMETERS presentation{};
    if (FAILED(hr) || !chain || FAILED(raw_chain->lpVtbl->GetPresentParameters(raw_chain,&presentation)))
        return D3DERR_NOTAVAILABLE;
    DWORD levels = 0;
    hr = d3d->lpVtbl->CheckDeviceMultiSampleType(d3d,params.AdapterOrdinal,params.DeviceType,float_format,
        presentation.Windowed,depth.MultiSampleType,&levels);
    return SUCCEEDED(hr) && levels <= depth.MultiSampleQuality ? D3DERR_NOTAVAILABLE : hr;
}

HRESULT prepare_targets(IDirect3DDevice9* device, const D3DSURFACE_DESC& desc, Workspace& workspace) {
    const auto& previous = workspace.targets;
    if (previous.scene.texture && previous.scene.width == desc.Width && previous.scene.height == desc.Height &&
        previous.samples == desc.MultiSampleType && previous.quality == desc.MultiSampleQuality) return S_OK;
    workspace.targets = {};
    Workspace::Targets next;
    next.samples = desc.MultiSampleType;
    next.quality = desc.MultiSampleQuality;
    auto hr = create_texture_target(device,desc.Width,desc.Height,next.scene);
    if (SUCCEEDED(hr)) hr = create_texture_target(device,desc.Width,desc.Height,next.output);
    if (SUCCEEDED(hr) && next.samples != D3DMULTISAMPLE_NONE) {
        IDirect3DSurface9* surface = nullptr;
        hr = device->lpVtbl->CreateRenderTarget(device,desc.Width,desc.Height,float_format,next.samples,
            next.quality,FALSE,&surface,nullptr);
        next.sampled_extract = {{},Com<IDirect3DSurface9>(surface),desc.Width,desc.Height};
    }
    for (size_t i = 0; SUCCEEDED(hr) && i < next.levels.size(); ++i) {
        const auto divisor = static_cast<UINT>(1u << i);
        const auto w = (desc.Width + divisor - 1) / divisor;
        const auto h = (desc.Height + divisor - 1) / divisor;
        hr = create_texture_target(device,w,h,next.levels[i],float_format);
        if (SUCCEEDED(hr)) hr = create_texture_target(device,w,h,next.horizontal[i],float_format);
    }
    if (SUCCEEDED(hr)) workspace.targets = std::move(next);
    return hr;
}

HRESULT qualify_emissive_material(IDirect3DDevice9* device, EmissiveMaterial material) {
    auto* api = device->lpVtbl;
    constexpr std::pair<D3DRENDERSTATETYPE, DWORD> states[]{
        {D3DRS_ALPHATESTENABLE, FALSE}, {D3DRS_STENCILENABLE, FALSE}, {D3DRS_ALPHABLENDENABLE, FALSE},
        {D3DRS_ZENABLE, D3DZB_TRUE}, {D3DRS_ZWRITEENABLE, TRUE},
    };
    for (const auto [state, expected] : states) {
        DWORD value = MAXDWORD;
        if (FAILED(api->GetRenderState(device, state, &value)) || value != expected) return D3DERR_NOTAVAILABLE;
    }
    constexpr DWORD rgb = D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE;
    DWORD writable = 0;
    if (FAILED(api->GetRenderState(device, D3DRS_COLORWRITEENABLE, &writable)) || (writable & rgb) != rgb)
        return D3DERR_NOTAVAILABLE;

    const auto geometry = qualify_stable_indexed_geometry(device);
    if (FAILED(geometry)) return geometry;
    // The c3/c4 contract applies only to authored emission.
    if (material.pigment == EmissivePigment::unlit) return S_OK;
    std::array<float, 4> emissive{}, fade{};
    if (FAILED(api->GetPixelShaderConstantF(device, 3, emissive.data(), 1)) ||
        FAILED(api->GetPixelShaderConstantF(device, 4, fade.data(), 1)) ||
        !std::isfinite(emissive[0]) || emissive[0] <= 0 || emissive[0] > 1 || fade[0] != 1.0f)
        return D3DERR_NOTAVAILABLE;
    if (material.pigment == EmissivePigment::brick) {
        std::array<float, 4> pigment{};
        if (FAILED(api->GetPixelShaderConstantF(device, 8, pigment.data(), 1)) ||
            !std::all_of(pigment.begin(), pigment.begin() + 3, [](float c) { return std::isfinite(c) && c >= 0 && c <= 1; }))
            return D3DERR_NOTAVAILABLE;
    }
    if (material.pigment == EmissivePigment::texture || material.pigment == EmissivePigment::vertex_texture) {
        IDirect3DBaseTexture9* bound = nullptr;
        const auto hr = api->GetTexture(device, 1, &bound);
        const Com<IDirect3DBaseTexture9> retained(bound);
        if (FAILED(hr) || !bound || bound->lpVtbl->GetType(bound) != D3DRTYPE_TEXTURE) return D3DERR_NOTAVAILABLE;
        auto* texture = reinterpret_cast<IDirect3DTexture9*>(bound);
        D3DSURFACE_DESC desc{};
        if (FAILED(texture->lpVtbl->GetLevelDesc(texture, 0, &desc)) ||
            (desc.Usage & (D3DUSAGE_DYNAMIC | D3DUSAGE_RENDERTARGET))) return D3DERR_NOTAVAILABLE;
    }
    return S_OK;
}

HRESULT render(IDirect3DDevice9* device, IDirect3DSurface9* color, std::span<const IndexedReplay> draws,
               std::span<const EmissiveMaterial> materials, Workspace& work, bool debug) {
    if (!color || (!debug && draws.empty()) || draws.size() != materials.size()) return E_INVALIDARG;
    auto* api = device->lpVtbl;
    D3DSURFACE_DESC desc{}, ds{};
    IDirect3DSurface9* bound = nullptr;
    const auto query = api->GetDepthStencilSurface(device, &bound);
    const Com<IDirect3DSurface9> depth(bound);
    if (FAILED(query) || !bound || FAILED(color->lpVtbl->GetDesc(color, &desc)) ||
        FAILED(bound->lpVtbl->GetDesc(bound, &ds)) || desc.Format != D3DFMT_X8R8G8B8 || ds.Format != D3DFMT_D24S8 ||
        ds.MultiSampleType != desc.MultiSampleType || ds.MultiSampleQuality != desc.MultiSampleQuality ||
        desc.Width != ds.Width || desc.Height != ds.Height) return D3DERR_NOTAVAILABLE;
    const bool sampled = desc.MultiSampleType != D3DMULTISAMPLE_NONE;
    if (sampled && desc.MultiSampleType != D3DMULTISAMPLE_2_SAMPLES &&
        desc.MultiSampleType != D3DMULTISAMPLE_4_SAMPLES) return D3DERR_NOTAVAILABLE;
    auto hr = check_formats(device, ds);
    if (FAILED(hr)) return hr;

    constexpr std::array entries{ExtractBrick, ExtractVertex,
        ExtractTexture, ExtractVertexTexture};
    const auto ensure_shader = [&](const BYTE* code, Com<IDirect3DPixelShader9>& shader) {
        if (shader) return S_OK;
        return create_pixel_shader(device, reinterpret_cast<const DWORD*>(code), shader);
    };
    bool has_unlit = false;
    for (const auto& material : materials) {
        if (material.pigment == EmissivePigment::unlit) {
            has_unlit = true;
            if (FAILED(hr = ensure_shader(MarkUnlit,work.unlit))) return hr;
            continue;
        }
        const auto index = static_cast<size_t>(material.pigment);
        if (index >= entries.size()) return E_INVALIDARG;
        if (FAILED(hr = ensure_shader(entries[index],work.extract[index]))) return hr;
    }
    if (FAILED(hr = ensure_shader(Downsample,work.decimate)) ||
        FAILED(hr = ensure_shader(Blur,work.blur)) ||
        FAILED(hr = ensure_shader(ComposeAuthored,work.compose)) ||
        FAILED(hr = ensure_shader(MsaaPublish,work.publish)) ||
        FAILED(hr = prepare_targets(device,desc,work))) return hr;
    if (has_unlit && !debug && FAILED(hr = ensure_shader(CombineEmission,work.combine))) return hr;
    if (debug && FAILED(hr = ensure_shader(DebugEmission,work.debug))) return hr;
    auto& targets = work.targets;
    IDirect3DStateBlock9* block = nullptr;
    hr = api->CreateStateBlock(device, D3DSBT_ALL, &block);
    if (FAILED(hr)) return hr;
    const Com<IDirect3DStateBlock9> saved(block);

    D3DVIEWPORT9 view{};
    if (FAILED(hr = api->GetViewport(device, &view))) return hr;
    hr = api->StretchRect(device, color, nullptr, targets.scene.surface.get(), nullptr, D3DTEXF_NONE);
    if (SUCCEEDED(hr) && !draws.empty()) hr = draw_depth_equal_replay(device, sampled ? targets.sampled_extract : targets.levels[0], draws,
        [&](size_t i) {
            const auto material = materials[i];
            if (material.pigment == EmissivePigment::unlit) {
                // Tag coverage in the unused FP16 alpha channel. Leave authored RGB intact.
                auto status = api->SetRenderState(device, D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALPHA);
                if (SUCCEEDED(status)) status = api->SetPixelShader(device, work.unlit.get());
                return status;
            }
            const float scale[]{material.super ? 15.0f : 1.0f, 0, 0, 0};
            auto status = api->SetPixelShader(device, work.extract[static_cast<size_t>(material.pigment)].get());
            if (SUCCEEDED(status)) status = api->SetPixelShaderConstantF(device, 12, scale, 1);
            if (SUCCEEDED(status)) status = isolate_linear_table_fog(device);
            return status;
        });
    if (SUCCEEDED(hr) && sampled && !draws.empty())
        hr = api->StretchRect(device,targets.sampled_extract.surface.get(),nullptr,targets.levels[0].surface.get(),nullptr,D3DTEXF_NONE);
    const auto pass = [&](TextureTarget& target, IDirect3DPixelShader9* shader, const TextureTarget& input, float x, float y) {
        if (SUCCEEDED(hr)) {
            const float step[]{x, y, 0, 0};
            hr = draw_pixel_pass(device, target.surface.get(), target.width, target.height, shader, input.texture.get(), D3DTEXF_LINEAR, step);
        }
    };
    const auto pixel = [](UINT n) { return 1.0f / static_cast<float>(n); };
    if (SUCCEEDED(hr) && !debug && has_unlit) {
        // Reuse the full-resolution blur scratch texture for the combined FP16 input.
        hr = draw_pixel_pass(device, targets.horizontal[0].surface.get(), desc.Width, desc.Height,
            work.combine.get(), targets.scene.texture.get(), D3DTEXF_POINT, {}, targets.levels[0].texture.get());
        if (SUCCEEDED(hr)) std::swap(targets.horizontal[0], targets.levels[0]);
    }
    // Level zero holds the resolved emission. Blur each scale before reducing
    // it so narrow highlights contribute smoothly to the next wider halo.
    for (size_t i = 0; !debug && i < targets.levels.size(); ++i) {
        auto& level = targets.levels[i];
        if (i) {
            const auto& input = targets.levels[i - 1];
            pass(level, work.decimate.get(), input, pixel(input.width), pixel(input.height));
        }
        pass(targets.horizontal[i], work.blur.get(), level, pixel(level.width), 0);
        pass(level, work.blur.get(), targets.horizontal[i], 0, pixel(level.height));
    }
    IDirect3DTexture9* const wide[]{targets.levels[1].texture.get(), targets.levels[2].texture.get(),
                                  targets.levels[3].texture.get()};
    if (SUCCEEDED(hr) && debug) {
        const float active[]{draws.empty() ? 0.0f : 1.0f, 0, 0, 0};
        hr = draw_pixel_pass(device, color, desc.Width, desc.Height, work.debug.get(),
            targets.scene.texture.get(), D3DTEXF_POINT, active, targets.levels[0].texture.get());
    }
    if (SUCCEEDED(hr) && !debug) hr = draw_pixel_pass(device, targets.output.surface.get(), desc.Width, desc.Height,
        work.compose.get(), targets.scene.texture.get(), D3DTEXF_LINEAR, {}, targets.levels[0].texture.get(), false, wide);

    // Keep original samples untouched outside the halo. Do not write scene depth.
    if (SUCCEEDED(hr) && !debug) hr = draw_pixel_pass(device, color, desc.Width, desc.Height,
        work.publish.get(), targets.output.texture.get(), D3DTEXF_POINT, {}, targets.scene.texture.get());
    for (DWORD stage = 0; stage < 5; ++stage) {
        const auto status = api->SetTexture(device, stage, nullptr);
        if (SUCCEEDED(hr) && FAILED(status)) hr = status;
    }
    const auto target = api->SetRenderTarget(device, 0, color);
    const auto bind_depth = api->SetDepthStencilSurface(device, depth.get());
    const auto restored = block->lpVtbl->Apply(block);
    const auto viewport = api->SetViewport(device, &view);
    for (auto status : {target, bind_depth, restored, viewport}) if (SUCCEEDED(hr) && FAILED(status)) hr = status;
    return hr;
}

// Only reviewed VS/PS pairs from the 1.10.64 legopplighting.fxo qualify.
// SHA-256 of the original effect: 5452db390afa63709d3edf0556695949f136832b44999338840cf37ded17e3e9
struct Pair { std::string_view ps, vs; EmissiveMaterial material; };
constexpr Pair catalog[]{
    {"33034bd7ae5a34b245a1f3b1bfa4c89758259d89867e2545d655144fb8537065",
     "1fa5d4f0ac55d8e67c102807267e926437245594a4ce3fd16c7d7998f48d68ed",
     {EmissivePigment::brick, false}},
    {"861fc7c4cd1dd85d7d8dd3c5dd32d2df968ba5088d2efab3f6f9f4fe8d00df70",
     "1fa5d4f0ac55d8e67c102807267e926437245594a4ce3fd16c7d7998f48d68ed",
     {EmissivePigment::brick, true}},
    {"5abe70389caf25b2cb8655fea5dad82f93e35342ae4a063be5081b21c785f677",
     "2d0004dca70d324165041714f333412e12090373b72d641ef52bdd55a1f4fd3f",
     {EmissivePigment::vertex_texture, false}},
    {"f5f95aa8d73b6737dab7c8ca88b8bf1c20e27a477590d580561e61dd572b0f10",
     "2d0004dca70d324165041714f333412e12090373b72d641ef52bdd55a1f4fd3f",
     {EmissivePigment::vertex_texture, true}},
    {"4a1e407ab51e6cfa525c2be3932f31176cba0c7c08cc5899e116117e556099e2",
     "408b4de92c1cc224bad52bb9ac30e079c1f9bdca26beb89ceb03bcb6b1c17dd3",
     {EmissivePigment::vertex, true}},
    {"c27a75d79d31bf0188df2cb94da5bde5ad03a7917374b07d77754e0a42b4ecf0",
     "408b4de92c1cc224bad52bb9ac30e079c1f9bdca26beb89ceb03bcb6b1c17dd3",
     {EmissivePigment::vertex, false}},
    {"33034bd7ae5a34b245a1f3b1bfa4c89758259d89867e2545d655144fb8537065",
     "6f56b4049b38b95665e9b490aabea612781f8437aad72d227b573ed06618070b",
     {EmissivePigment::brick, false}},
    {"861fc7c4cd1dd85d7d8dd3c5dd32d2df968ba5088d2efab3f6f9f4fe8d00df70",
     "6f56b4049b38b95665e9b490aabea612781f8437aad72d227b573ed06618070b",
     {EmissivePigment::brick, true}},
    {"0de0094f80b432aa4a6323abd77db101d63cf4a6a0b62d1fa077b5426f5348b4",
     "891cd97805d4961c7eb7b0a2255a52426303466df87fbc0a0f45919fd658f49f",
     {EmissivePigment::texture, false}},
    {"e7e324a79168e59f8c2b1f5c220cc48d2fc631a724e126f5c7e5256255be1b6c",
     "891cd97805d4961c7eb7b0a2255a52426303466df87fbc0a0f45919fd658f49f",
     {EmissivePigment::texture, true}},
    {"5abe70389caf25b2cb8655fea5dad82f93e35342ae4a063be5081b21c785f677",
     "b25a8c9ae3129c3062b908f22d2cdd20c468367349ec654ea05f0ae973838cd5",
     {EmissivePigment::vertex_texture, false}},
    {"f5f95aa8d73b6737dab7c8ca88b8bf1c20e27a477590d580561e61dd572b0f10",
     "b25a8c9ae3129c3062b908f22d2cdd20c468367349ec654ea05f0ae973838cd5",
     {EmissivePigment::vertex_texture, true}},
    {"4a1e407ab51e6cfa525c2be3932f31176cba0c7c08cc5899e116117e556099e2",
     "d6258e70beb9cff9013615355c73a8c4ef3efe1ba0f694265a701a9e093928bc",
     {EmissivePigment::vertex, true}},
    {"c27a75d79d31bf0188df2cb94da5bde5ad03a7917374b07d77754e0a42b4ecf0",
     "d6258e70beb9cff9013615355c73a8c4ef3efe1ba0f694265a701a9e093928bc",
     {EmissivePigment::vertex, false}},
    {"0de0094f80b432aa4a6323abd77db101d63cf4a6a0b62d1fa077b5426f5348b4",
     "f3c02a5e748a401e89a690431f107223264b6050a298499cafc7a0e4afdd1203",
     {EmissivePigment::texture, false}},
    {"e7e324a79168e59f8c2b1f5c220cc48d2fc631a724e126f5c7e5256255be1b6c",
     "f3c02a5e748a401e89a690431f107223264b6050a298499cafc7a0e4afdd1203",
     {EmissivePigment::texture, true}},
};

// Stock basicshaders.fxo (bace46f66bfd49c24c6a7d010487e0b0102a67e73bdadd7e1e9a41096901d19f)
// and legopplighting.fxo above. Basic_NoLighting_VertColor also matches GrayBubble_Ghost.
constexpr Pair unlit_catalog[]{
    // Technique_Basic_Material_NoLighting
    {"59c4d353447e8f6122efebae6b0d3ecc1bfe6f5d40a0bfe6e5829df2ed86d08e",
     "76311ecc4bcacd09667aecb467db91cc3d8d4eca1cd2b1ca36eba77e5728777f",
     {EmissivePigment::unlit, false}},
    // Technique_Basic_Material_NoLighting_NoTexture
    {"915c3d376275ed9b255c2f5d87402ae9a6be067a1b1e2efabe9c673604a27f2a",
     "76311ecc4bcacd09667aecb467db91cc3d8d4eca1cd2b1ca36eba77e5728777f",
     {EmissivePigment::unlit, false}},
    // Technique_Basic_NoLighting_VertColor_NoTexture
    {"27802beefd87e9c490e2fd6a882b81ada99279ab77572e9c2048d3c17c890c9c",
     "1944404d9b1d5fb43c3c8be79e644ceb7644c1ed22a16c007141e97cf7ac5350",
     {EmissivePigment::unlit, false}},
    // Technique_Basic_NoLighting
    {"59c4d353447e8f6122efebae6b0d3ecc1bfe6f5d40a0bfe6e5829df2ed86d08e",
     "ec6dc279294504ca389a209809034cacae12f14a03b47a20d202890df3d8e8ef",
     {EmissivePigment::unlit, false}},
    // Technique_Basic_NoLighting_AnimAlpha
    {"030a2a6b38dbdee0493a35c371456adce0793c28d467ce52f9c9943da6ec4778",
     "ec6dc279294504ca389a209809034cacae12f14a03b47a20d202890df3d8e8ef",
     {EmissivePigment::unlit, false}},
    // Technique_Basic_NoLighting_VertColor
    {"59c4d353447e8f6122efebae6b0d3ecc1bfe6f5d40a0bfe6e5829df2ed86d08e",
     "1944404d9b1d5fb43c3c8be79e644ceb7644c1ed22a16c007141e97cf7ac5350",
     {EmissivePigment::unlit, false}},
    // Technique_Basic_NoLighting_VertColor_UVScrolling_SimpleV
    {"59c4d353447e8f6122efebae6b0d3ecc1bfe6f5d40a0bfe6e5829df2ed86d08e",
     "ae8fe3a4181d9eaeb42281074f930d818be248af9d1555d1d7ff6ac01c321281",
     {EmissivePigment::unlit, false}},
    // Technique_Basic_NoLighting_VertColor_NoTexture_Skinned
    {"27802beefd87e9c490e2fd6a882b81ada99279ab77572e9c2048d3c17c890c9c",
     "5a979dce140ccc7f32725a0205247dcb5f76064db8b9f2d9e5cadaca67d9eb17",
     {EmissivePigment::unlit, false}},
    // Technique_Basic_NoLighting_Skinned
    {"59c4d353447e8f6122efebae6b0d3ecc1bfe6f5d40a0bfe6e5829df2ed86d08e",
     "0ce02726304c58bfd175ee0d374508295c89bded6e614a73c592b05285fe9621",
     {EmissivePigment::unlit, false}},
    // Technique_Basic_NoLighting_VertColor_Skinned
    {"59c4d353447e8f6122efebae6b0d3ecc1bfe6f5d40a0bfe6e5829df2ed86d08e",
     "5a979dce140ccc7f32725a0205247dcb5f76064db8b9f2d9e5cadaca67d9eb17",
     {EmissivePigment::unlit, false}},
    // Technique_Basic_NoLighting_VertColor_UVScrolling_SimpleV_Skinned
    {"59c4d353447e8f6122efebae6b0d3ecc1bfe6f5d40a0bfe6e5829df2ed86d08e",
     "2f7580b6927d73b1e75a13bd180e1f09fe9fcc5fafcfb41992af82f6edf3527a",
     {EmissivePigment::unlit, false}},
    // Technique_TwoLayersAdded_NoLighting_VertColor_UVScrolling
    {"f21bea53292eeecbd1d3da2b2767ffd04d71ec116037b632e08e50885e2f277a",
     "d418e104f0257bfd074c74da1c0f66a54a9bcdc528f8daec455fa3e3481a0692",
     {EmissivePigment::unlit, false}},
    // Technique_TwoLayersAdded_NoLighting_VertColor_UVScrolling_Skinned
    {"f21bea53292eeecbd1d3da2b2767ffd04d71ec116037b632e08e50885e2f277a",
     "1efa84f253ce487abb163d5206ba1615e95d26eb44d3bdff911359ec846ddc44",
     {EmissivePigment::unlit, false}},
    // Technique_TwoLayersBlended_NoLighting__VertColor_UVScrolling
    {"050dfabc790b4aebc27e996d068f0a3fc66fa8e76dddd63ae3e332fd24655988",
     "d418e104f0257bfd074c74da1c0f66a54a9bcdc528f8daec455fa3e3481a0692",
     {EmissivePigment::unlit, false}},
    // Technique_TwoLayersBlended_NoLighting__VertColor_UVScrolling_Skinned
    {"050dfabc790b4aebc27e996d068f0a3fc66fa8e76dddd63ae3e332fd24655988",
     "1efa84f253ce487abb163d5206ba1615e95d26eb44d3bdff911359ec846ddc44",
     {EmissivePigment::unlit, false}},
    // Technique_LEGOPPLightingTextured_NL
    {"d8fe58dd0e07c4c9e64e9544e642193eb4a7d989012c880a0879370b9b8a6f3f",
     "822f3a18126cb1d5c8b8eb2b79c4b98bde6a1d3e502fd97820ff39a581e17d63",
     {EmissivePigment::unlit, false}},
    // Technique_LEGOPPLightingVertColorSkinned_NL
    {"95b601979f7ad64c0a8db4a697480c04a61dcde1a428b5e9825f07b7a4d6bcea",
     "3db4ab7a0e32d67f1eef92400f1af80da18aa347d4feb5959c4216b800f44cb7",
     {EmissivePigment::unlit, false}},
};

// Retain the shader while its pointer acts as a cache key. Reset frees the cache.
template<class T> struct Programs {
    struct Entry { Com<T> shader; std::string hash; };
    std::unordered_map<T*, Entry> known;

    std::string_view identify(T* shader) {
        Com<T> ref(shader);
        if (!shader) return {};
        if (auto i = known.find(shader); i != known.end()) return i->second.hash;
        UINT size = 0;
        auto* api = shader->lpVtbl;
        if (FAILED(api->GetFunction(shader, nullptr, &size)) || !size) return {};
        std::vector<BYTE> code(size);
        BYTE digest[32]{};
        if (FAILED(api->GetFunction(shader, code.data(), &size)) ||
            BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, code.data(), size, digest, sizeof digest) < 0)
            return {};
        std::string hash;
        constexpr char hex[] = "0123456789abcdef";
        for (auto byte : digest) {
            hash += hex[byte >> 4];
            hash += hex[byte & 15];
        }
        return known.emplace(shader, Entry{std::move(ref), std::move(hash)}).first->second.hash;
    }
};
} // namespace

// Lighting can finish before transparency while bloom keeps the scene open.
struct Bloom {
    AoView aoView = AoView::normal;
    bool bloom_enabled = false;
    std::unique_ptr<Gtao> ao;
    bool lightingDone=false;
    bool pending() const { return lightingDone || !draws.empty() || (ao && ao->pending(aoView==AoView::casters)); }
    Programs<IDirect3DPixelShader9> pixels;
    Programs<IDirect3DVertexShader9> vertices;
    DrawTrace trace;
    Workspace work;
    Com<IDirect3DSurface9> scene, depth;
    std::vector<IndexedReplay> draws;
    std::vector<EmissiveMaterial> materials;
    std::string_view pixel;
    bool used = false, debug = false;
};

Bloom* create_bloom(bool bloom, bool gtao) noexcept {
    auto* b = new (std::nothrow) Bloom;
    if (b) {
        b->bloom_enabled = bloom;
        if (gtao) b->ao.reset(new (std::nothrow) Gtao);
    }
    return b;
}
void destroy_bloom(Bloom* b) { delete b; }

void cancel_bloom(Bloom* b) {
    if (!b) return;
    b->scene.reset();
    b->depth.reset();
    b->lightingDone=false;
    b->draws.clear();
    b->materials.clear();
    if (b->ao) b->ao->clear();
}

void stop_trace(Bloom* b) {
    if (b) b->trace.stop();
}

void start_trace(Bloom* b,const wchar_t* dir) {
    if (b) b->trace.begin(dir);
}

void trace_target(Bloom* b,IDirect3DDevice9* d,const char* event,DWORD slot,IDirect3DSurface9* surface,
                  DWORD flags,DWORD rects,float z,DWORD stencil) try {
    if (b && b->trace.sampling) b->trace.target(d,event,slot,surface,flags,rects,z,stencil);
} catch (const std::bad_alloc&) { b->trace.stop(); }

void trace_draw(Bloom* b,IDirect3DDevice9* d,const char* kind,D3DPRIMITIVETYPE type,INT base,
                UINT min,UINT vertices,UINT first,UINT count,UINT stride) try {
    if (!b->trace.sampling) return;
    IDirect3DPixelShader9* ps=nullptr;
    IDirect3DVertexShader9* vs=nullptr;
    std::string_view pixel,vertex;
    if (SUCCEEDED(d->lpVtbl->GetPixelShader(d,&ps))) pixel=b->pixels.identify(ps);
    if (SUCCEEDED(d->lpVtbl->GetVertexShader(d,&vs))) vertex=b->vertices.identify(vs);
    b->trace.record(d,bool(b->scene),kind,type,base,min,vertices,first,count,stride,pixel,vertex);
} catch (const std::bad_alloc&) { b->trace.stop(); }

void present_bloom(Bloom* b,IDirect3DDevice9* device) {
    if (!b) return;
    cancel_bloom(b);
    b->trace.present(device);
    // Same idle policy as the preview. Retain buffers across brief scene gaps.
    if (b->used) b->work.idle_frames = 0;
    else if (b->work.targets.scene.surface && ++b->work.idle_frames >= 120) b->work.targets = {};
    if (b->ao && b->ao->t.coverage.surface && ++b->ao->idle_frames >= 120)
        b->ao->t = {};
    b->used = false;
}

void begin_bloom(Bloom* b, IDirect3DDevice9* d, const Msaa& aa, bool debug, AoView aoView,
                 ShadowSettings shadows, float bleed, float aoStrength) {
    auto* api=d->lpVtbl;
    IDirect3DSurface9* rt=nullptr;
    if (FAILED(api->GetRenderTarget(d,0,&rt)) || !rt) return;
    Com<IDirect3DSurface9> target(rt);
    D3DSURFACE_DESC desc{};
    if (FAILED(rt->lpVtbl->GetDesc(rt,&desc))) return;
    IDirect3DSurface9* depth = nullptr;
    if (FAILED(api->GetDepthStencilSurface(d, &depth)) || !depth) return;
    b->depth.reset(depth);
    if (b->ao) {
        b->ao->needRim = aoView==AoView::normal || aoView==AoView::fresnel;
        // The full scene clear above established zero stencil. Only borrow
        // our own multisampled D24S8 while that invariant still holds.
        b->ao->stencilAvailable = depth==aa.depth.get() && aoView!=AoView::shadow;
        b->ao->classifyDraws = aoView==AoView::casters;
        b->ao->bleed = bleed;
        b->ao->aoStrength = aoStrength;
        b->ao->shadowSettings = shadows;
        auto& lights=b->ao->shadowSettings.lights;
        if (aoView!=AoView::lights) lights.debug=0;
        if (diagnostic(aoView)) lights.enabled=false;
        if (aoView!=AoView::reflection) b->ao->shadowSettings.ssr.debug=0;
        if (diagnostic(aoView)) b->ao->shadowSettings.ssr.enabled=false;
        b->ao->shadowSettings.specular.debug=aoView==AoView::specular;
        b->ao->shadows = !debug && (aoView==AoView::shadow || (shadows.enabled && (!diagnostic(aoView) || aoView==AoView::bounce)));
        b->ao->width = desc.Width;
        b->ao->height = desc.Height;
    }
    b->aoView = aoView;
    b->debug = debug;
    b->scene = std::move(target);
}

// Submit the queued draws while the original depth and color pair is still bound.
void before_clear(Bloom* b, IDirect3DDevice9* d, DWORD flags) {
    if (b && b->ao && (flags & D3DCLEAR_STENCIL)) b->ao->stencilAvailable=false;
    if (b && (b->debug || b->pending()) && (flags & D3DCLEAR_ZBUFFER) && !(flags & D3DCLEAR_TARGET)) {
        finish_bloom(b, d);
    }
}

void change_target(Bloom* b, IDirect3DDevice9* d, DWORD slot, IDirect3DSurface9* surface) {
    if (b && b->scene && (slot ? surface != nullptr : surface != b->scene.get())) {
        finish_bloom(b, d);
    }
}

void change_depth(Bloom* b, IDirect3DDevice9* d, IDirect3DSurface9* surface) {
    if (b && b->scene && surface != b->depth.get()) {
        finish_bloom(b, d);
    }
}

void touch_surface(Bloom* b, IDirect3DDevice9* d, const Msaa& aa, IDirect3DSurface9* surface) {
    if (b && b->scene && surface && (surface == aa.stock_color.get() ||
        surface == b->scene.get() || surface == b->depth.get())) {
        finish_bloom(b, d);
    }
}

static void finish_lighting(Bloom* b, IDirect3DDevice9* d) {
    if (!b->ao || b->lightingDone) return;
    b->ao->report={};
    HRESULT replay=E_PENDING;
    if (b->ao->pending(b->aoView==AoView::casters) && !b->debug)
        replay=b->ao->render(d,b->scene.get(),b->depth.get(),b->aoView);
    if (b->trace.sampling) b->trace.shadowPass(*b->ao,b->aoView,replay);
    b->lightingDone=true;
    b->ao->clear();
}

void finish_bloom(Bloom* b, IDirect3DDevice9* d) {
    if (!b || !b->scene) return;
    finish_lighting(b,d);
    if (b->debug || !b->draws.empty()) {
        b->used = true;
        try {
            render(d, b->scene.get(), b->draws, b->materials, b->work, b->debug);
        } catch (const std::bad_alloc&) {}
    }
    cancel_bloom(b);
}

// Match the original minifig/dropshadow.dds base mip exactly, excluding
// the two UI variants. Unreadable or changed data stays visible.
bool circle_shadow(Bloom* b, IDirect3DDevice9* d) {
    if (!b || !b->scene || b->debug || diagnostic(b->aoView)) return false;
    auto* api=d->lpVtbl;
    for (auto [key,expected] : {std::pair{D3DRS_ALPHABLENDENABLE,1u},{D3DRS_ZENABLE,1u},
                               {D3DRS_ZWRITEENABLE,0u},{D3DRS_STENCILENABLE,0u}}) {
        DWORD value=0;
        if (FAILED(api->GetRenderState(d,key,&value)) || value!=expected) return false;
    }
    IDirect3DBaseTexture9* bound=nullptr;
    if (FAILED(api->GetTexture(d,0,&bound)) || !bound) return false;
    Com<IDirect3DBaseTexture9> ref(bound);
    if (bound->lpVtbl->GetType(bound)!=D3DRTYPE_TEXTURE) return false;
    auto* texture=reinterpret_cast<IDirect3DTexture9*>(bound);
    D3DSURFACE_DESC desc{};
    if (FAILED(texture->lpVtbl->GetLevelDesc(texture,0,&desc)) || desc.Width!=128 || desc.Height!=128 ||
        desc.Format!=D3DFMT_DXT3 || desc.Usage & (D3DUSAGE_DYNAMIC|D3DUSAGE_RENDERTARGET)) return false;
    D3DLOCKED_RECT lock{};
    if (FAILED(texture->lpVtbl->LockRect(texture,0,&lock,nullptr,D3DLOCK_READONLY))) return false;
    constexpr int pitch=32*16;
    BYTE blocks[32*pitch];
    if (lock.Pitch>=pitch)
        for (int y=0;y<32;++y)
            std::memcpy(blocks+y*pitch,static_cast<const BYTE*>(lock.pBits)+y*lock.Pitch,pitch);
    if (FAILED(texture->lpVtbl->UnlockRect(texture,0)) || lock.Pitch<pitch) return false;
    constexpr BYTE stock[]{0xf4,0x69,0xf7,0x85,0x8d,0xde,0x68,0x21,0xce,0x9b,0xcb,0x8d,0x89,0x38,0xed,0xad,
                           0x17,0x53,0xb3,0xee,0x8e,0x2f,0xbc,0x64,0x5d,0x49,0x97,0x9e,0x1c,0x61,0xd1,0x0f};
    BYTE digest[32]{};
    return BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,blocks,sizeof blocks,digest,sizeof digest)>=0 &&
           std::memcmp(stock,digest,sizeof digest)==0;
}

void before_draw(Bloom* b, IDirect3DDevice9* d) {
    if (!b || !b->scene) return;
    IDirect3DPixelShader9* ps = nullptr;
    auto* api = d->lpVtbl;
    // Query actual state, including changes made via state blocks.
    if (!b->lightingDone && b->ao && b->ao->shadows && b->ao->stencilAvailable) {
        DWORD enabled=0;
        if (FAILED(api->GetRenderState(d,D3DRS_STENCILENABLE,&enabled)) || enabled)
            b->ao->stencilAvailable=false;
    }
    b->pixel = {};
    if (SUCCEEDED(api->GetPixelShader(d, &ps))) {
        try { b->pixel = b->pixels.identify(ps); }
        catch (const std::bad_alloc&) { cancel_bloom(b); return; }
    }
    // Publish before projected/UI passes or a transition to a depth-free overlay.
    DWORD z = 0;
    if (b->pixel == "c94b7f6336c3c9e78592bd277d8d9e7504d3567525121c2fb4be40adacfa76d8" ||
        b->pixel == "4bf679d59a2643f7cef972ab6aa856008edf3dfcb2ae10420d265d2436004d48" ||
        (b->pending() && SUCCEEDED(api->GetRenderState(d, D3DRS_ZENABLE, &z)) && !z)) {
        finish_bloom(b, d);
        return;
    }
    // The blended sky can precede more opaque geometry. Other depth-tested
    // blends without depth writes start LU's transparent pass. Leave isolated
    // diagnostics at scene end so the particles cannot obscure their output.
    constexpr std::string_view sky="5dcc443b46f8b7a58124edc43c27ac437a5cae5021612fba9ada6288b2cdd777";
    DWORD blend=0,write=0;
    if (z==D3DZB_TRUE && !b->lightingDone && b->ao && b->ao->pending() &&
        !b->debug && !diagnostic(b->aoView) && b->pixel!=sky &&
        SUCCEEDED(api->GetRenderState(d,D3DRS_ALPHABLENDENABLE,&blend)) && blend &&
        SUCCEEDED(api->GetRenderState(d,D3DRS_ZWRITEENABLE,&write)) && !write)
        finish_lighting(b,d);
}

void record_emitter(Bloom* b, IDirect3DDevice9* d, D3DPRIMITIVETYPE type, INT base, UINT min,
                    UINT vertices, UINT start, UINT count) try {
    if (!b || !b->scene || b->pixel.empty() || !count ||
        (type != D3DPT_TRIANGLELIST && type != D3DPT_TRIANGLESTRIP)) return;
    std::string_view vertex;
    if (!b->lightingDone && b->ao && !b->debug && (b->aoView != AoView::bypass || b->ao->shadows || b->ao->shadowSettings.ssr.enabled || b->ao->shadowSettings.specular.enabled || b->ao->shadowSettings.lights.enabled)) {
        IDirect3DVertexShader9* vs = nullptr;
        if (SUCCEEDED(d->lpVtbl->GetVertexShader(d,&vs))) {
            vertex = b->vertices.identify(vs);
            b->ao->record(d,b->pixel,vertex,{{},type,base,min,vertices,start,count});
        }
    }
    if (!b->bloom_enabled || diagnostic(b->aoView)) return;
    auto candidates = std::span<const Pair>(catalog);
    if (std::any_of(std::begin(unlit_catalog), std::end(unlit_catalog),
            [&](const Pair& pair) { return b->pixel == pair.ps; }))
        candidates = unlit_catalog;
    for (const auto& pair : candidates) {
        if (b->pixel != pair.ps) continue;
        if (vertex.empty()) {
            IDirect3DVertexShader9* vs = nullptr;
            if (FAILED(d->lpVtbl->GetVertexShader(d, &vs))) return;
            vertex = b->vertices.identify(vs);
            if (vertex.empty()) return;
        }
        if (vertex != pair.vs) continue;
        if (FAILED(qualify_emissive_material(d, pair.material))) return;
        // The original adapter's replay budget. Never publish a partial list on overflow.
        if (b->draws.size() >= 256) { cancel_bloom(b); return; }
        IDirect3DStateBlock9* state = nullptr;
        if (FAILED(d->lpVtbl->CreateStateBlock(d, D3DSBT_ALL, &state))) { cancel_bloom(b); return; }
        b->draws.push_back({Com<IDirect3DStateBlock9>(state), type, base, min, vertices, start, count});
        b->materials.push_back(pair.material);
        return;
    }
} catch (const std::bad_alloc&) { cancel_bloom(b); }

} // namespace lu
