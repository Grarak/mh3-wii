// Ambient flutterer step, RMHP08. C reconstruction of 0x803BC584 (the step of
// the small ambient creatures that drift in a straight line and flap), decompiled
// from the disassembly.
//
// State 0 sets the creature up: a size (+0x1D4), a heading (+0x1E8 pitch,
// +0x1EC yaw) that turns the forward speed (+0x1C8 vector) and two random flap
// angles (+0x1D8, +0x1DC); then a random wait (+0x10). State 1, while the
// area is active (func_803BA700), counts the wait down (substate +9 = 0), then
// flies for a random 35..40 more ticks (substate 1):
//   the flap angles move by 4096 (22.5 deg) and scale the model's x and y by
//     size - sin * size / 2 (a negative sine counts as positive);
//   the position (+0x14) moves by the velocity;
//   creatures with +3 == 1 also circle: an orbit angle (+0x1F0) moves by
//     8192 and the model sits 5 units off the position along it;
// and then the MHchar at +0x38 is moved. States 2 and 3 free it.
//
// The angles and the position moved by a fixed amount per step and the waits
// counted steps, so at short steps the creatures flapped and flew faster and
// left sooner. The port moves them by the step's share and counts whole ticks.
// At the stock step it is the original.
#include "abi_bridge.h"
#include "game_step.h"
#include "guest_call.h"
#include "guest_struct.h"
#include "memory.h"
#include "port_check.h"

namespace {

struct FlutterWork {
    Pad<0x01> pad00;
    Be<uint8_t> active;      // +0x01: func_803BA700's answer
    Pad<0x01> pad02;
    Be<uint8_t> circles;     // +0x03: 1 = circles, 0 = the small kind
    Be<uint8_t> area;        // +0x04
    Be<uint8_t> kind;        // +0x05: 0xFF = not drawn, 0x81 = always lit
    Pad<0x02> pad06;
    Be<uint8_t> state;       // +0x08
    Be<uint8_t> substate;    // +0x09
    Pad<0x06> pad0A;
    Be<int32_t> wait;        // +0x10
    Be<float> pos[3];        // +0x14: VEC3
    Pad<0x18> pad20;
    uint8_t mhChar[4];       // +0x38: MHchar starts here
    Be<float> modelPos[3];   // +0x3C: VEC3 (in the MHchar)
    Pad<0x0C> pad48;
    Be<float> modelScale[3]; // +0x54: VEC3 (in the MHchar)
    Pad<0x0D> pad60;
    Be<uint8_t> light;       // +0x6D (in the MHchar)
    Pad<0xD6> pad6E;
    Be<uint32_t> g3dWork;    // +0x144
    Pad<0x08> pad148;
    Be<uint32_t> model;      // +0x150
    Pad<0x74> pad154;
    Be<float> velocity[3];   // +0x1C8: VEC3
    Be<float> size;          // +0x1D4
    Be<uint32_t> flap0;      // +0x1D8 (u16 range)
    Be<uint32_t> flap1;      // +0x1DC
    Pad<0x08> pad1E0;
    Be<uint32_t> pitch;      // +0x1E8
    Be<uint32_t> yaw;        // +0x1EC
    Be<uint32_t> orbit;      // +0x1F0 (u16 range)
};
static_assert(offsetof(FlutterWork, active) == 0x01);
static_assert(offsetof(FlutterWork, circles) == 0x03);
static_assert(offsetof(FlutterWork, area) == 0x04);
static_assert(offsetof(FlutterWork, kind) == 0x05);
static_assert(offsetof(FlutterWork, state) == 0x08);
static_assert(offsetof(FlutterWork, substate) == 0x09);
static_assert(offsetof(FlutterWork, wait) == 0x10);
static_assert(offsetof(FlutterWork, pos) == 0x14);
static_assert(offsetof(FlutterWork, mhChar) == 0x38);
static_assert(offsetof(FlutterWork, modelPos) == 0x3C);
static_assert(offsetof(FlutterWork, modelScale) == 0x54);
static_assert(offsetof(FlutterWork, light) == 0x6D);
static_assert(offsetof(FlutterWork, g3dWork) == 0x144);
static_assert(offsetof(FlutterWork, model) == 0x150);
static_assert(offsetof(FlutterWork, velocity) == 0x1C8);
static_assert(offsetof(FlutterWork, size) == 0x1D4);
static_assert(offsetof(FlutterWork, flap0) == 0x1D8);
static_assert(offsetof(FlutterWork, flap1) == 0x1DC);
static_assert(offsetof(FlutterWork, pitch) == 0x1E8);
static_assert(offsetof(FlutterWork, yaw) == 0x1EC);
static_assert(offsetof(FlutterWork, orbit) == 0x1F0);

constexpr uint32_t kWaits = 0x80795B60;      // s16[4] (r13 - 22400)
constexpr uint32_t kLightTable = 0x805F89E0; // u8 by kind
constexpr uint32_t kSpeedTable = 0x805F8AD0; // f32[4]
constexpr int32_t kSdaRoot = -17580;         // r13: _pRoot

enum : uint32_t {
    AreaActive = 0x803BA700,
    Free = 0x803BA1CC,
    Place = 0x803BA754,
    Random = 0x800CEF20,
    SinDegrees = 0x80059210,
    RotVecX = 0x8005101C,
    RotVecY = 0x800510C8,
    VecAdd = 0x800513DC,
    CharMove = 0x800E078C, // MHchar::move(unsigned short)
    RootDraw = 0x8007F130,
    PushG3dWork = 0x800D30BC,
};

// The flap scale of one axis: size - sin * (size / 2), with |sin|.
float FlapScale(GuestCall& call, uint32_t angle, float size) {
    call.Call<SinDegrees>({}, {360.0f * float(angle) / 65536.0f});
    float sin = call.F1();

    if (sin < 0.0f)
        sin = sin * -1.0f;

    return size - sin * (size * 0.5f);
}

} // namespace

