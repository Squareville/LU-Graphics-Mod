#include "settings.h"
#include "../shared/mod_paths.h"
#include "ownership.h"
#include <cmath>
#include <cwchar>

namespace lu {
static D3DMULTISAMPLE_TYPE readSettings(Settings& config) {
    wchar_t path[MAX_PATH]{}, dev[MAX_PATH]{}, value[16]{};
    auto* file=settingsPath(path);
    if (!file || !debugPath(dev)) return D3DMULTISAMPLE_NONE;

    auto enabled=[&](const wchar_t* section, bool fallback=true) {
        return GetPrivateProfileIntW(section,L"Enabled",fallback,path)==1;
    };
    auto option=[&](const wchar_t* section,const wchar_t* key,UINT fallback,UINT low,UINT high) {
        UINT v=GetPrivateProfileIntW(section,key,fallback,path);
        return v>=low && v<=high ? v : fallback;
    };
    auto percent=[&](const wchar_t* section,const wchar_t* key,UINT fallback) {
        return .01f*option(section,key,fallback,0,100);
    };
    auto scale=[&](const wchar_t* section,const wchar_t* key,UINT low) {
        return .01f*option(section,key,100,low,200);
    };
    config.lodDistance=option(L"LOD",L"Distance",400,10,1000);

    config.fovDegrees=option(L"Camera",L"FOV",40,0,170);
    if (config.fovDegrees>0 && config.fovDegrees<5) config.fovDegrees=40;
    config.adjustDistance=option(L"Camera",L"AdjustDistance",1,0,1)!=0;
    config.shoulderEnabled=enabled(L"ShoulderCamera",false);
    auto shoulderValue=[&](const wchar_t* key,float fallback) {
        const auto length=GetPrivateProfileStringW(L"ShoulderCamera",key,L"",value,16,path);
        wchar_t* end=nullptr;
        const float number=std::wcstof(value,&end);
        return length && length<15 && end==value+length && std::isfinite(number) ? number : fallback;
    };
    config.shoulderOffset=shoulderValue(L"Offset",config.shoulderOffset);
    config.shoulderThreshold=percent(L"ShoulderCamera",L"Threshold",15);
    const float seconds=shoulderValue(L"Transition",config.shoulderTransition);
    if (seconds>=0) config.shoulderTransition=seconds;

    if (enabled(L"Bokeh",false)) config.bokehRadius=scale(L"Bokeh",L"Radius",1);
    auto& camera=config.camera;
    if (enabled(L"Vignette",false)) camera.vignette=percent(L"Vignette",L"Strength",25);
    camera.radius=percent(L"Vignette",L"Radius",75);
    camera.softness=percent(L"Vignette",L"Softness",60);
    if (enabled(L"ChromaticAberration",false))
        camera.aberration=percent(L"ChromaticAberration",L"Strength",25);
    if (enabled(L"FilmGrain",false)) camera.grain=percent(L"FilmGrain",L"Strength",8);
    camera.grainSize=scale(L"FilmGrain",L"Size",1);
    config.bloom.enabled=enabled(L"Bloom");
    config.bloom.radius=scale(L"Bloom",L"Radius",1);
    config.bloom.intensity=scale(L"Bloom",L"Intensity",0);
    config.lighting.gtao.radius*=scale(L"GTAO",L"Radius",1);
    config.lighting.gtao.enabled=enabled(L"GTAO");
    config.lighting.gtao.strength=percent(L"GTAO",L"Strength",70);
    config.lighting.gtao.colorBleed=config.lighting.gtao.enabled ? percent(L"GTAO",L"ColorBleed",100) : 0.f;

    auto& lights=config.lighting.lights;
    lights.enabled=enabled(L"Lights");
    if (lights.enabled) {
        static LightCatalog catalog;
        try {
            catalog.load(path);
            lights.catalog=&catalog;
        } catch (...) { lights={}; }
    }
    auto& ssr=config.lighting.ssr;
    ssr.enabled=enabled(L"SSR");
    ssr.environment=enabled(L"PBR",false);
    ssr.charactersOnly=option(L"PBR",L"CharactersOnly",1,0,1)!=0;
    ssr.environmentStrength=.01f*option(L"PBR",L"Strength",50,0,200);
    ssr.pbrPlastic=percent(L"PBR",L"Roughness",20);
    ssr.fullResolution=option(L"SSR",L"FullResolution",0,0,1)==1;
    ssr.strength=percent(L"SSR",L"Strength",50);
    ssr.grazing=percent(L"SSR",L"GrazingStrength",50);
    ssr.plastic=percent(L"SSR",L"Roughness",40);
    ssr.polished=percent(L"SSR",L"PolishedMetal",10);
    ssr.brushed=percent(L"SSR",L"BrushedMetal",55);
    ssr.distance=float(option(L"SSR",L"MaxDistance",40,1,1024));
    ssr.quality=option(L"SSR",L"Quality",2,1,3);
    auto& spec=config.lighting.specular;
    spec.enabled=enabled(L"AmbientSpecular");
    spec.exponent=float(option(L"AmbientSpecular",L"Exponent",96,1,1024));
    spec.strength=percent(L"AmbientSpecular",L"Strength",25);
    auto& shadows=config.lighting.shadows;
    shadows.enabled=enabled(L"Shadows",false);

    auto preview=[&](const wchar_t* key,UINT limit) {
        auto v=GetPrivateProfileIntW(L"Debug",key,0,dev);
        return v<=limit ? v : 0u;
    };
    config.debug.hotkeys=GetPrivateProfileIntW(L"Debug",L"Hotkeys",0,dev)==1;
    shadows.inspectorHotkey=config.debug.hotkeys;
    config.debug.capture=GetPrivateProfileIntW(L"Logging",L"Capture",0,dev)==1;
    config.debug.hideCircles=!shadows.enabled && preview(L"HideCircles",1);
    const auto ao=config.lighting.gtao.enabled ? preview(L"GTAO",config.lighting.gtao.colorBleed>0 ? 3 : 2) : 0u;
    const auto shadow=preview(L"Shadows",3);
    const auto lightView=lights.enabled ? preview(L"Lights",ViewSelection::lightCount) : 0u;
    const auto ssrView=ssr.enabled ? preview(L"SSR",ViewSelection::ssrCount) : 0u;
    if (lightView) config.debug.view={RenderView::lights,lightView};
    else if (ssrView) config.debug.view={RenderView::ssr,ssrView};
    else if (spec.enabled && preview(L"AmbientSpecular",1)) config.debug.view.mode=RenderView::specular;
    else if (shadow==1) config.debug.view.mode=RenderView::casters;
    else if (shadow==2 && shadows.enabled) config.debug.view.mode=RenderView::shadow;
    else if (shadow==3) config.debug.view.mode=RenderView::normals;
    else if (ao==1) config.debug.view.mode=RenderView::gtaoOnly;
    else if (ao==2) config.debug.view.mode=RenderView::fresnel;
    else if (ao==3) config.debug.view.mode=RenderView::colorBleed;
    else config.debug.emission=config.bloom.enabled && preview(L"Bloom",1);

    auto distance=[&](const wchar_t* key,float fallback) {
        wchar_t text[32]{};
        auto count=GetPrivateProfileStringW(L"Shadows",key,L"",text,32,path);
        if (!count || count>=31) return fallback;
        unsigned result=0;
        for (auto c:text) {
            if (!c) break;
            if (c<L'0' || c>L'9' || result>(UINT_MAX-unsigned(c-L'0'))/10) return fallback;
            result=result*10+unsigned(c-L'0');
        }
        return result ? float(result) : fallback;
    };
    shadows.distance=distance(L"Distance",shadows.distance);
    shadows.frontendDistance=distance(L"FrontendDistance",shadows.frontendDistance);
    wchar_t casterPath[MAX_PATH+std::size(L"shadowcasters.ini")]{};
    wcsncpy_s(casterPath,path,file-path);
    if (wcscat_s(casterPath,L"shadowcasters.ini")) return D3DMULTISAMPLE_NONE;
    auto caster=[&](const wchar_t* name) {
        return GetPrivateProfileIntW(L"ShadowCasters",name,1,casterPath)==1;
    };
    shadows.groups={caster(L"Characters"),caster(L"Smashables"),caster(L"Vehicles"),caster(L"Misc")};
    if ((ssr.environment && ssr.charactersOnly) || shadows.enabled || config.debug.hotkeys || config.debug.view.mode==RenderView::casters) {
        static Catalog catalog;
        try { catalog.load(casterPath); shadows.catalog=&catalog; }
        catch (const std::bad_alloc&) { shadows.catalog=nullptr; }
    }
    GetPrivateProfileStringW(L"Shadows", L"Filter", L"PCSS", value, 16, path);
    shadows.pcss = _wcsicmp(value,L"PCF") != 0;
    GetPrivateProfileStringW(L"MSAA", L"Samples", L"4", value, 16, path);
    if (!wcscmp(value, L"4")) return D3DMULTISAMPLE_4_SAMPLES;
    if (!wcscmp(value, L"2")) return D3DMULTISAMPLE_2_SAMPLES;
    return D3DMULTISAMPLE_NONE;
}

const Settings& startupSettings() {
    static const Settings defaults=[] {
        Settings config;
        config.samples=readSettings(config);
        return config;
    }();
    return defaults;
}
} // namespace lu
