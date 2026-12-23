#pragma once
#include "core.h"
#include "available.h"
constexpr bool hasGame(bool first) { return (builtGames & (first ? 1 : 2)) != 0; }
#include "controllers.h"
#include <array>
extern bool firstGame;
extern bool keys[256], test;
extern U play, frame;
int stageLimit();
void loadProgress(const wchar_t *directory);
void storeStageLimit(U value);
bool resetStageLimit();
bool testStageClear();
void testImpact(int kind);
void testClearMatrix();
int testSpriteEdges();
void start(int stage, int hero, bool fromSelection = false);
void startTitle(bool opening);
bool tickTitle(bool skip);
bool titleLoaded();
void clearGameTextures();
U state();
U stageNumber();
U lives();
U tick(bool skipMap = false);
enum class Screen {
    Title,
    Settings,
    Story,
    Select,
    Game,
    Paused,
    ConfirmExit,
    Over,
    Clear,
    Map,
    End,
    ConfirmNew,
    Extras,
    Records,
    Help,
    Custom,
    Services,
    Logo,
    Opening,
    OriginalTitle,
    Overlay,
    Replays,
    ConfirmDelete,
    GameOptions,
    PadLayout,
    ConfirmRetry,
    TitleMenu,
    Bindings
};
// Use the same ordered actions for input, layout and direct shortcuts.
enum class Action { Play, Story, Extras, Options, Settings, Resume, Retry, Help, Upgrades, SaveReplay, Exit };
struct ActionList {
    std::array<Action, 8> items{};
    int count = 0;
    void add(Action a) { items[count++] = a; }
};
ActionList menuActions(Screen screen);
extern int pauseRow, titleRow;
// Mouse regions use the menu's 640 x 360 coordinates. The renderer registers
// only visible actions, including the actual positions of localized captions.
enum class Hit { Key, Game, Row, Tab, Hero, Stage, Upgrade, Confirm, Continue, Pad, Layout, Binding };
void region(int x, int y, int w, int h, Hit type, int id = 0, int key = 0);
inline void hotspot(int x, int y, int w, int h, int key) { region(x, y, w, h, Hit::Key, 0, key); }
inline bool pcOptionsOn(Screen page) {
    return page == Screen::Title || page == Screen::TitleMenu || page == Screen::Select || page == Screen::Paused;
}
unsigned touchMask();
struct GameOptions {
    int music = 2, effects = 2;
    bool vibration = true;
};
extern GameOptions gameOptions[2];
inline GameOptions &activeOptions() {
    return gameOptions[firstGame ? 0 : 1];
}
struct PadPosition {
    int x, y;
};
using PadLayout = std::array<PadPosition, 5>;
constexpr PadLayout defaultPad = {{{336, 252}, {412, 252}, {412, 175}, {422, 60}, {38, 206}}};
// Gold Knights I 1.00.08, reset routine 0x3b410.
constexpr PadLayout defaultPadI = {{{302, 226}, {388, 226}, {388, 142}, {412, 51}, {48, 218}}};
constexpr int padSize[] = {68, 68, 68, 48, 76};
extern PadLayout touchPad, touchPadI;
inline PadLayout &activePad() {
    return firstGame ? touchPadI : touchPad;
}
extern bool rankByTime;
extern int optionRow, padIndex;
extern bool movingPad;
void applyPadLayout();
void setGameVolume(int music, int effects);
void selectionSound(bool confirm = false);
void gameSelectorSound(bool confirm = false);
bool testGameVolume();
extern bool confirmYes, resetFailed;
struct MapView {
    int player = 0, x = 0, y = 0, animation = 0;
    int dx = 0, dy = 0, phase = 0, wait = 10;
    void scroll();
};
extern MapView mapView, previousMap;
void menu(Screen page, int stage, int hero, bool silent, Controls controls = Controls::Keyboard,
          float alpha = 1.f);

void beginFrame();
void endFrame();
void presentFrame(float alpha);
void updateAudio();
bool testSelectorAudio();
void firstMusic(const char *base, bool loop = true);
// Values 0 and 1 retain the original settings.ini meanings.
enum class Soundtrack { Original, Remastered, BigBand, Count };
Soundtrack soundtrack();
bool albumInstalled(Soundtrack);
void setSoundtrack(Soundtrack selected);
// Stable preference IDs. Only the presentation order is grouped into tabs.
constexpr int settingOrder[] = {0, 8, 9, 11, 1, 6, 7, 12, 2, 3, 4, 5, 10};
constexpr int tabStart[] = {0, 4, 11, 13};
inline int settingsTab(int id) {
    return id == 0 || id == 8 || id == 9 || id == 11 ? 0 : id == 5 || id == 10 ? 2 : 1;
}
inline bool visibleSetting(int id) { return id != 9 || hasGame(true); }
extern bool japaneseI;
inline bool japaneseGameI() { return firstGame && japaneseI; }
float storyScrollLimit(bool ending);
extern bool originalAspect, showTouch;
extern int language, setting, cadence, monitorHz;
extern bool vsync, fullscreen, limitedFX, swapSupported;
extern float scrollText;
extern int resolution, outputW, outputH;
constexpr int nativeResolution = 4;
extern bool integerScale;
struct OutputRect { int x, y, w, h; };
OutputRect outputRect(int width, int height);
bool beginOutput(int width, int height);
void endOutput();
void closeOutput();

struct MobileViews {
    int openingY = 600, openingHeight = 0;
    int credits = -1, height = 0, lancelot = -1, opacity = 0, background = -1;
    int fade = 0, direction = 0, speed = 20;
    U tint = 0, score = 0;
    int over = 0, decision = 0, endingHero = 0, endingMode = 0;
    int tipGroup = 0, tipIndex = -1;
    bool yes = true, replayButton = false;
};
extern MobileViews views, previousViews;
inline bool continuePrompt() {
    return state() == 4 && !views.decision &&
           (firstGame ? (views.over > 0 && !views.direction) : views.over >= 32);
}
extern U game;
extern Screen returnPage;
int helpCount();
int adjacentHelpSection(int current, int direction);
extern int mode, extraRow, itemRow, helpPage, replaySlot, feedback;
extern U upgrades;
struct UpgradeMenu {
    bool readOnly;
    bool bothHeroes;
    U checked;
    bool allows(int item, int hero) const {
        return bothHeroes || (item != 1 && item != 2) || item == hero + 1;
    }
};
UpgradeMenu upgradeMenu();
inline int modeCount() { return firstGame ? 5 : 4; }
inline bool skeletonMode() { return mode == modeCount() - 1; }
extern bool replaying;
bool localExtras();
int profile();
U scratch(U offset);
void writeScratch(U offset, U value);
void loadRanks();
void readBoards();
void saveRanks();
void recordStart(int stage, int hero, bool selected);
void recordTick(bool &skip);
bool saveReplay(int slot);
bool loadReplay(int slot, int &stage, int &hero);
constexpr int replaySlots = 6;
void stopReplay(int &stage, int &hero);
bool replayDone();
bool replayExists(int slot);
struct ReplayInfo {
    int stage, hero, mode;
    char date[20];
};
bool replayInfo(int slot, ReplayInfo &info);
bool deleteReplay(int slot);
U scoreNow();
U timeLeft();
int rawStage();
bool isIntro();
int gameLanguage();
void testNearDoor();