static void AmbientFlutter(CpuContext* ctx) {
    GuestFrame frame{ctx, 0x50};
    GuestCall call{ctx};
    const uint32_t w = frame.Arg(3);
    auto& flutter = GuestAt<FlutterWork>(w);
    auto random = [&] {
        return call.Call<Random>({0}) & 0xFFFF;
    };

    auto wait = [&] {
        const auto* waits = &GuestAt<Be<int16_t>>(kWaits);
        return int32_t(int16_t(waits[random() & 3]));
    };

    switch (uint8_t(flutter.state)) {
    case 0: {
        if (!flutter.model) {
            call.Call<Free>({w});
            return;
        }

        flutter.state = 1;

        if (!flutter.circles) {
            const float size = 2.0f * (0.5f + 0.1f * float(int32_t(random() % 6)));
            flutter.size = size;
            flutter.pitch = (random() & 15) * 224 - 1792;
            flutter.yaw = ((random() & 31) << 11) & 0xFFFF;
            const auto* speeds = &GuestAt<Be<float>>(kSpeedTable);
            flutter.velocity[1] = size * float(speeds[random() & 3]);
        } else {
            flutter.size = 1.5f;
            flutter.pitch = (random() & 15) * 768 - 6144;
            flutter.yaw = ((random() & 31) << 11) & 0xFFFF;
            flutter.velocity[1] = 12.0f;
        }

        flutter.velocity[2] = 0.0f;
        flutter.velocity[0] = 0.0f;
        flutter.flap0 = ((random() & 31) << 11) & 0xFFFF;
        flutter.flap1 = ((random() & 31) << 11) & 0xFFFF;
        call.Call<RotVecX>({flutter.velocity[0].Address(), flutter.pitch});
        call.Call<RotVecY>({flutter.velocity[0].Address(), flutter.yaw});
        flutter.orbit = 0;
        flutter.wait = wait();
        flutter.substate = 0;
        call.Call<Place>({w});
        return;
    }
    case 1: {
        const uint8_t active = uint8_t(call.Call<AreaActive>({flutter.area}));
        flutter.active = active;

        if (!active) {
            flutter.state = 2;
            return;
        }

        const int32_t ticks = int32_t(GameStep::Ticks());
        int32_t flying = ticks; // ticks to count off the flight
        const uint8_t substate = flutter.substate;

        if (substate == 0) {
            const int32_t left = int32_t(flutter.wait) - ticks;
            flutter.wait = left;

            if (left > 0)
                return;

            flutter.substate = 1;
            const int32_t base = wait();
            flutter.wait = base + (flutter.circles ? 35 : 40);
            flying = 1; // the tick the wait ran out in
        } else if (substate != 1) {
            return;
        }

        const int32_t left = int32_t(flutter.wait) - flying;
        flutter.wait = left;

        if (left <= 0) {
            flutter.state = 2;
            return;
        }

        const uint8_t kind = flutter.kind;

        if (kind != 0xFF) {
            const float size = flutter.size;
            const uint32_t flap0 = flutter.flap0, flap1 = flutter.flap1;
            const float scaleX = FlapScale(call, flap0, size);
            const float scaleY = FlapScale(call, flap1, size);
            const int32_t flap = GameStep::Share(4096);
            flutter.flap0 = (flap0 + flap) & 0xFFFF;
            flutter.flap1 = (flap1 + flap) & 0xFFFF;

            const float s = float(GameStep::Scale());

            for (unsigned i = 0; i < 3; ++i)
                flutter.pos[i] = float(flutter.pos[i]) + float(flutter.velocity[i]) * s;

            if (flutter.circles == 1) {
                const uint32_t orbit = (flutter.orbit + GameStep::Share(8192)) & 0xFFFF;
                flutter.orbit = orbit;
                const uint32_t offsetAddr = frame[20], atAddr = frame[8];
                auto* offset = &GuestAt<Be<float>>(offsetAddr);
                offset[0] = 5.0f;
                offset[1] = 0.0f;
                offset[2] = 0.0f;
                call.Call<RotVecY>({offsetAddr, orbit});
                call.Call<RotVecX>({offsetAddr, flutter.pitch});
                call.Call<RotVecY>({offsetAddr, flutter.yaw});
                call.Call<VecAdd>({atAddr, flutter.pos[0].Address(), offsetAddr});
                const auto* at = &GuestAt<Be<float>>(atAddr);

                for (unsigned i = 0; i < 3; ++i)
                    flutter.modelPos[i] = at[i];
            } else {
                for (unsigned i = 0; i < 3; ++i)
                    flutter.modelPos[i] = flutter.pos[i];
            }

            flutter.modelScale[0] = scaleX;
            flutter.modelScale[1] = scaleY;
            flutter.modelScale[2] = size;

            // (The original first adds the table entry to +0x6D, then overwrites it.)
            flutter.light = GuestAt<Be<uint8_t>>(kLightTable + kind);
        }

        call.Call<CharMove>({GuestAddressOf(flutter.mhChar), 0});
        call.Call<RootDraw>({GuestAt<Be<uint32_t>>(frame.Arg(13) + uint32_t(kSdaRoot)), flutter.model});
        return;
    }
    case 2:
        call.Call<PushG3dWork>({flutter.g3dWork});
        flutter.state = 3;
        [[fallthrough]];
    case 3:
        call.Call<Free>({w});
        return;
    default:
        return;
    }
}

extern "C" void func_803BC584(CpuContext* ctx);

extern "C" void MH3_AmbientFlutter(CpuContext* ctx) {
    PortCheck::Call(ctx, "AmbientFlutter", func_803BC584, AmbientFlutter);
}
REGISTER_NATIVE_FUNCTION_AS(0x803BC584, MH3_AmbientFlutter, "AmbientFlutter");
