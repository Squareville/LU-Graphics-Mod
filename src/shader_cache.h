#pragma once
#include "msaa.h"
#include <bcrypt.h>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace lu {
// Retain the shader while its pointer acts as a cache key. Reset frees the cache.
template<class T> struct ShaderCache {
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
} // namespace lu
