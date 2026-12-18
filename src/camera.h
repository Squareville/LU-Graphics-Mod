#pragma once
#include "passes.h"
#include "settings.h"

namespace lu {
struct Camera {
    CameraSettings settings;
    unsigned frameIndex=0;
    Com<IDirect3DVertexShader9> bokehVS;
    Com<IDirect3DPixelShader9> bokehPS;
    bool drawBokeh(IDirect3DDevice9*,float scale,float& radius);
    bool pending=false;
    TextureTarget input;
    Com<IDirect3DPixelShader9> shader;
    HRESULT render(IDirect3DDevice9*, IDirect3DSurface9* color, IDirect3DSurface9* depth);
};
} // namespace lu
