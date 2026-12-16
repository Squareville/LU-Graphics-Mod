#include "settings.h"
#include "mod_paths.h"
#include "ownership.h"

namespace lu {
static D3DMULTISAMPLE_TYPE readSettings(Settings& config) {
    wchar_t path[MAX_PATH]{}, dev[MAX_PATH]{}, value[16]{};
    auto* file=settingsPath(path);
    if (!file || !debugPath(dev)) return D3DMULTISAMPLE_NONE;

    auto enabled=[&](const wchar_t* section) {
        return GetPrivateProfileIntW(section,L"Enabled",1,path)==1;
    };
    auto option=[&](const wchar_t* section,const wchar_t* key,UINT fallback,UINT low,UINT high) {
        UINT v=GetPrivateProfileIntW(section,key,fallback,path);
        return v>=low && v<=high ? v : fallback;
    };
    auto percent=[&](const wchar_t* section,const wchar_t* key,UINT fallback) {
        return .01f*option(section,key,fallback,0,100);
    };
    config.bloom=enabled(L"Bloom");
    config.gtao=enabled(L"GTAO");
    config.aoStrength=percent(L"GTAO",L"Strength",70);
    config.bleed=config.gtao ? percent(L"GTAO",L"ColorBleed",100) : 0.f;

    auto& lights=config.shadows.lights;
    lights.enabled=enabled(L"Lights");
    if (lights.enabled) {
        static LightCatalog catalog;
        try {
            catalog.load(path);
            lights.catalog=&catalog;
        } catch (...) { lights={}; }
    }
    auto& ssr=config.shadows.ssr;
    ssr.enabled=enabled(L"SSR");
    ssr.fullResolution=option(L"SSR",L"FullResolution",0,0,1)==1;
    ssr.strength=percent(L"SSR",L"Strength",50);
    ssr.grazing=percent(L"SSR",L"GrazingStrength",50);
    ssr.plastic=percent(L"SSR",L"Roughness",40);
    ssr.polished=percent(L"SSR",L"PolishedMetal",10);
    ssr.brushed=percent(L"SSR",L"BrushedMetal",55);
    ssr.distance=float(option(L"SSR",L"MaxDistance",40,1,1024));
    ssr.quality=option(L"SSR",L"Quality",2,1,3);
    auto& spec=config.shadows.specular;
    spec.enabled=enabled(L"AmbientSpecular");
    spec.exponent=float(option(L"AmbientSpecular",L"Exponent",96,1,1024));
    spec.strength=percent(L"AmbientSpecular",L"Strength",25);
    config.shadows.enabled=enabled(L"Shadows");

    auto preview=[&](const wchar_t* key,UINT limit) {
        auto v=GetPrivateProfileIntW(L"Debug",key,0,dev);
        return v<=limit ? v : 0u;
    };
    config.debug.hotkeys=GetPrivateProfileIntW(L"Debug",L"Hotkeys",1,dev)==1;
    config.shadows.inspectorHotkey=config.debug.hotkeys;
    config.debug.capture=GetPrivateProfileIntW(L"Logging",L"Capture",0,dev)==1;
    config.debug.hideCircles=!config.shadows.enabled && preview(L"HideCircles",1);
    const auto ao=config.gtao ? preview(L"GTAO",config.bleed>0 ? 3 : 2) : 0u;
    const auto shadow=preview(L"Shadows",3);
    if (lights.enabled && (lights.debug=preview(L"Lights",5))!=0) config.debug.view=AoView::lights;
    else if (ssr.enabled && (ssr.debug=preview(L"SSR",6))!=0) config.debug.view=AoView::reflection;
    else if (spec.enabled && preview(L"AmbientSpecular",1)) config.debug.view=AoView::specular;
    else if (shadow==1) config.debug.view=AoView::casters;
    else if (shadow==2 && config.shadows.enabled) config.debug.view=AoView::shadow;
    else if (shadow==3) config.debug.view=AoView::normals;
    else if (ao==1) config.debug.view=AoView::isolated;
    else if (ao==2) config.debug.view=AoView::fresnel;
    else if (ao==3) config.debug.view=AoView::bounce;
    else config.debug.emission=config.bloom && preview(L"Bloom",1);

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
    config.shadows.distance=distance(L"Distance",config.shadows.distance);
    config.shadows.frontendDistance=distance(L"FrontendDistance",config.shadows.frontendDistance);
    wchar_t casterPath[MAX_PATH+std::size(L"ShadowCasters.ini")]{};
    wcsncpy_s(casterPath,path,file-path);
    if (wcscat_s(casterPath,L"ShadowCasters.ini")) return D3DMULTISAMPLE_NONE;
    auto caster=[&](const wchar_t* name) {
        return GetPrivateProfileIntW(L"ShadowCasters",name,1,casterPath)==1;
    };
    config.shadows.groups={caster(L"Characters"),caster(L"Smashables"),caster(L"Vehicles"),caster(L"Misc")};
    if (config.shadows.enabled || config.debug.hotkeys || config.debug.view==AoView::casters) {
        static Catalog catalog;
        try { catalog.load(casterPath); config.shadows.catalog=&catalog; }
        catch (const std::bad_alloc&) { config.shadows.catalog=nullptr; }
    }
    GetPrivateProfileStringW(L"Shadows", L"Filter", L"PCSS", value, 16, path);
    config.shadows.pcss = _wcsicmp(value,L"PCF") != 0;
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
