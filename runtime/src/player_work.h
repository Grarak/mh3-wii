// The player work (_PLW), RMHP08: what the village's and the field's player
// action ports share. An action is a state machine over the byte at +5,
// stepped once per logic step, most waiting on the step countdown at +0x28
// or on the end of a motion (the MHchar at +0x13C plays them).
#pragma once

#include "game_step.h"
#include "guest_call.h"
#include "guest_struct.h"
#include "memory.h"

#include <algorithm>

namespace Plw {

enum : uint32_t {
    kState = 5,     // u8: the action's state
    kFlag9 = 9,     // u8
    kFlag14 = 14,   // u8 (set before the next action)
    kSteps = 0x20,  // s32: the player's step counter, 1 a tick (player_timers.cpp)
    kTimer = 0x28,  // s32: the action's step countdown (or count)
    kAngle2 = 0x58, // u32
    kAngle = 0xA8,  // u32: facing
    kPlayer = 0xB6, // u16: the player's index (low byte)
    kChar = 0x13C,  // MHchar*
};

constexpr uint32_t kMotionHold = 0xF5;   // MHchar u8: 0x8026A334 / 0x8026A340
constexpr uint32_t kMotionNumber = 0x54; // MHchar u16 (Get_motion_no 0x8026A36C)

enum : uint32_t {
    SetMotion = 0x8026A288,   // Pl_chr_set (plw, u16 motion, s32 blend, s32 flags): restarts it
    SetMotionX = 0x8026A2AC,  // Pl_chr_setX (plw, u16 motion, s32 blend, s32 flags): unless playing
    MotionEnded = 0x8026A3A0, // (plw) -> 1 when the motion has ended (0x800E21FC)
    MasterCheck = 0x8026FE38, // Pl_master_ck (plw) -> 1 for the local player
    SetActFlags = 0x8026FF24, // (plw, flags): sets flag bits (+0x360 for bit 31, else +0x35C)
    Rand = 0x800CEF20,        // ran_suu (u32 generator) -> u16
};

struct PlayerHeader {
    Pad<0x05> pad00;
    Be<uint8_t> state;   // +0x05: the action's state
    Pad<0x03> pad06;
    Be<uint8_t> flag9;   // +0x09
    Pad<0x04> pad0A;
    Be<uint8_t> flag14;  // +0x0E
    Pad<0x11> pad0F;
    Be<int32_t> steps;   // +0x20: the player's step counter
    Pad<0x04> pad24;
    Be<int32_t> timer;   // +0x28: the action's step countdown (or count)
    Pad<0x8A> pad2C;
    Be<uint16_t> player; // +0xB6: the player's index (low byte)
    Pad<0x84> padB8;
    Be<uint32_t> mhChar; // +0x13C: MHchar*
};
static_assert(offsetof(PlayerHeader, state) == kState);
static_assert(offsetof(PlayerHeader, flag9) == kFlag9);
static_assert(offsetof(PlayerHeader, flag14) == kFlag14);
static_assert(offsetof(PlayerHeader, steps) == kSteps);
static_assert(offsetof(PlayerHeader, timer) == kTimer);
static_assert(offsetof(PlayerHeader, player) == kPlayer);
static_assert(offsetof(PlayerHeader, mhChar) == kChar);

struct Player {
    GuestCall& game;
    uint32_t plw;

    PlayerHeader& Header() const { return GuestAt<PlayerHeader>(plw); }
    uint32_t State() const { return Header().state; }
    void NextState() const {
        auto& state = Header().state;
        state = uint8_t(uint8_t(state) + 1);
    }
    int32_t Timer() const { return Header().timer; }
    void Timer(int32_t steps) const { Header().timer = steps; }
    // The originals take 1 a step and fire once the countdown is out (<= 0):
    // here the ticks of the step.
    bool CountDown() const {
        auto& timer = Header().timer;
        const int32_t next = int32_t(timer) - int32_t(GameStep::Ticks());
        timer = next;
        return next <= 0;
    }

    // The originals take 1 a step while it is above 0.
    void CountDownToZero() const {
        auto& timer = Header().timer;
        const int32_t cur = timer;

        if (cur > 0)
            timer = std::max(cur - int32_t(GameStep::Ticks()), 0);
    }

    // The originals add 1 a step.
    void CountUp() const { Header().timer += int32_t(GameStep::Ticks()); }
    // The originals' `steps % n == 0` on the step counter, which runs a tick
    // at a time: true on the step whose ticks passed a multiple of n.
    bool Every(int32_t n) const {
        int32_t rest = int32_t(Header().steps) % n;

        if (rest < 0)
            rest += n;

        return rest < int32_t(GameStep::Ticks());
    }

    uint32_t Index() const { return uint16_t(Header().player) & 0xFF; }
    uint32_t Char() const { return Header().mhChar; }
    uint32_t Motion() const { return GuestAt<Be<uint16_t>>(Char() + kMotionNumber); }
    void HoldMotion(uint8_t hold) const { GuestAt<Be<uint8_t>>(Char() + kMotionHold) = hold; }
    bool Master() const { return game.Call<MasterCheck>({plw}) == 1; }
    bool Ended() const { return game.Call<MotionEnded>({plw}) == 1; }
    void Set(uint32_t motion, int32_t blend, int32_t flags) const { game.Call<SetMotion>({plw, motion, uint32_t(blend), uint32_t(flags)}); }
    void SetX(uint32_t motion, int32_t blend, int32_t flags) const { game.Call<SetMotionX>({plw, motion, uint32_t(blend), uint32_t(flags)}); }
    void Flag9(uint8_t value) const { Header().flag9 = value; } // 0x8020A650, 0x80275B60
};

} // namespace Plw
