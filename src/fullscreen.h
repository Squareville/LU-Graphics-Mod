#pragma once
#include <string_view>

namespace lu {
// FullscreenEffects programs with and without leading D3DX comments.
constexpr bool nativeBlur(std::string_view ps) {
    return ps=="896ef1389a56e7192fdf85b903240a09021e6e252a6968e28fc708a1875a106a" ||
           ps=="bda99cf375fded8f1d5fd7402ba7310812ea81a178b4093e2b796302e7f375f4";
}
constexpr const char* fullscreenEffect(std::string_view ps) {
    if (ps.empty()) return "";
    if (nativeBlur(ps)) return "Blur";
    constexpr struct { const char *name, *original, *stripped; } programs[]={
        {"TexturedQuad","fb2531b6426fad8646dad429f9b660911159ed4ca4c4e5a4dbd3d52a0236cfe1",
                        "81e4ad6ef85eb5ae500561c3dbc686343670ea7048ca1fd81d32a96669182c17"},
        {"Overlay","ff1c939fa4ce37f82a2c92a316869f20679cd9ba09a6e0d558fc572b531fc24b",
                   "c2d99707ac7ddcb0b8f2a7dfaa3c5644189dd486da65a17270a28889a4f084b2"},
        {"Fade","b6e8780ea1f65c23b37606229897bf60c7f073483f5d69c7b7c30a2673f55d6b",
                "43b1d80cc2a5cd81cc0fb1d0b552f4e8226cc1a06f36c0e003484b1c0af367e6"},
        {"ColorLUTBlending","22419031109a3ddd2e11f4740cef6122ad6e7bfa193d5e58f3e8c86e70798005",
                            "23496fdbd88c8176d1aaf5c3fde0f48cdcca584ba8c8a26fade173e959e6d2e0"},
        {"ColorLUT","8dc861cae30baee0fc3df3318fd02eb65286c91dcf48c45e46a536de81b53d75",
                    "98570fe019ab30244d04585d875af4d08a38116212a8588307a4fb49c7996a6f"}
    };
    for (auto& p:programs)
        if (ps==p.original || ps==p.stripped) return p.name;
    return "";
}
} // namespace lu
