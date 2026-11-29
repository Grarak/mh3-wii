// Tracing the reward screen's cursor, for issue #34: the selected row draws as
// a flat bar with no text, while the same raster (blend 1, ONE/ZERO) draws
// every other menu shape faithfully. So the question is not the raster but
// which sprite part the selected row resolves to, and what state it reads.
//
// The original's chain:
//   0x80398834 RewardsCursor(work, pad, list) moves the row (work+0x3029) and
//              the column (work+0x3028) through 0x802A8F60 MenuCursor
//   0x802E0B38 (sprite*, lsp, part, position) resolves `part` of the sprite
//              list `lsp`:
//                0x802E05B4 (lsp, position*) -> the 0x24-byte table entry,
//                writing its whole extent to position*
//                0x802E0778 (lsp)            -> that entry's +0x20, the list
//                0x802E0A88 (sprite*, list, part, position) resolves the part
//                by kind (list+0 is the kind: 0..4)
//   0x802A25C8 put_menu_cursor(cursor*, part, position) draws the selected
//              part through 0x802E0B38 and then the cursor's own animation
//              (0x802E0E70)
//
// MH3_UI_TRACE=1 prints, for frames that drew the reward screen: the cursor
// fields, each resolved sprite part and the draw it led to.
//
// Status (issue #34, unresolved): the hooks below are reachable and the
// switch works, but on the reward screen neither 0x80398834 RewardsCursor nor
// 0x802E07A4 draw_sprite runs inside DrawFrame's layer walk, so this prints
// nothing yet. The screen is drawn by another path; find it before trusting
// any output from this file.
//
// Debugging aid only: the switch is read once and an untraced frame does not
// reach the hook bodies.
#ifdef MH3_DEVELOPMENT
#include "guest_call.h"
#include "isa/ppc_isa_context.h"
#include "memory.h"
#include "port_check.h"
#include "ppc_runtime.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {


// The reward screen's work: the fields the cursor moves and the grid reads.
enum : uint32_t {
    kPage = 0x2FF0,     // s32: the page (the screen's state)
    kColumn = 0x3028,   // u8
    kRow = 0x3029,      // u8
    kRows = 0x302C,     // u8
    kTableEntry = 0x24, // bytes: 0x802E05B4's stride
    kList = 0x20,       // the entry's sprite list (0x802E0778)
};

// The sprite list's kinds (0x802E0A00's dispatch on list+0 & 0xFFF).
const char* KindName(uint32_t kind)
{
    switch (kind & 0xFFF) {
    case 0: return "array";
    case 1: return "scalar";
    case 2: return "rect";
    case 3: return "quad";
    case 4: return "pair";
    default: return "?";
    }
}

std::string Hex(uint32_t value)
{
    char text[16];
    std::snprintf(text, sizeof(text), "%08x", value);
    return text;
}

const char* Unmapped(uint32_t address)
{
    return address && !Memory::Contains(address, 4) ? " (unmapped)" : "";
}

// One draw_sprite (0x802E07A4) the frame made: the SPR_DATA it drew, the
// position it was given and the part it came from (learned from the
// 0x802E0B38 call that resolved it, which runs right before the draw).
struct Call {
    uint32_t pc = 0, lr = 0;
    uint32_t sprite = 0, offset = 0;
    int32_t x = 0, y = 0;
    uint32_t lsp = 0;
    uint32_t part = 0;
    uint32_t table = 0, list = 0, kind = 0;
    bool tableKnown = false, cursor = false;
    // The SPR_DATA fields the draw reads (0x802E07A4): the rectangle it
    // occupies and the texture it shows.
    int32_t width = 0, height = 0, u0 = 0, v0 = 0;
    uint32_t texture = 0;
};

struct Frame {
    uint32_t work = 0;
    bool drawn = false;
    uint8_t row = 0, column = 0, rows = 0;
    uint8_t rowAfter = 0, columnAfter = 0;
    bool cursorMoved = false;
    std::vector<Call> calls;
    int32_t page = 0;
};

Frame frame;
bool on = false, read = false;
// What the last 0x802E0B38 call asked for: its part labels the draw it makes.
uint32_t lastLsp = 0, lastPart = 0;

bool Enabled()
{
    if (!read) {
        read = true;
        const char* value = std::getenv("MH3_UI_TRACE");
        on = value && *value && *value != '0';
    }

    return on;
}

