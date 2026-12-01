// The debug font's text measures (flfnt, RMHP08), on host pointers into guest
// memory. The font work is *(0x80796D98): with its +0x30 clear, control codes
// (below 0x10) take 2 columns and ASCII 1, and only the other characters are
// looked up; with it set every character is. The glyph table at 0x80580818
// holds {u16 code, u16 narrow} pairs up to the code 0xFFFF; an index from the
// font's +0x1C on counts as narrow (1).
//
//   0x8005BF84 FontGlyphIndex(code): the code's index in the table, else '?''s
//   0x8005B83C FontTextColumns(text): the columns of a UTF-8 text, newlines
//              skipped; a looked-up glyph takes 2 when its narrow is 0
//   0x8005B8DC flKnjMsgNumPtr(text, columns): the text after its first
//              `columns` columns (with the character crossing them), 0 if it
//              ends before
//   0x8005BFCC FontGlyphColumns(text): its first character's columns, 1 for a
//              narrow of exactly 1, else 2
//   0x8005C040 FontPutsText(text): queues the text's glyphs at the font's pen
//              (+0x15068 x, +0x1506C y), moving it on by the glyph width
//              (+0x15060), half for a space or a narrow glyph; a newline
//              returns to the line's start x and moves y on by the width
//   0x8005BB58 FontPutGlyph(x, y, index), its glyph quad: see PutGlyph
//   0x8005CAC8 FontTypeText(x, y, colour, count, text): a typewriter's text,
//              its first `count` characters: see TypeText
//
// The original walked the table from its first code for every character: on
// the MH3SP notice screen flKnjMsgNumPtr took 37.7% of the game thread (on a
// Vita). A map built from the table on first use answers a code at once;
// no code writes the table. The characters are read as 0x8005BDA0 reads them:
// 1 to 3 UTF-8 bytes, 0xFFFFFFFF for a malformed sequence (not in the table).
// MH3_PORT_CHECK=flKnjMsgNumPtr,FontTextColumns,FontGlyphColumns,FontGlyphIndex
// checks every call, FontPutsText its writes now and then.
//
// An imported language's font (language_pack.h) goes on after the table, in a
// larger atlas holding the European glyphs at their cells.
#include "abi_bridge.h"
#include "guest_globals.h"
#include "fatal.h"
#include "guest_call.h"
#include "guest_flat_memory.h"
#include "language_pack.h"
#include "memory.h"
#include "port_check.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <stdexcept>

extern "C" void func_8005B83C(CpuContext* ctx);
extern "C" void func_8005B8DC(CpuContext* ctx);
extern "C" void func_8005BF84(CpuContext* ctx);
extern "C" void func_8005BFCC(CpuContext* ctx);
extern "C" void func_8005C040(CpuContext* ctx);

