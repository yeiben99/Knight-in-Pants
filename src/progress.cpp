#define NOMINMAX
#include <windows.h>
#include "game.h"
#include <cstdio>
#include <string>

namespace {
int limits[4] = {1, 1, 1, 1};
std::wstring paths[4];

int readLimit(const std::wstring &path) {
    FILE *f = _wfopen(path.c_str(), L"rb");
    if (!f)
        return 1;
    U value = 0;
    bool valid = fread(&value, sizeof(value), 1, f) == 1 && fgetc(f) == EOF;
    fclose(f);
    return valid && value >= 1 && value <= 6 ? int(value) : 1;
}

bool replaceLimit(const std::wstring &path, U value) {
    const auto temp = path + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    FILE *f = _wfopen(temp.c_str(), L"wb");
    if (!f)
        return false;
    bool ok = fwrite(&value, sizeof(value), 1, f) == 1;
    if (fclose(f) == 0 && ok &&
        MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(temp.c_str());
    return false;
}
} // namespace

// Each original app owns one 32-bit stage maximum shared by both heroes.
void loadProgress(const wchar_t *directory) {
    for (int i = 0; i < 4; ++i) {
        paths[i] = std::wstring(directory) + (test ? L"\\test-" : L"\\") +
                   (i % 2 == 0 ? L"GoldKnightsI" : L"GoldKnightsII") + (i >= 2 ? L"-extras.sav" : L".sav");
        limits[i] = readLimit(paths[i]);
    }
    readBoards();
}

int stageLimit() {
    return limits[profile()];
}

bool resetStageLimit() {
    const int index = profile();
    if (paths[index].empty() || !replaceLimit(paths[index], 1))
        return false;
    limits[index] = 1;
    return true;
}

void storeStageLimit(U value) {
    if (replaying)
        return;
    const int index = profile();
    if (value <= U(limits[index]) || value > 6)
        return;
    limits[index] = int(value);
    const auto &path = paths[index];
    if (path.empty() || readLimit(path) >= int(value) || replaceLimit(path, value))
        return;
    if (test)
        fail(0x132);
    MessageBoxW(nullptr,
                L"No se pudo guardar la fase desbloqueada. Comprueba los permisos de la carpeta del juego.",
                L"Gold Knights I + II", MB_ICONWARNING);
}

#include <vector>
#include <array>
#include <utility>
int mode = 0, extraRow = 0, itemRow = 0, helpPage = 0, replaySlot = 0, feedback = 0;
U upgrades = 0;
bool replaying = false;
bool rankByTime = false;
bool localExtras() {
    return mode || upgrades;
}
int profile() {
    return (firstGame ? 0 : 1) + (localExtras() ? 2 : 0);
}

namespace {
using Scores = std::array<U, 20>;
Scores boards[4]{};
bool dirty[4]{};
std::wstring rankPath(int i) {
    return paths[i] + L".records";
}
bool writeFile(const std::wstring &name, const void *data, size_t bytes) {
    auto tmp = name + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    FILE *f = _wfopen(tmp.c_str(), L"wb");
    if (!f)
        return false;
    bool ok = fwrite(data, 1, bytes, f) == bytes;
    if (fclose(f) == 0 && ok &&
        MoveFileExW(tmp.c_str(), name.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(tmp.c_str());
    return false;
}
int indexOf(U offset) {
    if (offset >= 0x10a && offset < 0x132 && (offset - 0x10a) % 4 == 0)
        return (offset - 0x10a) / 4;
    if (offset >= 5 && offset < 45 && (offset - 5) % 4 == 0)
        return 10 + (offset - 5) / 4;
    return -1;
}
} // namespace
void readBoards() {
    for (int i = 0; i < 4; i++) {
        Scores tmp{};
        FILE *f = _wfopen(rankPath(i).c_str(), L"rb");
        if (f) {
            if (fread(&tmp, sizeof(tmp), 1, f) != 1 || fgetc(f) != EOF)
                tmp = {};
            fclose(f);
        }
        // The earlier GK I port left all five time slots at zero. 1.00.08
        // seeds them with 9999 (0x3afa2) so a shorter run can be inserted.
        if (i % 2 == 0)
            for (int j = 10; j < 15; ++j)
                if (!tmp[j])
                    tmp[j] = 9999;
        boards[i] = tmp;
    }
}
U scratch(U offset) {
    if (offset == 0x132)
        return stageLimit();
    int idx = indexOf(offset);
    return idx < 0 ? 0 : boards[profile()][idx];
}
void writeScratch(U offset, U value) {
    if (replaying)
        return;
    if (offset == 0x132) {
        storeStageLimit(value);
        return;
    }
    int idx = indexOf(offset), i = profile();
    if (idx < 0 || boards[i][idx] == value)
        return;
    boards[i][idx] = value;
    dirty[i] = true;
}
void saveRanks() {
    int i = profile();
    if (!dirty[i] || paths[i].empty() || replaying)
        return;
    if (writeFile(rankPath(i), &boards[i], sizeof(Scores)))
        dirty[i] = false;
    else
        feedback = -1;
}
void loadRanks() {
    for (U i = 0; i < 10; i++) {
        M(game + (firstGame ? 0xc4 : 0x14c) + 4 * i) = scratch(0x10a + 4 * i);
        M(game + (firstGame ? 0x9c : 0x124) + 4 * i) = scratch(5 + 4 * i);
    }
}
namespace {
// PC replay format: starting choices followed by one input mask per 18 Hz tick.
struct Header {
    U magic, stage, hero, mode, items, selected, count;
};
constexpr U legacy = 0x31524b47, signature = 0x32524b47, maxFrames = 18 * 60 * 60 * 6;
Header recording{};
std::vector<unsigned short> masks;
U replayCursor = 0, oldItems = 0;
int oldMode = 0, oldStage = 0, oldHero = 0;
FILETIME recordedAt{};
std::wstring fileFor(int slot) {
    if (slot < 0 || slot >= replaySlots || paths[1].empty())
        return {};
    return paths[1] + L".replay" + std::to_wstring(slot + 1);
}
bool readHeader(FILE *f, Header &h, FILETIME &date) {
    if (fread(&h, sizeof(h), 1, f) != 1)
        return false;
    if (h.magic == signature) {
        SYSTEMTIME check{};
        if (fread(&date, sizeof date, 1, f) != 1 || !FileTimeToSystemTime(&date, &check))
            return false;
    } else if (h.magic != legacy)
        return false;
    return h.count && h.count <= maxFrames &&
           h.stage < 6 && h.hero < 2 && h.mode < 4 && h.items < 256 && h.selected < 2;
}
} // namespace
bool replayExists(int slot) {
    return GetFileAttributesW(fileFor(slot).c_str()) != INVALID_FILE_ATTRIBUTES;
}
bool replayInfo(int slot, ReplayInfo &info) {
    const auto path = fileFor(slot);
    WIN32_FILE_ATTRIBUTE_DATA attrs{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attrs))
        return false;
    FILE *f = _wfopen(path.c_str(), L"rb");
    if (!f)
        return false;
    Header h{};
    FILETIME date = attrs.ftLastWriteTime;
    const bool valid = readHeader(f, h, date) && !attrs.nFileSizeHigh &&
                       attrs.nFileSizeLow == ftell(f) + h.count * 2;
    fclose(f);
    if (!valid)
        return false;
    info = {int(h.stage), int(h.hero), int(h.mode), {}};
    SYSTEMTIME utc{}, local{};
    if (FileTimeToSystemTime(&date, &utc) &&
        SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local))
        snprintf(info.date, sizeof info.date, "%04d-%02d-%02d %02d:%02d:%02d", local.wYear,
                 local.wMonth, local.wDay, local.wHour, local.wMinute, local.wSecond);
    return true;
}
bool deleteReplay(int slot) {
    const auto path = fileFor(slot);
    return !firstGame && !replaying && !path.empty() && DeleteFileW(path.c_str());
}
void recordStart(int stage, int hero, bool selected) {
    if (firstGame || replaying)
        return;
    GetSystemTimeAsFileTime(&recordedAt);
    recording = {signature, U(stage), U(hero), U(mode), upgrades, U(selected), 0};
    masks.clear();
}
bool replayDone() {
    return replaying && replayCursor >= masks.size();
}
void recordTick(bool &skip) {
    if (firstGame)
        return;
    const int input[] = {VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, 'X', 'Z', 'C'};
    if (replaying) {
        if (replayDone())
            return;
        auto mask = masks[replayCursor++];
        for (int i = 0; i < 7; i++)
            keys[input[i]] = mask & (1 << i);
        skip = mask & 128;
        if (state() == 2 && (upgrades & 128) && mode != 3)
            M(play + 0x3c) = (mask & 2048) ? -1 : (mask & 4096) ? 1 : 0;
        B(game + 0xb0) = (mask >> 10) & 1;
        views.decision = (mask >> 8) & 3;
    } else if (masks.size() < maxFrames) {
        unsigned short mask = (skip ? 128 : 0) | (views.decision << 8) | ((B(game + 0xb0) & 1) << 10);
        for (int i = 0; i < 7; i++)
            if (keys[input[i]])
                mask |= 1 << i;
        if (state() == 2 && (upgrades & 128) && mode != 3) {
            if (M(play + 0x3c) == U(-1))
                mask |= 2048;
            if (M(play + 0x3c) == 1)
                mask |= 4096;
        }
        masks.push_back(mask);
    }
}
bool saveReplay(int slot) {
    if (firstGame || replaying || masks.empty() || fileFor(slot).empty())
        return false;
    recording.count = U(masks.size());
    constexpr size_t offset = sizeof(Header) + sizeof recordedAt;
    std::vector<unsigned char> data(offset + masks.size() * 2);
    memcpy(data.data(), &recording, sizeof(Header));
    memcpy(data.data() + sizeof(Header), &recordedAt, sizeof recordedAt);
    memcpy(data.data() + offset, masks.data(), masks.size() * 2);
    return writeFile(fileFor(slot), data.data(), data.size());
}
bool loadReplay(int slot, int &stage, int &hero) {
    if (firstGame || replaying)
        return false;
    FILE *f = _wfopen(fileFor(slot).c_str(), L"rb");
    if (!f)
        return false;
    Header h{};
    FILETIME date{};
    bool good = readHeader(f, h, date);
    std::vector<unsigned short> tmp(good ? h.count : 0);
    good = good && fread(tmp.data(), 2, h.count, f) == h.count && fgetc(f) == EOF;
    fclose(f);
    if (!good)
        return false;
    masks.swap(tmp);
    replayCursor = 0;
    oldStage = stage;
    oldHero = hero;
    oldMode = mode;
    oldItems = upgrades;
    mode = h.mode;
    upgrades = h.items;
    stage = h.stage;
    hero = h.hero;
    replaying = true;
    start(stage, hero, h.selected != 0);
    return true;
}
void stopReplay(int &stage, int &hero) {
    if (!replaying)
        return;
    stage = oldStage;
    hero = oldHero;
    mode = oldMode;
    upgrades = oldItems;
    replaying = false;
    masks.clear();
}
