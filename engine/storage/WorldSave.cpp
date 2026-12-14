#include "WorldSave.h"

#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "../core/Log.h"

namespace forge {

namespace {

constexpr uint32_t kWorldMagic = 0x57475246u;  // "FRGW"
constexpr uint32_t kWorldVersion = 1u;
constexpr uint32_t kSettingsMagic = 0x53475246u; // "FRGS"

uint64_t fnv1a64(const uint8_t* data, size_t len) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)data[i];
        h *= 1099511628211ull;
    }
    return h;
}

void ensureDir(const std::string& p) {
    mkdir(p.c_str(), 0755);
}

std::string worldsDir(const std::string& root) {
    ensureDir(root);
    std::string d = root + "/worlds";
    ensureDir(d);
    return d;
}

bool atomicWriteFile(const std::string& path, const std::vector<uint8_t>& bytes) {
    std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) {
        FLOGE("atomicWriteFile open failed: %s", tmp.c_str());
        return false;
    }
    size_t written = std::fwrite(bytes.data(), 1, bytes.size(), f);
    std::fflush(f);
    fsync(fileno(f));
    std::fclose(f);
    if (written != bytes.size()) {
        std::remove(tmp.c_str());
        return false;
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        std::remove(tmp.c_str());
        return false;
    }
    return true;
}

bool readAllBytes(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    if (sz <= 0) { std::fclose(f); return false; }
    std::fseek(f, 0, SEEK_SET);
    out.resize((size_t)sz);
    size_t rd = std::fread(out.data(), 1, (size_t)sz, f);
    std::fclose(f);
    return rd == (size_t)sz;
}

struct ByteWriter {
    std::vector<uint8_t> buf;
    template <typename T>
    void pod(const T& v) {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
        buf.insert(buf.end(), p, p + sizeof(T));
    }
    void str(const std::string& s) {
        uint16_t n = (uint16_t)std::min<size_t>(s.size(), 512);
        pod(n);
        buf.insert(buf.end(), s.data(), s.data() + n);
    }
    void stack(const ItemStack& st) {
        pod(st.id);
        pod(st.count);
        pod(st.damage);
    }
};

struct ByteReader {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;
    bool ok = true;

    template <typename T>
    T pod() {
        T v{};
        if (pos + sizeof(T) > size) { ok = false; return v; }
        std::memcpy(&v, data + pos, sizeof(T));
        pos += sizeof(T);
        return v;
    }
    std::string str() {
        uint16_t n = pod<uint16_t>();
        if (!ok || pos + n > size) { ok = false; return {}; }
        std::string s(reinterpret_cast<const char*>(data + pos), n);
        pos += n;
        return s;
    }
    ItemStack stack() {
        ItemStack s;
        s.id = pod<ItemId>();
        s.count = pod<uint8_t>();
        s.damage = pod<uint16_t>();
        return s;
    }
};

}  // namespace

void WorldSave::encodeRLE(const BlockId* blocks, size_t len, std::vector<uint8_t>& out) {
    out.clear();
    size_t i = 0;
    while (i < len) {
        BlockId b = blocks[i];
        uint16_t run = 1;
        while (i + run < len && blocks[i + run] == b && run < 65535) run++;
        out.push_back((uint8_t)b);
        out.push_back((uint8_t)(run & 0xFF));
        out.push_back((uint8_t)((run >> 8) & 0xFF));
        i += run;
    }
}

bool WorldSave::decodeRLE(const uint8_t* data, size_t dataLen, std::vector<BlockId>& out, size_t expectedLen) {
    if (dataLen % 3 != 0) return false;
    out.clear();
    out.reserve(expectedLen);
    for (size_t i = 0; i < dataLen; i += 3) {
        BlockId b = (BlockId)data[i];
        uint16_t run = (uint16_t)data[i + 1] | ((uint16_t)data[i + 2] << 8);
        if (run == 0 || out.size() + run > expectedLen) return false;
        out.insert(out.end(), run, b);
    }
    return out.size() == expectedLen;
}