namespace {

using MemoryInline::FlatRead16;
using MemoryInline::FlatRead32;
using MemoryInline::FlatReadFloat32;
using MemoryInline::FlatWrite16;
using MemoryInline::FlatWrite32;
using MemoryInline::FlatWriteFloat32;

constexpr uint32_t kFontWork = 0x80796D98, kTableGlyphs = 228;
constexpr uint16_t kAbsent = 0xFFFF;

// Code -> table index (kAbsent: none), built on first use.
uint16_t glyphIndex[0x10000];
std::atomic<int> glyphState{0}; // 0 unbuilt, 1 building, 2 built
const LanguagePack::Font* languageFont = nullptr;

const uint16_t* GlyphMap() {
    if (glyphState.load(std::memory_order_acquire) == 2) [[likely]]
        return glyphIndex;

    int unbuilt = 0;

    if (!glyphState.compare_exchange_strong(unbuilt, 1, std::memory_order_acquire)) {
        while (glyphState.load(std::memory_order_acquire) != 2) {
        }

        return glyphIndex;
    }

    std::memset(glyphIndex, 0xFF, sizeof(glyphIndex));

    for (uint32_t i = 0;; ++i) {
        const uint16_t code = Memory::Read16(Globals::kGlyphTable + i * 4);

        if (code == 0xFFFF)
            break;

        // The original returns the first match.
        if (glyphIndex[code] == kAbsent)
            glyphIndex[code] = uint8_t(i);
    }

    languageFont = LanguagePack::ActiveFont();

    if (languageFont)
        for (size_t i = 0; i < languageFont->glyphs->size(); ++i)
            if (const uint16_t code = (*languageFont->glyphs)[i].code; code != 0xFFFE)
                glyphIndex[code] = uint16_t(kTableGlyphs + i);

    // Without '?' the original searches forever.
    if (glyphIndex['?'] == kAbsent)
        MH3_THROW(std::runtime_error("Debug font glyph table has no '?'"));

    glyphState.store(2, std::memory_order_release);
    return glyphIndex;
}

uint32_t GlyphIndex(const uint16_t* map, uint32_t code) {
    const uint16_t index = code <= 0xFFFF ? map[code] : kAbsent;
    return index != kAbsent ? index : map['?'];
}

// 0x8005C010: the glyph's narrow, 1 past the font's glyphs.
uint32_t GlyphNarrow(uint32_t font, uint32_t index) {
    if (languageFont && index >= kTableGlyphs)
        return (*languageFont->glyphs)[index - kTableGlyphs].narrow;

    return index < FlatRead32(font + 0x1C) ? FlatRead16(Globals::kGlyphTable + index * 4 + 2) : 1;
}

// 0x8005BDA0: the next character, moving p past the bytes it read (a NUL
// ending a sequence stays unread).
uint32_t Utf8Next(const uint8_t*& p) {
    const uint32_t lead = *p++;

    if (lead < 0x80)
        return lead;

    const uint32_t length = lead - 0xC0 < 0x20 ? 2 : lead - 0xE0 < 0x10 ? 3 : 0;

    if (!length)
        return 0xFFFFFFFF;

    uint32_t code = lead & (length == 2 ? 0x1F : 0x0F);

    for (uint32_t i = 1; i < length; ++i) {
        const uint32_t next = *p;

        if (!next)
            return 0xFFFFFFFF;

        ++p;

        if (next - 0x80 > 0x3F)
            return 0xFFFFFFFF;

        code = code << 6 | (next & 0x3F);
    }

    return code;
}

// The columns of a character other than NUL and newline.
uint32_t Columns(uint32_t font, const uint16_t* map, uint32_t code) {
    if (!FlatRead32(font + 0x30)) {
        if (int32_t(code) <= 0x0F)
            return 2;

        if (int32_t(code) <= 0x7F)
            return 1;
    }

    return GlyphNarrow(font, GlyphIndex(map, code)) == 0 ? 2 : 1;
}

uint32_t TextColumns(uint32_t text) {
    const uint32_t font = FlatRead32(kFontWork);
    const uint16_t* map = GlyphMap();
    const uint8_t* p = GuestFlat::Host(text);
    uint32_t columns = 0;

    while (const uint32_t code = Utf8Next(p))
        if (code != '\n')
            columns += Columns(font, map, code);

    return columns;
}

uint32_t TextAfterColumns(uint32_t text, int32_t limit) {
    const uint32_t font = FlatRead32(kFontWork);
    const uint16_t* map = GlyphMap();
    const uint8_t* start = GuestFlat::Host(text);
    const uint8_t* p = start;
    int32_t columns = 0;

    while (columns < limit) {
        const uint32_t code = Utf8Next(p);

        if (!code)
            return 0;

        if (code != '\n')
            columns += int32_t(Columns(font, map, code));
    }

    return text + uint32_t(p - start);
}

uint32_t GlyphColumns(uint32_t text) {
    const uint32_t font = FlatRead32(kFontWork);
    const uint8_t* p = GuestFlat::Host(text);
    return GlyphNarrow(font, GlyphIndex(GlyphMap(), Utf8Next(p))) == 1 ? 1 : 2;
}

// 0x8005BB58: the glyph's quad into the next record of the bank (+0x50) the
// font fills (84 bytes from +0x54 + bank * 0x15000: four corners of x, y and
// z, their texture coordinates from the glyph's 32-pixel cell in a 16-wide
// sheet, the colour +0x15078), the record's number on the bank's draw stack
// (+0x15094 count, +0x15098 slots) and one more queued (+0x1505C). A glyph
// joins the font's list of glyphs in use (+0x160A0, +0x16098 of +0x1609C)
// first; without room there nothing is drawn.
void PutGlyph(uint32_t font, uint32_t x, uint32_t y, uint32_t index) {
    const uint32_t queued = FlatRead32(font + 0x1505C);

    if (queued >= FlatRead32(font + 0x15058))
        return;

    const int32_t used = int32_t(FlatRead32(font + 0x16098));
    int32_t slot = 0;

    while (slot < used && FlatRead16(font + 0x160A0 + uint32_t(slot) * 2) != (index & 0xFFFF))
        ++slot;

    // A language's font has every glyph in its atlas; a screen of its text
    // can outgrow the list.
    if (!languageFont && (slot == used || used <= 0)) {
        if (used >= int32_t(FlatRead32(font + 0x1609C)))
            return;

        FlatWrite16(font + 0x160A0 + uint32_t(used) * 2, uint16_t(index));
        FlatWrite32(font + 0x16098, uint32_t(used + 1));
    }

    const uint32_t record = font + FlatRead32(font + 0x50) * 0x15000 + queued * 84 + 84;
    const float cell = FlatReadFloat32(0x807981E0), z = FlatReadFloat32(0x807981E4), scale = FlatReadFloat32(0x807981E8);
    const float left = float(int32_t(x)), top = float(int32_t(y));
    const float right = float(int32_t(x + FlatRead32(font + 0x15060))), bottom = float(int32_t(y + FlatRead32(font + 0x15064)));
    float u = float((index & 0xF) << 5) * scale, v = float((index >> 4) << 5) * scale, u1 = u + cell, v1 = v + cell;

    if (languageFont) {
        uint32_t column = 0, row = 0;
        LanguagePack::GlyphCell(index, languageFont->width, column, row);
        const float width = 32.0f / float(languageFont->width), height = 32.0f / float(languageFont->height);
        u = float(column) * width;
        v = float(row) * height;
        u1 = u + width;
        v1 = v + height;
    }

    const float corners[4][4]{{left, top, u, v}, {right, top, u1, v}, {right, bottom, u1, v1}, {left, bottom, u, v1}};

    for (uint32_t i = 0; i < 4; ++i) {
        FlatWriteFloat32(record + i * 12, corners[i][0]);
        FlatWriteFloat32(record + i * 12 + 4, corners[i][1]);
        FlatWriteFloat32(record + i * 12 + 8, z);
        FlatWriteFloat32(record + 48 + i * 8, corners[i][2]);
        FlatWriteFloat32(record + 52 + i * 8, corners[i][3]);
    }

    FlatWrite32(record + 80, FlatRead32(font + 0x15078));
    const uint32_t bank = FlatRead32(font + 0x50);
    const int32_t stacked = int16_t(FlatRead16(font + 0x15094 + bank * 2));
    FlatWrite16(font + 0x15098 + bank * 0x800 + uint32_t(stacked) * 2, uint16_t(queued));
    FlatWrite16(font + 0x15094 + bank * 2, uint16_t(stacked + 1));
    FlatWrite32(font + 0x1505C, queued + 1);
}

// `index` starts as the caller's r29: with the font's +0x30 clear the
// original draws an ASCII character with the glyph looked up last (that
// register), a slip kept here.
void PutsText(uint32_t text, uint32_t index) {
    const uint32_t font = FlatRead32(kFontWork);
    const uint32_t lineX = FlatRead32(font + 0x15068);
    const uint16_t* map = GlyphMap();
    const uint8_t* p = GuestFlat::Host(text);

    while (const uint32_t code = Utf8Next(p)) {
        uint32_t shift = 1;

        if (code == '\n') {
            FlatWrite32(font + 0x15068, lineX);
            FlatWrite32(font + 0x1506C, FlatRead32(font + 0x1506C) + FlatRead32(font + 0x15060));
            continue;
        }

        if (code != ' ') {
            bool draw = true;

            if (!FlatRead32(font + 0x30) && code <= 0x7F) {
                shift = code <= 0x0F ? 0 : 1;
            } else {
                index = GlyphIndex(map, code);
                shift = GlyphNarrow(font, index);

                if (index >= (languageFont ? kTableGlyphs + uint32_t(languageFont->glyphs->size()) : FlatRead32(font + 0x1C)))
                    draw = false;
                else if (FlatRead32(font + 0x1505C) >= FlatRead32(font + 0x15058))
                    return;
            }

            if (draw) {
                PutGlyph(font, FlatRead32(font + 0x15068), FlatRead32(font + 0x1506C), index);
                FlatWrite32(font + 0x1505C, FlatRead32(font + 0x1505C) + 1);
            }
        }

        // srw: shifts of 32 to 63 leave 0.
        const uint32_t width = FlatRead32(font + 0x15060);
        FlatWrite32(font + 0x15068, FlatRead32(font + 0x15068) + ((shift & 63) < 32 ? width >> (shift & 63) : 0));
    }
}

// 0x8005BEA4: the bytes of the character at p: 1 for a single byte, 2 or 3
// for a whole UTF-8 sequence, 0 for a broken or cut one.
uint32_t Utf8Size(const uint8_t* p) {
    const uint32_t lead = p[0];
    const auto follows = [](uint8_t c) { return uint32_t(c) - 0x80 < 0x40; };

    if (lead < 0x80)
        return 1;

    if (lead - 0xC0 < 0x20)
        return follows(p[1]) ? 2 : 0;

    if (lead - 0xE0 < 0x10)
        return follows(p[1]) && follows(p[2]) ? 3 : 0;

    return 0;
}

// 0x8005B994 flKnjMsgNum: the characters of a text, newlines not counted.
int32_t Characters(const uint8_t* p) {
    int32_t count = 0;

    while (const uint32_t code = Utf8Next(p))
        if (code != '\n')
            ++count;

    return count;
}

// The text after its first `count` characters (newlines not counted), or
// nullptr if it has fewer.
const uint8_t* AfterCharacters(const uint8_t* p, int32_t count) {
    for (int32_t seen = 0; seen < count;) {
        const uint32_t code = Utf8Next(p);

        if (!code)
            return nullptr;

        if (code != '\n')
            ++seen;
    }

    return p;
}

// The font's pen (0x8005B780 flfntSetPos) and colour (0x8005B804
// flfntSetColor: one of the 16 colours at 0x8058BB90); without a font work
// neither does anything.
void SetPen(int32_t x, int32_t y) {
    if (const uint32_t font = FlatRead32(kFontWork)) {
        FlatWrite32(font + 0x15068, uint32_t(x));
        FlatWrite32(font + 0x1506C, uint32_t(y));
    }
}

void SetColour(int32_t colour) {
    if (const uint32_t font = FlatRead32(kFontWork); font && colour >= 0 && colour < 16)
        FlatWrite32(font + 0x15078, FlatRead32(0x8058BB90 + uint32_t(colour) * 4));
}

// 0x8005B7A4 flfntGetPosX and 0x8005B75C flfntGetSizeY (0 without a font).
int32_t PenX() {
    const uint32_t font = FlatRead32(kFontWork);
    return font ? int16_t(FlatRead32(font + 0x15068)) : 0;
}

int32_t LineHeight() {
    const uint32_t font = FlatRead32(kFontWork);
    return font ? int16_t(FlatRead32(font + 0x15064)) : 0;
}

// atoi (0x80461D34) of a colour code's two characters.
int32_t ColourNumber(const uint8_t* digits) {
    int32_t i = 0, sign = 1, value = 0;

    while (i < 2 && (digits[i] == ' ' || (digits[i] >= '\t' && digits[i] <= '\r')))
        ++i;

    if (i < 2 && (digits[i] == '-' || digits[i] == '+'))
        sign = digits[i++] == '-' ? -1 : 1;

    for (; i < 2 && digits[i] >= '0' && digits[i] <= '9'; ++i)
        value = value * 10 + (digits[i] - '0');

    return sign * value;
}

// FontTypeText (0x8005CAC8): a dialogue's text as its typewriter has revealed
// it, `count` characters, from x, y in colour `colour` (a "~C" and two digits
// in the text change it, a newline goes down a line). It plays the typing
// sound (sysSE_req 0x21) when the count changed since the last call, and
// answers 1 once everything shows (or there is nothing), else 0.
//
// The original measured the revealed part with flKnjMsgNumPtr, which counts
// display columns, from a count of characters. Every European glyph takes one
// column, but an imported language's wide glyphs (Chinese, Japanese) take
// two, so only half of such a text ever showed (issue #29). Here the revealed
// part is `count` characters. The original also copied the text into a
// 304-byte buffer and each line into a 256-byte one, which a long translated
// text (3 bytes a character) overruns; this reads the text in place and draws
// a long line in pieces. A single-byte character followed by a multi-byte
// one is copied with it, as the original does: the multi-byte one can show a
// step early.
uint32_t TypeText(CpuContext* cpu) {
    const int32_t x = int32_t(cpu->gpr[3]), colour = int16_t(cpu->gpr[5]);
    int32_t y = int32_t(cpu->gpr[4]), count = int32_t(cpu->gpr[6]);
    const uint32_t text = cpu->gpr[7];

    if (!TextColumns(text))
        return 1;

    const uint8_t* const start = GuestFlat::Host(text);
    const int32_t total = Characters(start);

    if (!total)
        return 1;

    if (!count)
        return 0;

    count = std::min(count, total);
    const uint8_t* const end = AfterCharacters(start, count);

    if (!end)
        return 1;

    constexpr uint32_t kShown = 0x80796DA0, kShownBefore = 0x80796DA2; // s16 each
    FlatWrite16(kShownBefore, FlatRead16(kShown));
    SetPen(x, y);
    SetColour(colour);
    const int32_t lineHeight = LineHeight();

    // The line so far, in the frame: flfntFontPuts (0x8005BAB4) takes a guest
    // text. It reads r29 as the glyph to start from (see PutsText), which in
    // the original is 0x80000000 here.
    constexpr uint32_t kLine = 0x200;
    GuestFrame frame(cpu, kLine + 0x20);
    GuestCall call{cpu};
    const uint32_t line = frame[0x10];
    uint32_t length = 0;

    const auto flush = [&] {
        if (!length)
            return false;

        MemoryInline::FlatWrite8(line + length, 0);
        cpu->gpr[29] = 0x80000000u;
        call(0x8005BAB4, {line});
        length = 0;
        return true;
    };

    const auto copy = [&](const uint8_t*& p, uint32_t bytes) {
        // A line longer than the buffer: draw what it holds and go on from the
        // pen, as after a colour change.
        if (length + bytes >= kLine && flush())
            SetPen(PenX(), y);

        for (uint32_t i = 0; i < bytes; ++i)
            MemoryInline::FlatWrite8(line + length++, *p++);
    };

    const auto newline = [&](const uint8_t*& p) {
        ++p;
        flush();
        y += lineHeight;
        SetPen(x, y);
    };

    for (const uint8_t* p = start; p < end;) {
        if (const uint32_t bytes = Utf8Size(p); bytes > 1) {
            copy(p, bytes);
            continue;
        }

        if (const uint32_t next = Utf8Size(p + 1); next > 1) {
            if (*p == '\n') {
                newline(p);
            } else {
                copy(p, 1);
                copy(p, next);
            }

            continue;
        }

        if (p[0] == '~' && p[1] == 'C') {
            const uint8_t digits[2] = {p[2], p[3]};
            p += 4;

            if (flush())
                SetPen(PenX(), y);

            SetColour(ColourNumber(digits));
        } else if (*p == '\n') {
            newline(p);
        } else {
            copy(p, 1);
        }
    }

    flush();
    FlatWrite16(kShown, uint16_t(count));

    if (int16_t(count) != int16_t(FlatRead16(kShownBefore)))
        call(0x800DBC94, {0x21}); // sysSE_req: the typing sound

    return count < total ? 0 : 1;
}

[[maybe_unused]] void GlyphIndexPort(CpuContext* cpu) {
    cpu->gpr[3] = GlyphIndex(GlyphMap(), cpu->gpr[3]);
}

[[maybe_unused]] void TextColumnsPort(CpuContext* cpu) {
    cpu->gpr[3] = TextColumns(cpu->gpr[3]);
}

[[maybe_unused]] void TextAfterColumnsPort(CpuContext* cpu) {
    cpu->gpr[3] = TextAfterColumns(cpu->gpr[3], int32_t(cpu->gpr[4]));
}

[[maybe_unused]] void GlyphColumnsPort(CpuContext* cpu) {
    cpu->gpr[3] = GlyphColumns(cpu->gpr[3]);
}

[[maybe_unused]] void PutsTextPort(CpuContext* cpu) {
    PutsText(cpu->gpr[3], cpu->gpr[29]);
}

} // namespace

