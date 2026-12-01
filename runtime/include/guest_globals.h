#pragma once

// The game's globals at fixed addresses, named once: their addresses
// (kName), typed references to the scalars (Name(): read, assign) and
// structs over the works the runtime reads field by field (System()).
// Add a global here once a second file needs it.
#include "guest_struct.h"

#include <cstddef>
#include <cstdint>

namespace Globals {

// system_w: the game's system work (the fields in use).
struct SystemWork {
    Pad<0x1> pad0;
    Be<uint8_t> scLanguage;                 // +0x1: the console's language at boot (SCGetLanguage)
    Pad<0x1> pad2;
    Be<uint8_t> soundMode;                  // +0x3: SCGetSoundMode at boot
    Pad<0x1> pad4;
    Be<uint8_t> resetting;                  // +0x5: a reset or fade-out runs
    Pad<0x3> pad6;
    Be<uint8_t> language;                   // +0x9: the text language: 1 English, 2 French, 3 German, 4 Italian, 5 Spanish
    Pad<0x2> padA;
    Be<uint32_t> stepCounter;               // +0xc: ticks of game time
    Pad<0x8> pad10;
    Be<uint16_t> seeds[4];                  // +0x18: the random streams (ran_suu), saved with the character
    Be<uint8_t> sceneFlag;                  // +0x20: setSoftresetFlag's: 0 the village, 1 the City
    Be<uint8_t> running;                    // +0x21: the frame draws
    Be<uint8_t> bootState;                  // +0x22
    Be<uint8_t> framePhase;                 // +0x23
    Be<uint8_t> gameMode;                   // +0x24: GameMode_set (0x800CF29C), GetOnlineMode (0x800CF26C): 2 the City, online
    Be<uint8_t> playMode;                   // +0x25: PlayMode_ck (0x800CF27C)
    Pad<0x1> pad26;
    Be<uint8_t> myPlayer;                   // +0x27: MyPlayerIndex (0x800CF3E8)
    Pad<0x2> pad28;
    Be<uint8_t> cameraFrozen;               // +0x2a
    Be<uint8_t> bootBusy;                   // +0x2b: 1 while the boot task runs
    Pad<0x4> pad2C;
    Be<uint8_t> systemPause;                // +0x30: 0x80046F70 returns it: the field skips its moves
    Be<uint8_t> resetDisabled;              // +0x31: 1: HOME is ignored
    Be<uint8_t> motorOn;                    // +0x32: WPADIsMotorEnabled
    Be<uint8_t> rumbleSteps[4];             // +0x33: s8 per controller: the rumble countdown
    Be<uint8_t> rumbleOn[4];                // +0x37: per controller
    Pad<0x69> pad3B;
    Be<uint32_t> moveWorks;                 // +0xa4: the move work table: u16 counts at +0, works at +0x10 by kind
    Pad<0x726> padA8;
    Be<uint8_t> modeFlag0;                  // +0x7ce: cleared by the mode choice
    Pad<0x4> pad7CF;
    Be<uint8_t> villageVariant;             // +0x7d3: 1 starts the City's task (0x803A1418) instead of the village's
    Be<uint8_t> cityFlag;                   // +0x7d4: set by the City choice
    Pad<0x3> pad7D5;
    Be<uint32_t> questId;                   // +0x7d8: the departing quest
    Pad<0x4> pad7DC;
    Be<uint8_t> infoWait[4];                // +0x7e0: s8 per controller: the info countdown (120 when set)
    Be<uint8_t> infoPending[4];             // +0x7e4: 1: ask WPADGetInfoAsync when the wait starts
    Be<uint8_t> bootFF[2];                  // +0x7e8: set to 0xFF at boot
    Pad<0x6c> pad7EA;
    Be<uint8_t> systemFileMade;             // +0x856
    Be<uint8_t> saveReady;                  // +0x857
    Pad<0xd> pad858;
    Be<uint8_t> saveBusy;                   // +0x865: a NAND access runs (no reset meanwhile)
    Be<uint8_t> background;                 // +0x866: run the background texture callback
    Pad<0x1> pad867;
    Be<uint8_t> grab;                       // +0x868: 2: the result screen grabs the screen; cleared when the field starts
    Be<uint8_t> grabbed;                    // +0x869: 1: draw the grabbed screen as the background
    Pad<0x1> pad86A;
    Be<uint8_t> onlineCapable;              // +0x86b: copied to +0x870 by the mode menu
    Be<uint8_t> resetRequested;             // +0x86c
    Be<uint8_t> resetConfirmed;             // +0x86d
    Pad<0x1> pad86E;
    Be<uint8_t> resetPhase;                 // +0x86f: 0 idle, 1 running, 2 waiting on the hook; while set, frames draw only in game mode 1
    Be<uint8_t> waiting;                    // +0x870: inside WaitDvd; the reset waits for it; the mode menu sets it from +0x86B
    Be<uint8_t> errorSeen;                  // +0x871: the drive reported a fatal error; the boot clears it
    Be<uint8_t> screenGrab;                 // +0x872: copy the grabbed screen back to the EFB
    Be<uint8_t> resetActive;                // +0x873
    Pad<0x14> pad874;
    Be<uint32_t> gallery[2];                // +0x888: the unlocked movies, a bit each; the result screen ORs in the field's +328, +332
    Be<uint32_t> playSeconds;               // +0x890: seconds of play time (PlayTimeTick 0x800D2F80; the character's +0x1C)
    Be<uint32_t> playSteps;                 // +0x894: steps of play time
    Pad<0x4> pad898;
    Be<uint8_t> selectedFile[2];            // +0x89c
    Be<uint8_t> selectedCharacter[2];       // +0x89e
    Pad<0x22> pad8A0;
    Be<uint8_t> menuMode;                   // +0x8c2: the mode menu's choice: 0 the village, 1 the City
    Pad<0x1> pad8C3;
    Be<uint32_t> textureHook;               // +0x8c4: called between the strap screen's texture loads
    Pad<0x4> pad8C8;
    Be<uint32_t> onResetHook;               // +0x8cc: void (*)()
    Be<uint32_t> resetReadyHook;            // +0x8d0: int (*)(): 1 = not ready yet
    Pad<0x4> pad8D4;
    Be<uint32_t> inputSource;               // +0x8d8: fn(system_w): 1 when input comes from elsewhere (no pads)
    Pad<0x28> pad8DC;
    Be<uint32_t> exitHook;                  // +0x904
    Pad<0xa> pad908;
    Be<uint8_t> optionCopy[31];             // +0x912: the options the title starts with
    Pad<0xf> pad931;
    Be<uint32_t> drawBuffer;                // +0x940: the draw buckets' buffer (draw_buckets.cpp)
    Pad<0xc> pad944;
    Be<uint32_t> saveBuffer;                // +0x950: the save file buffer
    Pad<0x8> pad954;
    Be<uint32_t> character;                 // +0x95c: the working character record (the user data)
    Pad<0xf8> pad960;
    Be<uint8_t> bootFlag;                   // +0xa58: cleared when the strap screen ends
    Pad<0x7> padA59;
    Be<float> screenWidth;                  // +0xa60
    Be<float> screenHeight;                 // +0xa64
    Be<float> viewAspect;                   // +0xa68: per player from 0x8065B504 with split cameras
    Pad<0x4> padA6C;
    Be<float> frameRate;                    // +0xa70: steps per second (60 / vcnt at boot)
    Pad<0x2> padA74;
    Be<uint8_t> splitCameras;               // +0xa76: the two players' camera sets
    Pad<0x9> padA77;
};

static_assert(sizeof(SystemWork) == 0xa80);
static_assert(offsetof(SystemWork, scLanguage) == 0x1);
static_assert(offsetof(SystemWork, soundMode) == 0x3);
static_assert(offsetof(SystemWork, resetting) == 0x5);
static_assert(offsetof(SystemWork, language) == 0x9);
static_assert(offsetof(SystemWork, stepCounter) == 0xc);
static_assert(offsetof(SystemWork, seeds) == 0x18);
static_assert(offsetof(SystemWork, sceneFlag) == 0x20);
static_assert(offsetof(SystemWork, running) == 0x21);
static_assert(offsetof(SystemWork, bootState) == 0x22);
static_assert(offsetof(SystemWork, framePhase) == 0x23);
static_assert(offsetof(SystemWork, gameMode) == 0x24);
static_assert(offsetof(SystemWork, playMode) == 0x25);
static_assert(offsetof(SystemWork, myPlayer) == 0x27);
static_assert(offsetof(SystemWork, cameraFrozen) == 0x2a);
static_assert(offsetof(SystemWork, bootBusy) == 0x2b);
static_assert(offsetof(SystemWork, systemPause) == 0x30);
static_assert(offsetof(SystemWork, resetDisabled) == 0x31);
static_assert(offsetof(SystemWork, motorOn) == 0x32);
static_assert(offsetof(SystemWork, rumbleSteps) == 0x33);
static_assert(offsetof(SystemWork, rumbleOn) == 0x37);
static_assert(offsetof(SystemWork, moveWorks) == 0xa4);
static_assert(offsetof(SystemWork, modeFlag0) == 0x7ce);
static_assert(offsetof(SystemWork, villageVariant) == 0x7d3);
static_assert(offsetof(SystemWork, cityFlag) == 0x7d4);
static_assert(offsetof(SystemWork, questId) == 0x7d8);
static_assert(offsetof(SystemWork, infoWait) == 0x7e0);
static_assert(offsetof(SystemWork, infoPending) == 0x7e4);
static_assert(offsetof(SystemWork, bootFF) == 0x7e8);
static_assert(offsetof(SystemWork, systemFileMade) == 0x856);
static_assert(offsetof(SystemWork, saveReady) == 0x857);
static_assert(offsetof(SystemWork, saveBusy) == 0x865);
static_assert(offsetof(SystemWork, background) == 0x866);
static_assert(offsetof(SystemWork, grab) == 0x868);
static_assert(offsetof(SystemWork, grabbed) == 0x869);
static_assert(offsetof(SystemWork, onlineCapable) == 0x86b);
static_assert(offsetof(SystemWork, resetRequested) == 0x86c);
static_assert(offsetof(SystemWork, resetConfirmed) == 0x86d);
static_assert(offsetof(SystemWork, resetPhase) == 0x86f);
static_assert(offsetof(SystemWork, waiting) == 0x870);
static_assert(offsetof(SystemWork, errorSeen) == 0x871);
static_assert(offsetof(SystemWork, screenGrab) == 0x872);
static_assert(offsetof(SystemWork, resetActive) == 0x873);
static_assert(offsetof(SystemWork, gallery) == 0x888);
static_assert(offsetof(SystemWork, playSeconds) == 0x890);
static_assert(offsetof(SystemWork, playSteps) == 0x894);
static_assert(offsetof(SystemWork, selectedFile) == 0x89c);
static_assert(offsetof(SystemWork, selectedCharacter) == 0x89e);
static_assert(offsetof(SystemWork, menuMode) == 0x8c2);
static_assert(offsetof(SystemWork, textureHook) == 0x8c4);
static_assert(offsetof(SystemWork, onResetHook) == 0x8cc);
static_assert(offsetof(SystemWork, resetReadyHook) == 0x8d0);
static_assert(offsetof(SystemWork, inputSource) == 0x8d8);
static_assert(offsetof(SystemWork, exitHook) == 0x904);
static_assert(offsetof(SystemWork, optionCopy) == 0x912);
static_assert(offsetof(SystemWork, drawBuffer) == 0x940);
static_assert(offsetof(SystemWork, saveBuffer) == 0x950);
static_assert(offsetof(SystemWork, character) == 0x95c);
static_assert(offsetof(SystemWork, bootFlag) == 0xa58);
static_assert(offsetof(SystemWork, screenWidth) == 0xa60);
static_assert(offsetof(SystemWork, screenHeight) == 0xa64);
static_assert(offsetof(SystemWork, viewAspect) == 0xa68);
static_assert(offsetof(SystemWork, frameRate) == 0xa70);
static_assert(offsetof(SystemWork, splitCameras) == 0xa76);

inline constexpr uint32_t kSystem = 0x8065AA60;

inline SystemWork& System() {
    return GuestAt<SystemWork>(kSystem);
}

// The Wii Remote pointer (pad_pointer.cpp).
struct PointerState {
    Be<uint16_t> ringRead;                  // +0x0: the first sample of this step
    Be<uint16_t> ringLatest;                // +0x2: the newest sample
    Be<uint32_t> valid;                     // +0x4: 0 none, 1 on the screen, 2 appeared this step
    Be<uint32_t> wasValid;                  // +0x8
    Be<float> centreX;                      // +0xc: half the screen
    Be<float> centreY;                      // +0x10
    Be<float> centreCopy[2];                // +0x14
    Be<float> x;                            // +0x1c: -1..1
    Be<float> y;                            // +0x20: -1..1
    Be<uint8_t> irOn;                       // +0x24
    Be<uint8_t> used;                       // +0x25: PadPointerStart this step
    Pad<0x2> pad26;
    Be<uint32_t> irOffWait;                 // +0x28: s32 steps (ticks here)
};

static_assert(sizeof(PointerState) == 0x2c);
static_assert(offsetof(PointerState, ringRead) == 0x0);
static_assert(offsetof(PointerState, ringLatest) == 0x2);
static_assert(offsetof(PointerState, valid) == 0x4);
static_assert(offsetof(PointerState, wasValid) == 0x8);
static_assert(offsetof(PointerState, centreX) == 0xc);
static_assert(offsetof(PointerState, centreY) == 0x10);
static_assert(offsetof(PointerState, centreCopy) == 0x14);
static_assert(offsetof(PointerState, x) == 0x1c);
static_assert(offsetof(PointerState, y) == 0x20);
static_assert(offsetof(PointerState, irOn) == 0x24);
static_assert(offsetof(PointerState, used) == 0x25);
static_assert(offsetof(PointerState, irOffWait) == 0x28);

inline constexpr uint32_t kPointerState = 0x80796CD0;

inline PointerState& Pointer() {
    return GuestAt<PointerState>(kPointerState);
}

// The net session's settings.
struct NetSessionDefaults {
    Be<uint32_t> directRoutes;              // +0x0: nonzero: direct data may go through a relay
    Be<uint32_t> lossDrop;                  // +0x4
    Be<uint32_t> lossWarn;                  // +0x8
    Be<uint32_t> hostTimeout;               // +0xc
    Be<uint32_t> retries;                   // +0x10
    Be<uint32_t> rate;                      // +0x14
    Be<uint32_t> quota;                     // +0x18
};

static_assert(sizeof(NetSessionDefaults) == 0x1c);
static_assert(offsetof(NetSessionDefaults, directRoutes) == 0x0);
static_assert(offsetof(NetSessionDefaults, lossDrop) == 0x4);
static_assert(offsetof(NetSessionDefaults, lossWarn) == 0x8);
static_assert(offsetof(NetSessionDefaults, hostTimeout) == 0xc);
static_assert(offsetof(NetSessionDefaults, retries) == 0x10);
static_assert(offsetof(NetSessionDefaults, rate) == 0x14);
static_assert(offsetof(NetSessionDefaults, quota) == 0x18);

inline constexpr uint32_t kNetDefaults = 0x80795DD0;

inline NetSessionDefaults& NetDefaults() {
    return GuestAt<NetSessionDefaults>(kNetDefaults);
}

// u32: OS: the running OSThread.
inline constexpr uint32_t kCurrentThread = 0x800000E4;

inline Be<uint32_t>& CurrentThread() {
    return GuestAt<Be<uint32_t>>(kCurrentThread);
}

// u32: OS: the bus clock (Hz).
inline constexpr uint32_t kBusClock = 0x800000F8;

inline Be<uint32_t>& BusClock() {
    return GuestAt<Be<uint32_t>>(kBusClock);
}

// U32 per equipment kind (1-based): the count.
inline constexpr uint32_t kEquipmentCounts = 0x80570E80;

// NW4R/MSL sine and cosine table.
inline constexpr uint32_t kSinCosTable = 0x805744A0;

// The European font: u16 pairs (code, glyph) per character.
inline constexpr uint32_t kGlyphTable = 0x80580818;

// The quests' monster layouts.
inline constexpr uint32_t kQuestLayouts = 0x805A23F8;

// U32 per talisman skill group: its skill list.
inline constexpr uint32_t kSkillGroups = 0x805C6B88;

// U8 per map: its kind.
inline constexpr uint32_t kMapKinds = 0x805CF500;

// The field camera's rows (28 bytes each).
inline constexpr uint32_t kCameraRows = 0x805D03A8;

// The field camera's rows while swimming.
inline constexpr uint32_t kCameraRowsSwimming = 0x805D0488;

// U32 per monster id: its list.
inline constexpr uint32_t kMonsterLists = 0x805F7E60;

// Two bytes per map.
inline constexpr uint32_t kMapKeys = 0x805F8058;

// Option_w: u8 per game option.
inline constexpr uint32_t kOptions = 0x8065B510;

// Lb_param_w: u16 the quest picked, +8 u8 Cha-Cha, +9 u8, +11 u8 the offline field.
inline constexpr uint32_t kDeparture = 0x8065B534;

// Psw: the pads' state, per channel.
inline constexpr uint32_t kPsw = 0x8065B7D0;

// u16: Psw+0xCE: pad 0's held buttons.
inline constexpr uint32_t kPadHeld = 0x8065B89E;

inline Be<uint16_t>& PadHeld() {
    return GuestAt<Be<uint16_t>>(kPadHeld);
}

// u16: pad 0's pressed buttons.
inline constexpr uint32_t kPadPressed = 0x8065BA94;

inline Be<uint16_t>& PadPressed() {
    return GuestAt<Be<uint16_t>>(kPadPressed);
}

// KPADStatus of channel 0.
inline constexpr uint32_t kKpad = 0x8065D310;

// F32 x, y: the pointer's cursor.
inline constexpr uint32_t kPointerCursor = 0x8066B938;

// The quest result work.
inline constexpr uint32_t kQuestResult = 0x8066C668;

// The loading screen work: u8 +0 busy.
inline constexpr uint32_t kLoading = 0x806977A0;

// The effect object lists.
inline constexpr uint32_t kEffectObjects = 0x806A4570;

// The summon (creature group) entries.
inline constexpr uint32_t kSummons = 0x806A7960;

// The village/lobby work.
inline constexpr uint32_t kLobby = 0x806ACFC4;

// The equipment data pointers.
inline constexpr uint32_t kEquipmentData = 0x806ADC90;

// The ground boxes.
inline constexpr uint32_t kGrounds = 0x806AE508;

// U32 per taken ground box.
inline constexpr uint32_t kGroundsTaken = 0x806AED00;

// u8: the map in play.
inline constexpr uint32_t kMapNo = 0x806BB805;

inline Be<uint8_t>& MapNo() {
    return GuestAt<Be<uint8_t>>(kMapNo);
}

// u8: the area in play.
inline constexpr uint32_t kAreaNo = 0x806BB806;

inline Be<uint8_t>& AreaNo() {
    return GuestAt<Be<uint8_t>>(kAreaNo);
}

// U8 per area: its ground mask.
inline constexpr uint32_t kAreaMasks = 0x806BD45C;

// The shared comrade (NPC) work.
inline constexpr uint32_t kComrade = 0x806BF7E0;

// u8: the event scene state: 4 while one plays.
inline constexpr uint32_t kDemoState = 0x806D4FA0;

inline Be<uint8_t>& DemoState() {
    return GuestAt<Be<uint8_t>>(kDemoState);
}

// GameSpy's availability work: the game name first.
inline constexpr uint32_t kGameSpyAvailable = 0x80763998;

// f32: the animations' base rate: one step's frames.
inline constexpr uint32_t kAnimationBaseRate = 0x80793628;

inline Be<float>& AnimationBaseRate() {
    return GuestAt<Be<float>>(kAnimationBaseRate);
}

// u32: the save (user) data.
inline constexpr uint32_t kUserData = 0x80796D40;

inline Be<uint32_t>& UserData() {
    return GuestAt<Be<uint32_t>>(kUserData);
}

// u32: the sound effect work.
inline constexpr uint32_t kSeWork = 0x80796E38;

inline Be<uint32_t>& SeWork() {
    return GuestAt<Be<uint32_t>>(kSeWork);
}

// u32: the music stream's gain.
inline constexpr uint32_t kStreamGain = 0x80796E80;

inline Be<uint32_t>& StreamGain() {
    return GuestAt<Be<uint32_t>>(kStreamGain);
}

// u32: the shell (projectile) table.
inline constexpr uint32_t kShellTable = 0x80797020;

inline Be<uint32_t>& ShellTable() {
    return GuestAt<Be<uint32_t>>(kShellTable);
}

// u32: the quest work.
inline constexpr uint32_t kQuestWork = 0x80797100;

inline Be<uint32_t>& QuestWork() {
    return GuestAt<Be<uint32_t>>(kQuestWork);
}

// u32: the gathering spots manager.
inline constexpr uint32_t kGatherSpots = 0x80797118;

inline Be<uint32_t>& GatherSpots() {
    return GuestAt<Be<uint32_t>>(kGatherSpots);
}

// u32: the net session.
inline constexpr uint32_t kNetSession = 0x80797170;

inline Be<uint32_t>& NetSession() {
    return GuestAt<Be<uint32_t>>(kNetSession);
}

// u32: the net platform object.
inline constexpr uint32_t kNetPlatform = 0x80797180;

inline Be<uint32_t>& NetPlatform() {
    return GuestAt<Be<uint32_t>>(kNetPlatform);
}

// u32: the net layer managers.
inline constexpr uint32_t kNetLayers = 0x80797190;

inline Be<uint32_t>& NetLayers() {
    return GuestAt<Be<uint32_t>>(kNetLayers);
}

// u32: the GameSpy connection.
inline constexpr uint32_t kGameSpy = 0x807971A4;

inline Be<uint32_t>& GameSpy() {
    return GuestAt<Be<uint32_t>>(kGameSpy);
}

// u32: the net control work.
inline constexpr uint32_t kNetState = 0x807972A8;

inline Be<uint32_t>& NetState() {
    return GuestAt<Be<uint32_t>>(kNetState);
}

// u32: AX initialised.
inline constexpr uint32_t kAxInitialized = 0x80797388;

inline Be<uint32_t>& AxInitialized() {
    return GuestAt<Be<uint32_t>>(kAxInitialized);
}

// u32: AX voices.
inline constexpr uint32_t kAxVoiceCount = 0x807974A4;

inline Be<uint32_t>& AxVoiceCount() {
    return GuestAt<Be<uint32_t>>(kAxVoiceCount);
}

// f32: 0.0f.
inline constexpr uint32_t kFloatZero = 0x8079C998;

inline Be<float>& FloatZero() {
    return GuestAt<Be<float>>(kFloatZero);
}

// f32: 1.0f.
inline constexpr uint32_t kFloatOne = 0x8079C9AC;

inline Be<float>& FloatOne() {
    return GuestAt<Be<float>>(kFloatOne);
}

// f32: 5.0f.
inline constexpr uint32_t kFloatFive = 0x8079C9DC;

inline Be<float>& FloatFive() {
    return GuestAt<Be<float>>(kFloatFive);
}

// f32: 2.0f.
inline constexpr uint32_t kFloatTwo = 0x8079C9E0;

inline Be<float>& FloatTwo() {
    return GuestAt<Be<float>>(kFloatTwo);
}

// f32: 60.0f.
inline constexpr uint32_t kFloatSixty = 0x8079E9E4;

inline Be<float>& FloatSixty() {
    return GuestAt<Be<float>>(kFloatSixty);
}

// F64 0x4330000080000000: signed int to double.
inline constexpr uint32_t kIntToDouble = 0x8079E9E8;

// The small-data base (r2).
inline constexpr uint32_t kR2 = 0x8079FF60;

} // namespace Globals