bool WorldSave::saveWorld(const std::string& storageRoot,
                          const std::string& worldId,
                          const std::string& worldName,
                          World& world,
                          const Player& player,
                          const FurnaceState& furnace) {
    if (worldId.empty()) return false;
    world.flushActiveModifiedToSaved();

    ByteWriter payload;
    payload.str(worldName);
    payload.pod<uint64_t>(world.seed());
    payload.pod<uint8_t>((uint8_t)player.mode);
    payload.pod<int32_t>(world.dayCount());
    payload.pod<float>(world.timeOfDay());

    // Player state
    payload.pod<float>(player.pos.x);
    payload.pod<float>(player.pos.y);
    payload.pod<float>(player.pos.z);
    payload.pod<float>(player.spawnPos.x);
    payload.pod<float>(player.spawnPos.y);
    payload.pod<float>(player.spawnPos.z);
    payload.pod<float>(player.camera.yaw);
    payload.pod<float>(player.camera.pitch);
    payload.pod<float>(player.health);
    payload.pod<float>(player.hunger);
    payload.pod<float>(player.saturation);
    payload.pod<uint8_t>(player.flying ? 1 : 0);
    payload.pod<int32_t>(player.inventory.selectedHotbar());

    // Inventory
    for (int i = 0; i < Inventory::kTotalSlots; i++) {
        payload.stack(player.inventory.slot(i));
    }

    // Furnace
    payload.stack(furnace.input);
    payload.stack(furnace.fuel);
    payload.stack(furnace.output);
    payload.pod<float>(furnace.burnRemaining);
    payload.pod<float>(furnace.burnMax);
    payload.pod<float>(furnace.cookProgress);

    // Modified chunks (RLE compressed)
    const auto& modMap = world.savedModifiedChunks();
    payload.pod<uint32_t>((uint32_t)modMap.size());
    std::vector<uint8_t> rle;
    for (const auto& kv : modMap) {
        if (kv.second.size() != CHUNK_VOLUME) continue;
        payload.pod<int32_t>(kv.first.cx);
        payload.pod<int32_t>(kv.first.cz);
        encodeRLE(kv.second.data(), CHUNK_VOLUME, rle);
        payload.pod<uint32_t>((uint32_t)rle.size());
        payload.buf.insert(payload.buf.end(), rle.begin(), rle.end());
    }

    uint64_t checksum = fnv1a64(payload.buf.data(), payload.buf.size());
    ByteWriter fileBuf;
    fileBuf.pod<uint32_t>(kWorldMagic);
    fileBuf.pod<uint32_t>(kWorldVersion);
    fileBuf.pod<uint64_t>(checksum);
    fileBuf.pod<uint32_t>((uint32_t)payload.buf.size());
    fileBuf.buf.insert(fileBuf.buf.end(), payload.buf.begin(), payload.buf.end());

    std::string path = worldsDir(storageRoot) + "/" + worldId + ".fworld";
    return atomicWriteFile(path, fileBuf.buf);
}