// Precise natives: translated callers call them directly.
extern "C" void MH3_FontGlyphIndex(CpuContext* ctx) {
#ifdef MH3_DEVELOPMENT
    if (PortCheck::RunPurePrecise("FontGlyphIndex", ctx->gpr[1], PortCheck::Returns::Gpr3, func_8005BF84, GlyphIndexPort)) [[unlikely]]
        return;
#endif
    ctx->gpr[3] = GlyphIndex(GlyphMap(), ctx->gpr[3]);
}
REGISTER_NATIVE_FUNCTION_AS(0x8005BF84, MH3_FontGlyphIndex, "FontGlyphIndex");

extern "C" void MH3_FontTextColumns(CpuContext* ctx) {
#ifdef MH3_DEVELOPMENT
    if (PortCheck::RunPurePrecise("FontTextColumns", ctx->gpr[1], PortCheck::Returns::Gpr3, func_8005B83C, TextColumnsPort)) [[unlikely]]
        return;
#endif
    ctx->gpr[3] = TextColumns(ctx->gpr[3]);
}
REGISTER_NATIVE_FUNCTION_AS(0x8005B83C, MH3_FontTextColumns, "FontTextColumns");

extern "C" void MH3_FlKnjMsgNumPtr(CpuContext* ctx) {
#ifdef MH3_DEVELOPMENT
    if (PortCheck::RunPurePrecise("flKnjMsgNumPtr", ctx->gpr[1], PortCheck::Returns::Gpr3, func_8005B8DC, TextAfterColumnsPort)) [[unlikely]]
        return;
#endif
    ctx->gpr[3] = TextAfterColumns(ctx->gpr[3], int32_t(ctx->gpr[4]));
}
REGISTER_NATIVE_FUNCTION_AS(0x8005B8DC, MH3_FlKnjMsgNumPtr, "flKnjMsgNumPtr");