// The sprite table entry an lsp resolves to (0x802E05B4's ranges: the low
// table holds 0xB8F entries of 0x24 bytes, then a second and a third table).
bool Table(uint32_t lsp, uint32_t& table, uint32_t& list)
{
    constexpr uint32_t kLow = 0xB8F, kMid = 0x1285, kHigh = 0x2B4C;
    uint32_t base = 0, index = lsp;

    if (lsp < kLow) {
        base = Memory::Read32(0x80792DB8);
    } else if (lsp < kMid) {
        base = Memory::Read32(0x80792DBC);
        index = lsp - kLow;
    } else if (lsp < kHigh) {
        base = Memory::Read32(0x80792DBC);
        index = lsp - kMid;
    } else {
        return false;
    }

    if (!base || !Memory::Contains(base + index * kTableEntry, kList + 4))
        return false;

    table = base + index * kTableEntry;
    list = Memory::Read32(table + kList);
    return true;
}

} // namespace

// The frame's layers are about to draw.
void UiTraceBeginFrame()
{
    const bool enabled = Enabled(); // arms the switch: it reads MH3_UI_TRACE once

    frame.calls.clear();
    frame.drawn = false;

    if (!enabled || !frame.work)
        return;

    frame.page = int32_t(Memory::Read32(frame.work + kPage));
    frame.row = Memory::Read8(frame.work + kRow);
    frame.column = Memory::Read8(frame.work + kColumn);
    frame.rows = Memory::Read8(frame.work + kRows);
    frame.rowAfter = frame.row;
    frame.columnAfter = frame.column;
    frame.cursorMoved = false;
}

// 0x802E0B38 is about to resolve `part` of the list `lsp`; remember it so the
// draw_sprite it leads to can be labelled with the part it came from.
void UiTraceResolve(uint32_t lsp, uint32_t part)
{
    if (!Enabled())
        return;

    lastLsp = lsp & 0xFFFF;
    lastPart = part & 0xFFFF;
}

// 0x802E07A4 draw_sprite has just drawn `sprite` at `offset`.
void UiTraceSpriteDrawn(CpuContext* cpu, uint32_t sprite, uint32_t offset, int32_t x, int32_t y)
{
    if (!on)
        return;

    Call& call = frame.calls.emplace_back();
    call.pc = cpu->pc;
    call.lr = cpu->lr;
    call.sprite = sprite;
    call.offset = offset;
    call.x = x;
    call.y = y;
    call.width = int16_t(Memory::Read16(sprite + 4));
    call.height = int16_t(Memory::Read16(sprite + 6));
    call.u0 = int16_t(Memory::Read16(sprite + 8));
    call.v0 = int16_t(Memory::Read16(sprite + 0xA));
    call.texture = Memory::Read32(sprite + 0x1C);
    call.lsp = lastLsp;
    call.part = lastPart;

    if (lastLsp && Table(lastLsp, call.table, call.list)) {
        call.tableKnown = true;
        call.kind = Memory::Read16(call.list);
    }
}

// RewardsCursor is about to run: the screen's work is its first argument, and
// the row and column are what it is about to move.
void UiTraceRewardsCursor(uint32_t work)
{
    if (!Enabled() || !work)
        return;

    frame.work = work;

    if (frame.cursorMoved)
        return;

    frame.cursorMoved = true;
    frame.rowAfter = Memory::Read8(frame.work + kRow);
    frame.columnAfter = Memory::Read8(frame.work + kColumn);
}

// The frame's layers have drawn: print what the reward screen asked for.
void UiTraceEndFrame()
{
    lastLsp = lastPart = 0;

    if (!Enabled() || !frame.work)
        return;

    std::printf("MH3 ui work %s page %d row %u col %u of %u", Hex(frame.work).c_str(), frame.page, frame.row, frame.column, frame.rows);

    if (frame.cursorMoved)
        std::printf(" | cursor row %u -> %u col %u -> %u", frame.row, frame.rowAfter, frame.column, frame.columnAfter);

    std::printf("\n");

    for (const Call& call : frame.calls)
        std::printf("MH3 ui sprite at %4d,%4d %3dx%-3d uv %3d,%-3d tex %s%s | lsp %s part %u | %s kind %s | from %s\n", int(call.x), int(call.y), int(call.width), int(call.height), int(call.u0),
                    int(call.v0), Hex(call.texture).c_str(), Unmapped(call.texture), Hex(call.lsp).c_str(), call.part, call.tableKnown ? Hex(call.table).c_str() : "no table",
                    call.tableKnown ? KindName(call.kind) : "", Hex(call.pc).c_str());
}
#endif
