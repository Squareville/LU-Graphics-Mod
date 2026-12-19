// Included only in the baker's loopback LocalWorld.cpp.
#include <fstream>
#include <filesystem>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <string>

static void BakerTick() {
    using namespace std::chrono;
    namespace fs = std::filesystem;
    static auto next = steady_clock::now();
    if (steady_clock::now() < next) return;
    next = steady_clock::now() + milliseconds(200);
    static const auto dir = _wgetenv(L"LU_BAKER_RUN");
    static const auto allowed = _wgetenv(L"LU_BAKER_WORLDS");
    if (!dir || !*dir || !allowed) return;
    constexpr uint64_t id = (1ULL << 60) | 900001;
    auto* player = PlayerManager::GetPlayer(id);
    if (!player || !player->GetPlayerReadyForUpdates()) return;
    const unsigned world = Game::server->GetZoneID();
    const unsigned instance = Game::server->GetInstanceID();
    const auto p = player->GetPosition();
    const fs::path root(dir);
    static unsigned last = 0;
    auto tmp = root / ("world-" + std::to_string(instance) + ".tmp");
    std::ofstream out(tmp);
    out.precision(9);
    out << world << ' ' << instance << ' ' << id << ' ' << last << ' '
        << p.x << ' ' << p.y << ' ' << p.z;
    out.close();
    if (!out) return;
    std::error_code ec;
    fs::rename(tmp, root / "ready", ec);
    if (ec) return;
    std::ifstream in(root / "request");
    unsigned seq, source, fromInstance, target;
    uint64_t who;
    NiPoint3 pos;
    if (!(in >> seq >> source >> fromInstance >> who >> target >> pos.x >> pos.y >> pos.z)
        || seq <= last || source != world || fromInstance != instance || who != id
        || target < 1000 || target >= 65535
        || !std::wcsstr(allowed, (L"," + std::to_wstring(target) + L",").c_str())
        || !(std::abs(pos.x)<4096 && std::abs(pos.z)<4096 && std::abs(pos.y)<4096)) return;
    in.close();
    auto* character = player->GetComponent<CharacterComponent>();
    if (!character) return;
    last = seq;
    if (target != world) character->SendToZone(target);
    else {
        // Colliders can arrive after the teleport, especially in Nexus Tower.
        GameMessages::SendSetGravityScale(id, 0.0f, player->GetSystemAddress());
        GameMessages::SendTeleport(id, pos, player->GetRotation(), player->GetSystemAddress());
    }
}