extern "C" void MH3_FontGlyphColumns(CpuContext* ctx) {
#ifdef MH3_DEVELOPMENT
    if (PortCheck::RunPurePrecise("FontGlyphColumns", ctx->gpr[1], PortCheck::Returns::Gpr3, func_8005BFCC, GlyphColumnsPort)) [[unlikely]]
        return;
#endif
    ctx->gpr[3] = GlyphColumns(ctx->gpr[3]);
}
REGISTER_NATIVE_FUNCTION_AS(0x8005BFCC, MH3_FontGlyphColumns, "FontGlyphColumns");

extern "C" void MH3_FontPutsText(CpuContext* ctx) {
#ifdef MH3_DEVELOPMENT
    if (PortCheck::RunPrecise("FontPutsText", ctx->gpr[1], func_8005C040, PutsTextPort)) [[unlikely]]
        return;
#endif
    PutsText(ctx->gpr[3], ctx->gpr[29]);
}
REGISTER_NATIVE_FUNCTION_AS(0x8005C040, MH3_FontPutsText, "FontPutsText");

// The typewriter's text: a C port (TypeText), not checked against the
// original, which shows only half of a text in wide glyphs.
extern "C" void MH3_FontTypeText(CpuContext* ctx) {
    const uint32_t result = TypeText(ctx);
    ctx->gpr[3] = result;
}
REGISTER_NATIVE_FUNCTION_AS(0x8005CAC8, MH3_FontTypeText, "FontTypeText");
