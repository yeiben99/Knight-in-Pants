#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_STDIO
#define MINIMP3_IMPLEMENTATION
#include "../vendor/minimp3/minimp3_ex.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mmsystem.h>
#include <vector>
#include <map>
#include <string>
#include "game.h"

namespace {
struct Clip {
    WAVEFORMATEX format{};
    std::vector<char> pcm;

    bool loadAlbumTrack(const std::string &path) {
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        const auto size = in.tellg();
        if (size <= 0 || size > 8 * 1024 * 1024)
            return false;
        std::vector<uint8_t> bytes(static_cast<size_t>(size));
        if (!in.seekg(0).read(reinterpret_cast<char *>(bytes.data()), size))
            return false;
        mp3dec_t decoder{};
        mp3dec_file_info_t track{};
        int result = mp3dec_load_buf(&decoder, bytes.data(), bytes.size(), &track, nullptr, nullptr);
        bool ok = !result && track.buffer && track.channels == 2 && track.hz == 48000 &&
                  track.samples && track.samples <= 16 * 1024 * 1024 && !(track.samples % 2);
        if (ok) {
            format = {WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
            pcm.resize(track.samples * sizeof(short));
            std::memcpy(pcm.data(), track.buffer, pcm.size());
        }
        std::free(track.buffer);
        return ok;
    }

    bool load(const char *path, DWORD maxBytes = 4 * 1024 * 1024) {
        if (!pcm.empty())
            return true;
        // All packaged tracks have 16-byte PCM fmt chunks. The original effects
        // contain metadata *after* data, so use the declared sample length.
        std::ifstream in(path, std::ios::binary);
        char hdr[44];
        if (!in.read(hdr, sizeof hdr) || std::memcmp(hdr, "RIFF", 4) || std::memcmp(hdr + 8, "WAVEfmt ", 8) ||
            std::memcmp(hdr + 36, "data", 4))
            return false;
        DWORD bytes;
        std::memcpy(&format, hdr + 20, 16);
        std::memcpy(&bytes, hdr + 40, 4);
        if (format.wFormatTag != WAVE_FORMAT_PCM || format.wBitsPerSample != 16 ||
            (format.nChannels != 1 && format.nChannels != 2) || !bytes || bytes > maxBytes ||
            bytes % (2 * format.nChannels))
            return false;
        pcm.resize(bytes);
        if (!in.read(pcm.data(), bytes))
            pcm.clear();
        return !pcm.empty();
    }
};

// Original volume scale (0x6aa4 and 0x6adc). Scale the submitted PCM,
// leaving the Windows mixer and shared source buffers untouched.
short scaledSample(short value, int level, int percent = 100) {
    return short(int(value) * (level * 3) * percent / 1000);
}
int musicLevel = 2, effectLevel = 2;
struct Voice {
    HWAVEOUT device{};
    WAVEHDR buffer{};
    WORD channels{};
    DWORD rate{};
    std::vector<short> samples;