bool WorldSave::loadWorld(const std::string& storageRoot,
                          const std::string& worldId,
                          std::string& outWorldName,
                          World& world,
                          Player& player,
                          FurnaceState& furnace) {
    std::string path = worldsDir(storageRoot) + "/" + worldId + ".fworld";
    std::vector<uint8_t> raw;
    if (!readAllBytes(path, raw) || raw.size() < 20) return false;

    ByteReader hdr{raw.data(), raw.size(), 0, true};
    uint32_t magic = hdr.pod<uint32_t>();
    uint32_t ver   = hdr.pod<uint32_t>();
    uint64_t csum  = hdr.pod<uint64_t>();
    uint32_t plen  = hdr.pod<uint32_t>();
    if (!hdr.ok || magic != kWorldMagic || ver != kWorldVersion || hdr.pos + plen != raw.size()) {
        FLOGE("WorldSave header mismatch: %s", path.c_str());
        return false;
    }
    if (fnv1a64(raw.data() + hdr.pos, plen) != csum) {
        FLOGE("WorldSave checksum failed: %s", path.c_str());
        return false;
    }

    ByteReader rd{raw.data() + hdr.pos, plen, 0, true};
    outWorldName = rd.str();
    uint64_t seed = rd.pod<uint64_t>();
    GameMode gm = (rd.pod<uint8_t>() == 1) ? GameMode::Creative : GameMode::Survival;
    int32_t dayCnt = rd.pod<int32_t>();
    float tod = rd.pod<float>();

    Vec3 pos, spawn;
    pos.x = rd.pod<float>(); pos.y = rd.pod<float>(); pos.z = rd.pod<float>();
    spawn.x = rd.pod<float>(); spawn.y = rd.pod<float>(); spawn.z = rd.pod<float>();
    float yaw = rd.pod<float>();
    float pitch = rd.pod<float>();
    float hp = rd.pod<float>();
    float hng = rd.pod<float>();
    float sat = rd.pod<float>();
    bool fly = rd.pod<uint8_t>() != 0;
    int32_t hotbar = rd.pod<int32_t>();

    if (!rd.ok) return false;

    world.reset(seed);
    world.setDayCount(std::max(1, (int)dayCnt));
    world.setTimeOfDay(tod);

    player.resetForNewWorld(spawn, gm);
    player.pos = pos;
    player.camera.yaw = yaw;
    player.camera.pitch = pitch;
    player.camera.position = pos + Vec3(0.f, Player::kStandEye, 0.f);
    player.health = clampf(hp, 1.f, 20.f);
    player.hunger = clampf(hng, 0.f, 20.f);
    player.saturation = clampf(sat, 0.f, 20.f);
    player.flying = (gm == GameMode::Creative) && fly;
    player.inventory.clear();
    for (int i = 0; i < Inventory::kTotalSlots; i++) {
        player.inventory.slot(i) = rd.stack();
    }
    player.inventory.selectHotbar(std::clamp((int)hotbar, 0, Inventory::kHotbarSlots - 1));

    furnace.input = rd.stack();
    furnace.fuel = rd.stack();
    furnace.output = rd.stack();
    furnace.burnRemaining = rd.pod<float>();
    furnace.burnMax = std::max(1.f, rd.pod<float>());
    furnace.cookProgress = rd.pod<float>();

    uint32_t modCount = rd.pod<uint32_t>();
    std::vector<BlockId> blocks;
    for (uint32_t i = 0; i < modCount && rd.ok; i++) {
        int32_t cx = rd.pod<int32_t>();
        int32_t cz = rd.pod<int32_t>();
        uint32_t rleLen = rd.pod<uint32_t>();
        if (!rd.ok || rd.pos + rleLen > rd.size) { rd.ok = false; break; }
        if (decodeRLE(rd.data + rd.pos, rleLen, blocks, CHUNK_VOLUME)) {
            world.injectSavedChunkBlocks(cx, cz, blocks);
        }
        rd.pos += rleLen;
    }
    return rd.ok;
}

std::vector<WorldSummary> WorldSave::listWorlds(const std::string& storageRoot) {
    std::vector<WorldSummary> out;
    std::string dir = worldsDir(storageRoot);
    DIR* dp = opendir(dir.c_str());
    if (!dp) return out;
    struct dirent* ent = nullptr;
    while ((ent = readdir(dp)) != nullptr) {
        std::string fn = ent->d_name;
        const std::string ext = ".fworld";
        if (fn.size() <= ext.size() || fn.substr(fn.size() - ext.size()) != ext) continue;

        std::vector<uint8_t> raw;
        if (!readAllBytes(dir + "/" + fn, raw) || raw.size() < 24) continue;
        ByteReader hdr{raw.data(), raw.size(), 0, true};
        uint32_t magic = hdr.pod<uint32_t>();
        uint32_t ver   = hdr.pod<uint32_t>();
        uint64_t csum  = hdr.pod<uint64_t>();
        uint32_t plen  = hdr.pod<uint32_t>();
        if (!hdr.ok || magic != kWorldMagic || ver != kWorldVersion || hdr.pos + plen != raw.size()) continue;
        if (fnv1a64(raw.data() + hdr.pos, plen) != csum) continue;

        ByteReader rd{raw.data() + hdr.pos, plen, 0, true};
        WorldSummary ws;
        ws.id = fn.substr(0, fn.size() - ext.size());
        ws.name = rd.str();
        ws.seed = rd.pod<uint64_t>();
        ws.mode = (rd.pod<uint8_t>() == 1) ? GameMode::Creative : GameMode::Survival;
        ws.dayCount = (int)rd.pod<int32_t>();
        if (rd.ok) out.push_back(ws);
    }
    closedir(dp);
    std::sort(out.begin(), out.end(), [](const WorldSummary& a, const WorldSummary& b) {
        return a.id < b.id;
    });
    return out;
}

