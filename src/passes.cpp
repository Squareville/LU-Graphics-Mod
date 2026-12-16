#include "passes.h"
#include <bit>
#include <cmath>
#include <limits>

namespace lu {
HRESULT create_pixel_shader(IDirect3DDevice9* device, const DWORD* bytecode, Com<IDirect3DPixelShader9>& output) {
    IDirect3DPixelShader9* program = nullptr;
    const auto hr = device->lpVtbl->CreatePixelShader(device, bytecode, &program);
    output.reset(program);
    return hr;
}

HRESULT create_texture_target(IDirect3DDevice9* device, UINT width, UINT height, TextureTarget& target, D3DFORMAT format) {
    IDirect3DTexture9* texture = nullptr;
    auto hr = device->lpVtbl->CreateTexture(device, width, height, 1, D3DUSAGE_RENDERTARGET,
        format, D3DPOOL_DEFAULT, &texture, nullptr);
    if (FAILED(hr)) return hr;
    target.texture.reset(texture);
    IDirect3DSurface9* surface = nullptr;
    hr = texture->lpVtbl->GetSurfaceLevel(texture, 0, &surface);
    target.surface.reset(surface);
    target.width = width;
    target.height = height;
    return hr;
}

HRESULT draw_pixel_pass(IDirect3DDevice9* device, IDirect3DSurface9* destination, UINT width, UINT height,
                        IDirect3DPixelShader9* pixel, IDirect3DTexture9* input,
                        D3DTEXTUREFILTERTYPE filter, std::span<const float> constants,
                        IDirect3DTexture9* second, bool additive, std::span<IDirect3DTexture9* const> extra_inputs,
                        bool write_alpha,const RECT* destination_rect, IDirect3DSurface9* multiply_depth, bool isolate, bool premultiplied, DWORD linearFrom,
                        IDirect3DSurface9* auxiliary) {
    if (constants.size() % 4 != 0 || extra_inputs.size() > 14) return D3DERR_INVALIDCALL;
    const RECT bounds=destination_rect ? *destination_rect : RECT{0,0,static_cast<LONG>(width),static_cast<LONG>(height)};
    if (bounds.left<0 || bounds.top<0 || bounds.right<=bounds.left || bounds.bottom<=bounds.top ||
        static_cast<UINT>(bounds.right)>width || static_cast<UINT>(bounds.bottom)>height) return D3DERR_INVALIDCALL;
    auto* api = device->lpVtbl;
    auto hr = api->SetTexture(device, 0, nullptr);
    auto set = [&hr](HRESULT value) { if (SUCCEEDED(hr) && FAILED(value)) hr = value; };
    set(api->SetTexture(device, 1, nullptr));
    const auto sampler_count = 2u + static_cast<DWORD>(extra_inputs.size());
    for (DWORD i=2; i<sampler_count; ++i) set(api->SetTexture(device,i,nullptr));
    set(api->SetDepthStencilSurface(device, nullptr));
    set(api->SetRenderTarget(device, 0, destination));
    set(api->SetVertexShader(device, nullptr));
    set(api->SetFVF(device, D3DFVF_XYZRHW | D3DFVF_TEX1));
    set(api->SetPixelShader(device, pixel));
    if (!constants.empty()) set(api->SetPixelShaderConstantF(device, 0, constants.data(),
        static_cast<UINT>(constants.size() / 4)));
    const struct { D3DRENDERSTATETYPE key; DWORD value; } states[] = {
        {D3DRS_ZENABLE, D3DZB_FALSE}, {D3DRS_ZWRITEENABLE, FALSE}, {D3DRS_STENCILENABLE, FALSE},
        {D3DRS_ALPHATESTENABLE, FALSE}, {D3DRS_SCISSORTESTENABLE, FALSE}, {D3DRS_CULLMODE, D3DCULL_NONE},
        {D3DRS_FOGENABLE, FALSE}, {D3DRS_FILLMODE, D3DFILL_SOLID}, {D3DRS_CLIPPLANEENABLE, 0},
        {D3DRS_ALPHABLENDENABLE, additive ? 1u : 0u}, {D3DRS_SEPARATEALPHABLENDENABLE, FALSE},
        {D3DRS_SRCBLEND, D3DBLEND_ONE}, {D3DRS_DESTBLEND, D3DBLEND_ONE}, {D3DRS_BLENDOP, D3DBLENDOP_ADD},
        {D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE |
            (write_alpha ? D3DCOLORWRITEENABLE_ALPHA : 0u)},
        {D3DRS_SRGBWRITEENABLE, FALSE}, {D3DRS_MULTISAMPLEMASK, MAXDWORD}, {D3DRS_MULTISAMPLEANTIALIAS, TRUE},
    };
    for (const auto& entry : states) set(api->SetRenderState(device, entry.key, entry.value));
    // Modulate the native color samples in place. Reject foreground samples
    // missing from the replay, and never change the scene depth or alpha.
    if (multiply_depth) {
        set(api->SetDepthStencilSurface(device,multiply_depth));
        set(api->SetRenderState(device,D3DRS_ZENABLE,TRUE));
        set(api->SetRenderState(device,D3DRS_ZFUNC,D3DCMP_LESSEQUAL));
        set(api->SetRenderState(device,D3DRS_ALPHABLENDENABLE,TRUE));
        if (isolate) {
            if (FAILED(hr)) return hr;
            set(api->Clear(device,0,nullptr,D3DCLEAR_TARGET,0,1.f,0));
            set(api->SetRenderState(device,D3DRS_ALPHABLENDENABLE,FALSE));
        } else if (premultiplied) {
            // SSR already includes the hit weight in RGB. Keep the uncovered
            // fraction of each native sample, including the entire sample on a miss.
            set(api->SetRenderState(device,D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA));
        } else if (additive) {
            // Modulate bounce by each shaded MSAA sample to retain surface color.
            set(api->SetRenderState(device,D3DRS_SRCBLEND,D3DBLEND_DESTCOLOR));
        } else if (!additive) {
            set(api->SetRenderState(device,D3DRS_BLENDOP,D3DBLENDOP_REVSUBTRACT));
            set(api->SetRenderState(device,D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA));
        }
    }
    for (DWORD sampler=0; sampler<sampler_count; ++sampler) {
        set(api->SetSamplerState(device, sampler, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP));
        set(api->SetSamplerState(device, sampler, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP));
        auto sampleFilter=sampler>=linearFrom ? D3DTEXF_LINEAR : filter;
        set(api->SetSamplerState(device, sampler, D3DSAMP_MINFILTER, sampleFilter));
        set(api->SetSamplerState(device, sampler, D3DSAMP_MAGFILTER, sampleFilter));
        set(api->SetSamplerState(device, sampler, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
        set(api->SetSamplerState(device, sampler, D3DSAMP_SRGBTEXTURE, FALSE));
    }
    set(api->SetTexture(device, 0, reinterpret_cast<IDirect3DBaseTexture9*>(input)));
    if (second) set(api->SetTexture(device, 1, reinterpret_cast<IDirect3DBaseTexture9*>(second)));
    for (DWORD i=2; i<sampler_count; ++i)
        set(api->SetTexture(device,i,reinterpret_cast<IDirect3DBaseTexture9*>(extra_inputs[i-2])));
    const auto left=static_cast<float>(bounds.left)-.5f, top=static_cast<float>(bounds.top)-.5f;
    const auto right = static_cast<float>(bounds.right) - 0.5f;
    const auto bottom = static_cast<float>(bounds.bottom) - 0.5f;
    struct Vertex { float x, y, z, rhw, u, v; };
    const Vertex quad[] = {{left, top, 0, 1, 0, 0}, {right, top, 0, 1, 1, 0},
        {left, bottom, 0, 1, 0, 1}, {right, bottom, 0, 1, 1, 1}};
    if (auxiliary && SUCCEEDED(hr)) {
        set(api->SetRenderState(device,D3DRS_COLORWRITEENABLE1,15));
        if (SUCCEEDED(hr)) set(api->SetRenderTarget(device,1,auxiliary));
    }
    if (FAILED(hr)) return hr;
    set(api->DrawPrimitiveUP(device,D3DPT_TRIANGLESTRIP,2,quad,sizeof(Vertex)));
    if (auxiliary) set(api->SetRenderTarget(device,1,nullptr));
    return hr;
}

HRESULT qualify_stable_indexed_geometry(IDirect3DDevice9* device) {
    // A state block retains resource bindings, not the contents of streaming geometry.
    auto* api = device->lpVtbl;
    IDirect3DIndexBuffer9* indices = nullptr;
    auto status = api->GetIndices(device, &indices);
    const Com<IDirect3DIndexBuffer9> index_ref(indices);
    D3DINDEXBUFFER_DESC index_desc{};
    if (FAILED(status) || !indices || FAILED(indices->lpVtbl->GetDesc(indices, &index_desc)) ||
        (index_desc.Usage & D3DUSAGE_DYNAMIC)) return D3DERR_NOTAVAILABLE;
    IDirect3DVertexDeclaration9* decl = nullptr;
    status = api->GetVertexDeclaration(device, &decl);
    const Com<IDirect3DVertexDeclaration9> declaration(decl);
    std::array<D3DVERTEXELEMENT9, MAXD3DDECLLENGTH + 1> elements{};
    UINT length = static_cast<UINT>(elements.size());
    if (FAILED(status) || !decl || FAILED(decl->lpVtbl->GetDeclaration(decl, elements.data(), &length)) ||
        length < 2 || length > elements.size() || elements[length-1].Stream != 0xff) return D3DERR_NOTAVAILABLE;
    unsigned seen = 0;
    for (UINT i = 0; i < length - 1; ++i) {
        const auto stream = elements[i].Stream;
        if (stream >= 16) return D3DERR_NOTAVAILABLE;
        if (seen & (1u << stream)) continue;
        seen |= 1u << stream;
        IDirect3DVertexBuffer9* buffer = nullptr;
        UINT offset = 0, stride = 0, frequency = 0;
        status = api->GetStreamSource(device, stream, &buffer, &offset, &stride);
        const Com<IDirect3DVertexBuffer9> retained(buffer);
        D3DVERTEXBUFFER_DESC desc{};
        if (FAILED(status) || !buffer || !stride || FAILED(buffer->lpVtbl->GetDesc(buffer, &desc)) ||
            (desc.Usage & D3DUSAGE_DYNAMIC) || FAILED(api->GetStreamSourceFreq(device, stream, &frequency)) ||
            frequency != 1) return D3DERR_NOTAVAILABLE;
    }
    return S_OK;
}

HRESULT isolate_linear_table_fog(IDirect3DDevice9* device) {
    auto* api = device->lpVtbl;
    DWORD enabled = 0, mode = 0, start = 0, end = 0;
    auto hr = api->GetRenderState(device,D3DRS_FOGENABLE,&enabled);
    if (FAILED(hr) || !enabled) return hr;
    hr = api->GetRenderState(device,D3DRS_FOGTABLEMODE,&mode);
    if (SUCCEEDED(hr)) hr = api->GetRenderState(device,D3DRS_FOGSTART,&start);
    if (SUCCEEDED(hr)) hr = api->GetRenderState(device,D3DRS_FOGEND,&end);
    if (FAILED(hr)) return hr;
    const auto lower = std::bit_cast<float>(start), upper = std::bit_cast<float>(end);
    if (mode != D3DFOG_LINEAR || !std::isfinite(lower) || !std::isfinite(upper) || upper <= lower)
        return D3DERR_NOTAVAILABLE;
    // Keep the driver's attenuation without adding the original fog color.
    return api->SetRenderState(device,D3DRS_FOGCOLOR,0);
}

HRESULT draw_depth_equal_replay(IDirect3DDevice9* device, const TextureTarget& target,
                                std::span<const IndexedReplay> draws, const std::function<HRESULT(size_t)>& bind, bool rebuild_depth) {
    if (draws.empty()) return D3DERR_INVALIDCALL;
    auto* api = device->lpVtbl;
    auto hr = api->SetRenderTarget(device, 0, target.surface.get());
    // The next UI draw may already have restricted the scissor rectangle.
    if (SUCCEEDED(hr)) hr = api->SetRenderState(device, D3DRS_SCISSORTESTENABLE, FALSE);
    if (SUCCEEDED(hr)) hr = api->Clear(device, 0, nullptr, D3DCLEAR_TARGET | (rebuild_depth ? D3DCLEAR_ZBUFFER : 0), 0, 1.0f, 0);
    for (size_t i = 0; i < draws.size(); ++i) {
        const auto& draw = draws[i];
        if (FAILED(hr)) break;
        if (draw.state) hr = draw.state->lpVtbl->Apply(draw.state.get());
        // State blocks restore the viewport but do not change render targets.
        auto set = [&hr](HRESULT value) { if (SUCCEEDED(hr) && FAILED(value)) hr = value; };
        if (FAILED(hr)) break;
        // Compact bindings leave the replay depth and sRGB policy intact.
        // Full state blocks overwrite it. Coverage can change RGB writes per draw.
        if (!i || draw.state || draws[i-1].state) {
            if (!rebuild_depth) {
                set(api->SetRenderState(device, D3DRS_ZFUNC, D3DCMP_EQUAL));
                set(api->SetRenderState(device, D3DRS_ZWRITEENABLE, FALSE));
            }
            set(api->SetRenderState(device, D3DRS_SRGBWRITEENABLE, FALSE));
        }
        set(api->SetRenderState(device, D3DRS_COLORWRITEENABLE,
            D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE));
        if (SUCCEEDED(hr)) hr = bind(i);
        if (hr == S_FALSE) { hr = S_OK; continue; }
        if (SUCCEEDED(hr)) hr = api->DrawIndexedPrimitive(device, draw.type, draw.base, draw.min_vertex,
            draw.vertex_count, draw.start_index, draw.primitives);
    }
    return hr;
}

} // namespace lu