    void stop() {
        if (!device || !(buffer.dwFlags & WHDR_PREPARED))
            return;
        if (!(buffer.dwFlags & WHDR_DONE))
            waveOutReset(device);
        waveOutUnprepareHeader(device, &buffer, sizeof buffer);
        buffer = {};
    }
    void close() {
        stop();
        if (device)
            waveOutClose(device);
        device = nullptr;
    }
    bool play(Clip &clip, bool loop, int level, int percent = 100) {
        stop();
        if (!level)
            return true;
        // Music and effects have separate voices and fixed sample rates.
        if (device && (channels != clip.format.nChannels || rate != clip.format.nSamplesPerSec))
            close();
        channels = clip.format.nChannels;
        rate = clip.format.nSamplesPerSec;
        if (!device && waveOutOpen(&device, WAVE_MAPPER, &clip.format, 0, 0, CALLBACK_NULL))
            return false;
        samples.resize(clip.pcm.size() / 2);
        for (size_t i = 0; i < samples.size(); ++i) {
            short value;
            std::memcpy(&value, clip.pcm.data() + 2 * i, 2);
            samples[i] = scaledSample(value, level, percent);
        }
        buffer.lpData = reinterpret_cast<char *>(samples.data());
        buffer.dwBufferLength = static_cast<DWORD>(clip.pcm.size());
        if (loop) {
            buffer.dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP;
            buffer.dwLoops = 0xffffffffu;
        }
        if (waveOutPrepareHeader(device, &buffer, sizeof buffer))
            return false;
        if (waveOutWrite(device, &buffer, sizeof buffer)) {
            stop();
            return false;
        }
        return true;
    }
};

Clip effects[25], song;
Voice voices[8], bgm, selection;
unsigned nextVoice;
std::string currentSong;
Soundtrack album = Soundtrack::Original;
bool silent;
std::map<std::string, Clip> effects1;
bool intro1 = false, loopSong = true;

std::string alternateName(const std::string &base) {
    // Both alternate soundtracks share four themes and use I's 06f for II's m03.
    static const std::map<std::string, std::string> shared = {{"makai2_m02", "makai_02_16bit_44k"},
                                                              {"makai2_m03", "makai_06f_16bit_44k"},
                                                              {"makai2_m11", "makai_11_16bit_44k"},
                                                              {"makai2_m12", "makai_12_16bit_44k"},
                                                              {"makai2_m13", "makai_13_16bit_44k"}};
    auto it = shared.find(base);
    return it == shared.end() ? base : it->second;
}

void reloadSong() {
    bgm.stop();
    song.pcm.clear();
    if (currentSong.empty())
        return;
    std::string path;
    if (album != Soundtrack::Original) {
        const char *folder = album == Soundtrack::BigBand ? "bigband/" : "remastered/";
        const auto stem = folder + alternateName(currentSong);
        path = stem + ".wav";
        if (!song.load(path.c_str(), 32 * 1024 * 1024)) {
            path = stem + ".mp3";
            song.loadAlbumTrack(path);
        }
    }
    if (song.pcm.empty()) {
        path = (currentSong.rfind("makai2_", 0) == 0 ? "data/" : "data1/") + currentSong + ".wav";
        if (!song.load(path.c_str()))
            return;
    }
    if (test)
        std::fprintf(stderr, "ost %s %s %lu %u %zu\n", currentSong.c_str(), path.c_str(),
                     song.format.nSamplesPerSec, song.format.nChannels, song.pcm.size());
    if (test)
        std::fprintf(stderr, "playback %s loop=%d\n", currentSong.c_str(), loopSong);
    if (!silent && !test)
        bgm.play(song, loopSong, musicLevel);
}
} // namespace

void setGameVolume(int music, int effectsLevel) {
    if (effectsLevel != effectLevel) {
        effectLevel = effectsLevel;
        selection.stop();
        for (auto &voice : voices)
            voice.stop();
    }
    if (music == musicLevel)
        return;
    musicLevel = music;
    bgm.stop();
    if (!silent && !song.pcm.empty())
        bgm.play(song, loopSong, musicLevel);
}
bool testGameVolume() {
    for (int i = 0; i < 4; i++) {
        if (scaledSample(30000, i) != 9000 * i || scaledSample(-30000, i) != -9000 * i ||
            scaledSample(30000, i, 35) != 3150 * i || scaledSample(-30000, i, 35) != -3150 * i)
            return false;
    }
    return musicLevel == activeOptions().music && effectLevel == activeOptions().effects;
}

Soundtrack soundtrack() {
    return album;
}
bool albumInstalled(Soundtrack selected) {
    if (selected == Soundtrack::Original || test)
        return true;
    const std::string stem = selected == Soundtrack::BigBand ? "bigband/makai_01_16bit_44k" : "remastered/makai_01_16bit_44k";
    return GetFileAttributesA((stem + ".wav").c_str()) != INVALID_FILE_ATTRIBUTES ||
           GetFileAttributesA((stem + ".mp3").c_str()) != INVALID_FILE_ATTRIBUTES;
}
void setSoundtrack(Soundtrack selected) {
    if (!albumInstalled(selected))
        selected = Soundtrack::Original;
    if (album == selected)
        return;
    album = selected;
    reloadSong();
}

void music(int id, bool loop) {
    char name[64]{};
    if (id == 100)
        std::strcpy(name, hasGame(false) ? "makai2_open3b" : "makai_01_16bit_44k");
    else if (id == 101)
        std::strcpy(name, "makai2_demo3d");
    else if (id)
        std::snprintf(name, sizeof name, "makai2_m%02d", id);
    if (currentSong == name && loopSong == loop && loop)
        return;
    intro1 = false;
    loopSong = loop;
    currentSong = name;
    reloadSong();
}

static std::string menuEffect(int id) {
    if (!hasGame(false))
        return "data1/SE" + std::to_string(id) + ".wav";
    return "data/makai02_s" + std::to_string(id) + ".wav";
}

bool testSelectorAudio() {
    Clip move, confirm;
    return !song.pcm.empty() && move.load(menuEffect(13).c_str()) && confirm.load(menuEffect(14).c_str());
}

static void playEffect(int id, bool menu, int level) {
    // One-based indices into the original 13-byte filename table at 0xce4d9.
    static const char *names[] = {"01", "02",  "03", "04", "05",  "06", "07", "08", "09",
                                  "10", "11a", "12", "13", "14",  "15", "16", "17", "18",
                                  "19", "23",  "24", "25", "11b", "26", "27"};
    if (silent || !level || id < 1 || id > 25)
        return;
    char name[64];
    std::snprintf(name, sizeof name, "data/makai02_s%s.wav", names[id - 1]);
    Clip &clip = effects[id - 1];
    if (!clip.load(menu ? menuEffect(id).c_str() : name))
        return;
    // A single, quieter menu voice prevents the long tails from stacking.
    if (menu)
        selection.play(clip, false, level, 35);
    else
        voices[nextVoice++ % 8].play(clip, false, level);
}

void selectionSound(bool confirm) {
    // Separate from the collection voice's file cache, even when both games are installed.
    static Clip menuClips[2][2];
    auto &clip = menuClips[firstGame][confirm];
    const char *path = firstGame ? (confirm ? "data1/SE14.wav" : "data1/SE11_b.wav")
                                 : (confirm ? "data/makai02_s14.wav" : "data/makai02_s11a.wav");
    if (!effectLevel || !clip.load(path))
        return;
    if (test)
        std::fprintf(stderr, "menu cue %s\n", path);
    else
        selection.play(clip, false, effectLevel, 35);
}

void gameSelectorSound(bool confirm) {
    // Use one level for both covers without changing either game's settings.
    const int level = builtGames == 3 ? (std::min)(gameOptions[0].effects, gameOptions[1].effects) : effectLevel;
    playEffect(confirm ? 14 : 13, true, level);
}

void sound(int id) {
    playEffect(id, false, effectLevel);
}

void mute(bool muted) {
    if (muted == silent)
        return;
    silent = muted;
    if (silent) {
        selection.stop();
        for (auto &v : voices)
            v.stop();
        if (bgm.device)
            waveOutPause(bgm.device);
    } else {
        if (bgm.device)
            waveOutRestart(bgm.device);
        if (!song.pcm.empty() && !(bgm.buffer.dwFlags & WHDR_PREPARED))
            bgm.play(song, loopSong, musicLevel);
    }
}

void shutdownAudio() {
    bgm.close();
    selection.close();
    for (auto &v : voices)
        v.close();
    currentSong.clear();
    intro1 = false;
    song.pcm.clear();
    silent = false;
}

void firstSound(const char *base) {
    if (silent || !effectLevel || !base || !*base)
        return;
    auto &clip = effects1[base];
    if (clip.load(("data1/" + std::string(base) + ".wav").c_str()))
        voices[nextVoice++ % 8].play(clip, false, effectLevel);
}
void firstMusic(const char *base, bool loop) {
    currentSong = base ? base : "";
    intro1 = loop && currentSong == "makai_03a_16bit_44k";
    loopSong = loop && !intro1;
    reloadSong();
}
void updateAudio() {
    if (intro1 && !silent && (bgm.buffer.dwFlags & WHDR_DONE))
        firstMusic("Loop_makai_03b_16bit_44k");
}