bool WorldSave::deleteWorld(const std::string& storageRoot, const std::string& worldId) {
    if (worldId.empty()) return false;
    std::string path = worldsDir(storageRoot) + "/" + worldId + ".fworld";
    return std::remove(path.c_str()) == 0;
}

std::string WorldSave::makeUniqueWorldId(const std::string& storageRoot) {
    auto existing = listWorlds(storageRoot);
    for (int idx = 1; idx < 10000; idx++) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "world_%02d", idx);
        bool used = false;
        for (const auto& w : existing) if (w.id == buf) { used = true; break; }
        if (!used) return buf;
    }
    return "world_custom";
}

bool WorldSave::saveSettings(const std::string& storageRoot, const GameSettings& s) {
    ensureDir(storageRoot);
    ByteWriter w;
    w.pod<uint32_t>(kSettingsMagic);
    w.pod<uint32_t>(1u);
    w.pod<int32_t>(s.renderDistance);
    w.pod<float>(s.sensitivity);
    w.pod<float>(s.masterVolume);
    w.pod<float>(s.uiScale);
    w.pod<uint8_t>(s.showStats ? 1 : 0);
    w.pod<uint8_t>(s.tapWorldActions ? 1 : 0);
    w.pod<float>(s.controls.joyNormX);
    w.pod<float>(s.controls.joyNormY);
    w.pod<float>(s.controls.actionNormX);
    w.pod<float>(s.controls.actionNormY);
    w.pod<float>(s.controls.mineNormX);
    w.pod<float>(s.controls.mineNormY);
    w.pod<float>(s.controls.buttonScale);
    return atomicWriteFile(storageRoot + "/settings.cfg", w.buf);
}

bool WorldSave::loadSettings(const std::string& storageRoot, GameSettings& s) {
    std::vector<uint8_t> raw;
    if (!readAllBytes(storageRoot + "/settings.cfg", raw)) return false;
    ByteReader r{raw.data(), raw.size(), 0, true};
    if (r.pod<uint32_t>() != kSettingsMagic || r.pod<uint32_t>() != 1u) return false;
    s.renderDistance = std::clamp((int)r.pod<int32_t>(), 3, 8);
    s.sensitivity    = clampf(r.pod<float>(), 0.35f, 2.4f);
    s.masterVolume   = clampf(r.pod<float>(), 0.0f, 1.0f);
    s.uiScale        = clampf(r.pod<float>(), 0.80f, 1.25f);
    s.showStats      = r.pod<uint8_t>() != 0;
    s.tapWorldActions= r.pod<uint8_t>() != 0;
    s.controls.joyNormX    = clampf(r.pod<float>(), 0.07f, 0.45f);
    s.controls.joyNormY    = clampf(r.pod<float>(), 0.35f, 0.90f);
    s.controls.actionNormX = clampf(r.pod<float>(), 0.55f, 0.95f);
    s.controls.actionNormY = clampf(r.pod<float>(), 0.30f, 0.90f);
    s.controls.mineNormX   = clampf(r.pod<float>(), 0.50f, 0.94f);
    s.controls.mineNormY   = clampf(r.pod<float>(), 0.35f, 0.92f);
    s.controls.buttonScale = clampf(r.pod<float>(), 0.75f, 1.35f);
    return r.ok;
}

}  // namespace forge
