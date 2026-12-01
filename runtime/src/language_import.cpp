// Language import (language_import.h): makes language packs from the Japanese
// disc or from a translation file.
//
// A catalogue lists every text of the English game, each under a key:
// archive.entry.word for a string reference of data00, 10, 11, 20, the
// demo_data menus (word of the overlay) and the system messages,
// quest00.entry.field for a quest's text fields. A translation gives keys new
// text; the rest stays English. Packs need glyphs for what the European font
// lacks (228 characters): the Japanese disc's font, or a TrueType or OpenType
// font named by the translation.
#include "language_import.h"
#include "disc_image.h"
#include "fs_status.h"
#include "language_pack.h"
#include "rom_image.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <unordered_map>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "../../stb_truetype.h"
#pragma clang diagnostic pop

namespace LanguageImport {
namespace {
using namespace LanguagePack;

constexpr uint32_t kCell = 32;
constexpr uint32_t kAtlasWidth = 2048;
constexpr uint32_t kEuropeanGlyphTable = 0x80580818, kEuropeanGlyphs = 228;

// main.dol's message arrays, English: the disc and controller messages, the
// save check's at boot.
struct MessageTable {
    uint32_t slots, count;
};

constexpr MessageTable kMessages[]{{0x80608928, 24}, {0x8060AEB0, 9}};

// main.dol's texts reached by plain pointers in its data (issue #30), as
// main.2.N: the English names of the Chief's son, the Veggie Elder, Cha-Cha
// and the lost Shakalaka kid, and the 【Yes】 and 【No】 of Cha-Cha's choices.
constexpr uint32_t kExecutableTextsEntry = std::size(kMessages);
constexpr uint32_t kExecutableTexts[]{0x8060DE98, 0x8060DEA4, 0x807960C0, 0x8060DEB8, 0x8060DECC, 0x8060DED8};

// A Japanese glyph (20 by 20) keeps its share of the 24-pixel quad a 32-pixel
// cell fills.
constexpr uint32_t kGlyphSize = 27;

uint32_t Word(std::span<const uint8_t> data, size_t at) {
    if (at + 4 > data.size())
        return 0;

    return uint32_t(data[at]) << 24 | uint32_t(data[at + 1]) << 16 | uint32_t(data[at + 2]) << 8 | data[at + 3];
}

std::string TextAt(std::span<const uint8_t> data, size_t at) {
    size_t end = at;

    while (end < data.size() && data[end])
        ++end;

    return std::string(data.begin() + std::min(at, data.size()), data.begin() + end);
}

using Bytes = std::vector<uint8_t>;

// A text of the game.
struct Item {
    uint32_t file, entry, word; // the word, or a quest field's number
    std::string english;
    uint32_t offset = 0, bytes = 0; // a quest field

    // More pointers to the same text, patched with it: module words, or
    // main.dol addresses.
    std::vector<uint32_t> also;
};

std::string Key(uint32_t file, uint32_t entry, uint32_t word) {
    static constexpr const char* kNames[kFileCount]{"data00", "data10", "data11", "data20", "demo_data", "main", "quest00", "quest01", "quest03", "quest_data", "com_data", "net_data"};
    return std::string(kNames[file]) + "." + std::to_string(entry) + "." + std::to_string(word);
}

// The words of an archive's entry that hold string offsets.
using Words = std::vector<uint32_t>;

Words TableWords(std::span<const uint8_t> entry) {
    Words words;
    const uint32_t first = Word(entry, 0);

    for (uint32_t i = 0; i < first / 8; ++i) {
        const uint32_t table = Word(entry, i * 8), count = Word(entry, i * 8 + 4);

        for (uint32_t k = 0; k < count; ++k)
            words.push_back(table / 4 + k);
    }

    return words;
}

Words RowWords(std::span<const uint8_t> entry, uint32_t width) {
    Words words;

    for (uint32_t i = 0; i < Word(entry, 0) * width; ++i)
        words.push_back(1 + i);

    return words;
}

// data10 and 11's talk: 64 groups of five (table, count) pairs.
Words TalkWords(std::span<const uint8_t> entry) {
    Words words;

    for (uint32_t i = 0; i < 64; ++i) {
        const uint32_t group = Word(entry, i * 4);

        if (!group)
            continue;

        for (uint32_t pair = 0; pair < 5; ++pair) {
            const uint32_t table = Word(entry, group + pair * 8), count = Word(entry, group + pair * 8 + 4);

            for (uint32_t k = 0; table && k < count; ++k)
                words.push_back(table / 4 + k);
        }
    }

    return words;
}

// data20: {u32 id, u32 text}.
Words PairWords(std::span<const uint8_t> entry) {
    Words words;
    const uint32_t count = Word(entry, 4) / 8;

    for (uint32_t k = 0; k < count; ++k)
        words.push_back(1 + k * 2);

    return words;
}

// Quest records: the text fields' offsets on the European disc, the Japanese
// disc's, and the widest the European field may be.
struct QuestField {
    uint32_t europe, japan, width;
};

constexpr QuestField kQuestFields[]{
    {0x000, 0x000, 0x2C}, {0x02E, 0x020, 0x5C}, {0x08C, 0x060, 0x29}, {0x0B5, 0x07C, 0x29}, {0x0DE, 0x098, 0x2F}, {0x13C, 0x0D8, 0x5E}, {0x19A, 0x118, 0x2F}, {0x1C9, 0x138, 0x180},
};

std::vector<std::pair<uint32_t, uint32_t>> Entries(const Bytes& file) {
    std::vector<std::pair<uint32_t, uint32_t>> list;

    if (file.size() < 8 || std::memcmp(file.data(), "OMOM", 4))
        return list;

    for (uint32_t i = 0; i < Word(file, 4); ++i)
        list.push_back({Word(file, 8 + i * 8), Word(file, 12 + i * 8)});

    return list;
}

// An overlay: its pointer slots, from the ADDR32 relocations, and its exports.
struct Overlay {
    Bytes data;
    std::unordered_map<uint32_t, uint32_t> slots;
    std::vector<std::pair<uint32_t, std::string>> symbols; // file offset, name, in order
};

Overlay ParseOverlay(Bytes data) {
    Overlay overlay;
    overlay.data = std::move(data);
    const std::span<const uint8_t> d = overlay.data;
    const uint32_t sectionCount = Word(d, 8), sections = Word(d, 12);
    const auto section = [&](uint32_t index) { return index < sectionCount ? Word(d, sections + index * 8) : 0; };
    const uint32_t internal = Word(d, 0x30), internalBytes = Word(d, 0x34);

    for (uint32_t i = 0; i + 12 <= internalBytes; i += 12) {
        const uint32_t info = Word(d, internal + i + 4), start = section(info >> 8);

        if (start && (info & 255) == 1)
            overlay.slots[Word(d, internal + i)] = start + Word(d, internal + i + 8);
    }

    const uint32_t exports = Word(d, 0x40), exportBytes = Word(d, 0x44), names = Word(d, 0x48);

    for (uint32_t i = 0; i + 16 <= exportBytes; i += 16) {
        const uint32_t start = section(Word(d, exports + i + 8));

        if (start)
            overlay.symbols.push_back({start + Word(d, exports + i + 4), TextAt(d, names + Word(d, exports + i))});
    }

    std::sort(overlay.symbols.begin(), overlay.symbols.end());
    return overlay;
}

// Whether a module's string is text to translate: two letters in a row, no
// Japanese (the European modules keep a few unused Japanese strings) and not
// a name or a path (no space, a '/', '_' or '.').
bool Translatable(std::string_view text) {
    const auto letter = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
    bool letters = false;

    for (size_t i = 0; i < text.size(); ++i) {
        if (uint8_t(text[i]) >= 0xE3 && uint8_t(text[i]) <= 0xE9)
            return false;

        letters |= i + 1 < text.size() && letter(text[i]) && letter(text[i + 1]);
    }

    if (text.find_first_of(" \n") == std::string_view::npos && text.find_first_of("/_.") != std::string_view::npos)
        return false;

    return letters;
}

// Whether a module's data holds a whole string at `at`.
bool StringAt(std::span<const uint8_t> data, uint32_t at) {
    if (at >= data.size() || (at && data[at - 1]))
        return false;

    size_t end = at;

    while (end < data.size() && data[end]) {
        if (data[end] < 0x20 && data[end] != '\n')
            return false;

        ++end;
    }

    return end < data.size() && end > at;
}

using Range = std::pair<uint32_t, uint32_t>;

// A module's English texts and the pointers (slots) to each. The language
// tables give most: six pointers in a row, English twice then French,
// German, Italian and Spanish, to a table of text pointers each or to one text
// each. The ranges (file offsets) hold English reached some other way.
std::map<uint32_t, std::vector<uint32_t>> EnglishTexts(const Overlay& overlay, std::span<const Range> ranges) {
    const std::span<const uint8_t> d = overlay.data;
    std::map<uint32_t, std::vector<uint32_t>> pointers; // text -> slots
    std::set<uint32_t> english;

    for (const auto& [slot, target] : overlay.slots)
        pointers[target].push_back(slot);

    const auto target = [&](uint32_t slot) -> std::optional<uint32_t> {
        const auto found = overlay.slots.find(slot);
        return found == overlay.slots.end() ? std::nullopt : std::optional(found->second);
    };

    for (const auto& [slot, first] : overlay.slots) {
        std::optional<uint32_t> group[6];

        for (uint32_t k = 0; k < 6; ++k)
            group[k] = target(slot + k * 4);

        // A group starts where the pointer before is not English too.
        if (std::any_of(std::begin(group), std::end(group), [](const auto& t) { return !t; }) || *group[0] != *group[1] || target(slot - 4) == group[0])
            continue;

        if (std::all_of(std::begin(group), std::end(group), [&](const auto& t) { return overlay.slots.contains(*t); })) {
            std::set<uint32_t> starts;

            for (const auto& t : group)
                starts.insert(*t);

            for (uint32_t k = *group[0]; overlay.slots.contains(k) && StringAt(d, overlay.slots.at(k)) && (k == *group[0] || !starts.contains(k)); k += 4)
                english.insert(overlay.slots.at(k));
        } else if (std::all_of(std::begin(group), std::end(group), [&](const auto& t) { return StringAt(d, *t); })) {
            english.insert(*group[0]);
        }
    }

    for (const auto& [text, slots] : pointers)
        for (const auto& [from, to] : ranges)
            if (text >= from && text < to && StringAt(d, text))
                english.insert(text);

    std::map<uint32_t, std::vector<uint32_t>> texts;

    for (const uint32_t text : english)
        if (Translatable(TextAt(d, text))) {
            auto& slots = texts[text] = pointers[text];
            std::sort(slots.begin(), slots.end());
        }

    return texts;
}

// The modules whose English the catalogue takes this way.
struct ModuleTexts {
    uint32_t file;
    std::span<const Range> ranges;
};

constexpr Range kDemoRanges[]{{0x2ABF0, 0x2ACE0}};  // the Arena menu's help
constexpr Range kComRanges[]{{0x45B68, 0x46990}};   // its messages (only English)
constexpr Range kNetRanges[]{{0x062F0, 0x07700}};   // its messages, then Spanish
const ModuleTexts kModuleTexts[]{{kDemoData, kDemoRanges}, {kQuestData, {}}, {kComData, kComRanges}, {kNetData, kNetRanges}};

// main.dol: guest address to file offset.
struct Executable {
    Bytes data;

    size_t Offset(uint32_t address) const {
        const std::span<const uint8_t> d = data;

        for (uint32_t i = 0; i < 18; ++i) {
            const uint32_t at = Word(d, 0x48 + i * 4), size = Word(d, 0x90 + i * 4);

            if (size && address >= at && address - at < size)
                return Word(d, i * 4) + (address - at);
        }

        return data.size();
    }

    uint32_t Pointer(uint32_t address) const {
        return Word(data, Offset(address));
    }

    // The data sections' words holding `value`, by address.
    std::vector<uint32_t> WordsEqualTo(uint32_t value) const {
        const std::span<const uint8_t> d = data;
        std::vector<uint32_t> found;

        for (uint32_t i = 7; i < 18; ++i) {
            const uint32_t from = Word(d, i * 4), at = Word(d, 0x48 + i * 4), size = Word(d, 0x90 + i * 4);

            for (uint32_t k = 0; size && k + 4 <= size && from + k + 4 <= d.size(); k += 4)
                if (Word(d, from + k) == value)
                    found.push_back(at + k);
        }

        return found;
    }
};

Status ReadExecutable(const std::filesystem::path& gameData, Executable& out) {
    std::ifstream file(gameData / "sys/main.dol", std::ios::binary);

    if (!file)
        return Status::Error("Cannot read the game's executable");

    out.data.assign(std::istreambuf_iterator<char>(file), {});
    return {};
}

// Every text of the English game.
Status Catalogue(DiscImage& disc, const Executable& executable, std::vector<Item>& items) {
    const auto archive = [&](uint32_t file, const std::function<Words(uint32_t, std::span<const uint8_t>)>& words) {
        const Bytes bytes = disc.ReadFile(kFileNames[file]);
        const auto entries = Entries(bytes);

        for (uint32_t e = 0; e < entries.size(); ++e) {
            const std::span<const uint8_t> entry(bytes.data() + entries[e].first, entries[e].second);

            for (const uint32_t word : words(e, entry))
                if (const uint32_t reference = Word(entry, word * 4); reference)
                    items.push_back({file, e, word, TextAt(entry, reference)});
        }
    };

    archive(kData00, [](uint32_t, std::span<const uint8_t> entry) { return TableWords(entry); });

    for (const uint32_t file : {kData10, kData11})
        archive(file, [](uint32_t e, std::span<const uint8_t> entry) { return e == 0 ? RowWords(entry, 3) : e == 2 ? RowWords(entry, 7) : e == 3 ? TalkWords(entry) : TableWords(entry); });

    archive(kData20, [](uint32_t, std::span<const uint8_t> entry) { return PairWords(entry); });
    const Overlay demo = ParseOverlay(disc.ReadFile(kFileNames[kDemoData]));

    for (size_t s = 0; s < demo.symbols.size(); ++s) {
        const auto& [at, name] = demo.symbols[s];

        if (!name.ends_with("_eng") || !demo.slots.contains(at))
            continue;

        const uint32_t end = s + 1 < demo.symbols.size() ? demo.symbols[s + 1].first : at + 4;

        for (uint32_t slot = at; slot < end && demo.slots.contains(slot); slot += 4)
            items.push_back({kDemoData, 0, slot / 4, TextAt(demo.data, demo.slots.at(slot))});
    }

    // The rest of demo_data's English, and quest_data's, com_data's and
    // net_data's (issue #30): one key a text, at its lowest pointer, the other
    // pointers to it patched with it. A demo_data text that already has a key
    // gets its other pointers.
    std::map<uint32_t, size_t> demoItems; // slot -> item

    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].file == kDemoData)
            demoItems[items[i].word * 4] = i;

    for (const auto& module : kModuleTexts) {
        const Overlay overlay = module.file == kDemoData ? demo : ParseOverlay(disc.ReadFile(kFileNames[module.file]));

        for (const auto& [text, slots] : EnglishTexts(overlay, module.ranges)) {
            std::vector<uint32_t> words;
            size_t keyed = items.size();

            for (const uint32_t slot : slots)
                if (const auto found = demoItems.find(slot); module.file == kDemoData && found != demoItems.end())
                    keyed = std::min(keyed, found->second);
                else
                    words.push_back(slot / 4);

            if (keyed < items.size()) {
                items[keyed].also.insert(items[keyed].also.end(), words.begin(), words.end());
                continue;
            }

            items.push_back({module.file, 0, words.front(), TextAt(overlay.data, text)});
            items.back().also.assign(words.begin() + 1, words.end());
        }
    }

    for (uint32_t table = 0; table < std::size(kMessages); ++table)
        for (uint32_t i = 0; i < kMessages[table].count; ++i)
            items.push_back({kExecutable, table, i, TextAt(executable.data, executable.Offset(executable.Pointer(kMessages[table].slots + i * 4)))});

    // main.dol's names of the people met outside the village, and Cha-Cha's
    // choices (main.2.N): every data word pointing to one is patched.
    for (uint32_t i = 0; i < std::size(kExecutableTexts); ++i) {
        const std::vector<uint32_t> slots = executable.WordsEqualTo(kExecutableTexts[i]);

        if (slots.empty())
            continue;

        items.push_back({kExecutable, kExecutableTextsEntry, i, TextAt(executable.data, executable.Offset(kExecutableTexts[i]))});
        items.back().also = slots;
    }

    for (const uint32_t file : {kQuest00, kQuest01, kQuest03}) {
        const Bytes bytes = disc.ReadFile(kFileNames[file]);
        const auto entries = Entries(bytes);

        for (uint32_t e = 0; e < entries.size(); ++e) {
            const std::span<const uint8_t> record(bytes.data() + entries[e].first, entries[e].second);

            for (uint32_t f = 0; f < std::size(kQuestFields); ++f) {
                const auto& field = kQuestFields[f];
                const std::string text = TextAt(record, field.europe);

                // Up to whatever follows the field's zeros.
                uint32_t room = uint32_t(text.size());

                while (room < field.width && field.europe + room < record.size() && !record[field.europe + room])
                    ++room;

                Item item{file, e, f, text};
                item.offset = field.europe;
                item.bytes = room;
                items.push_back(std::move(item));
            }
        }
    }

    return {};
}

void PutUtf8(std::string& out, uint32_t code) {
    if (code < 0x80)
        out += char(code);
    else if (code < 0x800) {
        out += char(0xC0 | code >> 6);
        out += char(0x80 | (code & 0x3F));
    } else {
        out += char(0xE0 | code >> 12);
        out += char(0x80 | (code >> 6 & 0x3F));
        out += char(0x80 | (code & 0x3F));
    }
}

// The characters of a UTF-8 text, as the game's reader takes them (up to 3 bytes).
bool Characters(const std::string& text, std::set<uint32_t>& codes) {
    for (size_t i = 0; i < text.size();) {
        const uint8_t lead = uint8_t(text[i]);
        const uint32_t length = lead < 0x80 ? 1 : lead - 0xC0u < 0x20 ? 2 : lead - 0xE0u < 0x10 ? 3 : 0;

        if (!length || i + length > text.size())
            return false;

        uint32_t code = length == 1 ? lead : lead & (length == 2 ? 0x1F : 0x0F);

        for (uint32_t k = 1; k < length; ++k) {
            const uint8_t next = uint8_t(text[i + k]);

            if ((next & 0xC0) != 0x80)
                return false;

            code = code << 6 | (next & 0x3F);
        }

        if (code >= 0x20 || code == '\n' || code == '\t')
            codes.insert(code);

        i += length;
    }

    return true;
}

constexpr uint16_t kJis[]{
#include "language_jis.inc"
};

// Shift-JIS to UTF-8, control codes kept.
std::string FromShiftJis(std::span<const uint8_t> text) {
    std::string out;

    for (size_t i = 0; i < text.size(); ++i) {
        const uint32_t lead = text[i];

        if (lead < 0x80) {
            out += char(lead);
            continue;
        }

        if (lead >= 0xA1 && lead <= 0xDF) {
            // The text's only half-width katakana is the dot, as an ellipsis.
            PutUtf8(out, lead == 0xA5 ? 0x30FB : 0xFF61 + lead - 0xA1);
            continue;
        }

        if (i + 1 >= text.size())
            break;

        const uint32_t trail = text[++i];
        const uint32_t row = ((lead < 0xE0 ? lead - 0x81 : lead - 0xC1) << 1) + (trail >= 0x9F ? 1 : 0);
        const uint32_t cell = trail >= 0x9F ? trail - 0x9F : trail - 0x40 - (trail > 0x7F ? 1 : 0);
        const uint32_t code = row < 94 && cell < 94 ? kJis[row * 94 + cell] : 0;
        PutUtf8(out, code ? code : '?');
    }

    return out;
}

class Atlas {
  public:
    explicit Atlas(uint32_t glyphs) {
        // The European font's 16 by 16 cells; new glyphs beside them, then below.
        const uint32_t columns = kAtlasWidth / kCell, beside = (columns - 16) * 16;
        const uint32_t rows = 16 + (glyphs > beside ? (glyphs - beside + columns - 1) / columns : 0);
        height = 512;

        while (height < rows * kCell)
            height *= 2;

        pixels.assign(size_t(kAtlasWidth) * height / 2, 0);
    }

    uint32_t Height() const { return height; }
    Bytes&& Take() { return std::move(pixels); }

    // I4: tiles of 8 by 8, 4 bytes a row, the high nibble first.
    void Put(uint32_t x, uint32_t y, uint8_t value) {
        const size_t tile = size_t(y / 8) * (kAtlasWidth / 8) + x / 8;
        uint8_t& byte = pixels[tile * 32 + (y % 8) * 4 + (x % 8) / 2];
        byte = x & 1 ? (byte & 0xF0) | (value >> 4) : (byte & 0x0F) | (value & 0xF0);
    }

  private:
    uint32_t height = 0;
    Bytes pixels;
};

// A cell's coverage, 0..255, for a character.
using Rasterise = std::function<bool(uint32_t code, uint8_t* cell)>;

// The Japanese font: 20 by 20 pixels, 2 bits each, 100 bytes a glyph, by JIS cell.
Rasterise JapaneseFont(const Bytes& font) {
    auto cells = std::make_shared<std::unordered_map<uint32_t, uint32_t>>();

    for (uint32_t i = 94 * 84; i-- > 0;)
        if (kJis[i])
            (*cells)[kJis[i]] = i;

    return [&font, cells](uint32_t code, uint8_t* cell) {
        const auto found = cells->find(code);

        if (found == cells->end() || (found->second + 1) * 100 > font.size())
            return false;

        const uint8_t* glyph = font.data() + found->second * 100;
        const auto source = [&](int x, int y) -> float {
            x = std::clamp(x, 0, 19);
            y = std::clamp(y, 0, 19);
            const uint8_t byte = glyph[y * 5 + x / 4];
            return float((byte >> (6 - (x % 4) * 2)) & 3) / 3.f;
        };

        const uint32_t margin = (kCell - kGlyphSize) / 2;

        for (uint32_t y = 0; y < kGlyphSize; ++y)
            for (uint32_t x = 0; x < kGlyphSize; ++x) {
                const float sx = (x + 0.5f) * 20.f / kGlyphSize - 0.5f, sy = (y + 0.5f) * 20.f / kGlyphSize - 0.5f;
                const int ix = int(std::floor(sx)), iy = int(std::floor(sy));
                const float fx = sx - ix, fy = sy - iy;
                const float value = (source(ix, iy) * (1 - fx) + source(ix + 1, iy) * fx) * (1 - fy) + (source(ix, iy + 1) * (1 - fx) + source(ix + 1, iy + 1) * fx) * fy;
                cell[(y + margin) * kCell + x + margin] = uint8_t(std::clamp(value, 0.f, 1.f) * 255.f + 0.5f);
            }

        return true;
    };
}

// A TrueType or OpenType font, at the size of the Japanese font's glyphs.
Status TrueTypeFont(const Bytes& file, Rasterise& out) {
    auto info = std::make_shared<stbtt_fontinfo>();

    if (!stbtt_InitFont(info.get(), file.data(), stbtt_GetFontOffsetForIndex(file.data(), 0)))
        return Status::Error("The translation's font cannot be read");

    out = [&file, info](uint32_t code, uint8_t* cell) {
        const int glyph = stbtt_FindGlyphIndex(info.get(), int(code));

        if (!glyph)
            return false;

        // An em of the glyph size, the baseline where full-width glyphs fill it.
        const float scale = stbtt_ScaleForMappingEmToPixels(info.get(), float(kGlyphSize));
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphBitmapBox(info.get(), glyph, scale, scale, &x0, &y0, &x1, &y1);
        const int baseline = int(kCell - kGlyphSize) / 2 + kGlyphSize * 7 / 8;
        const int left = int(kCell - (x1 - x0)) / 2, top = baseline + y0;

        if (left < 0 || top < 0 || left + (x1 - x0) > int(kCell) || top + (y1 - y0) > int(kCell))
            return x1 == x0;

        stbtt_MakeGlyphBitmap(info.get(), cell + top * kCell + left, x1 - x0, y1 - y0, kCell, scale, scale, glyph);
        return true;
    };

    return {};
}

uint16_t Half(std::span<const uint8_t> data, size_t at) {
    return at + 2 > data.size() ? 0 : uint16_t(data[at] << 8 | data[at + 1]);
}

void PutHalf(Bytes& data, size_t at, uint16_t value) {
    data[at] = uint8_t(value >> 8);
    data[at + 1] = uint8_t(value);
}

void PutWord(Bytes& data, size_t at, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        data[at + i] = uint8_t(value >> (24 - 8 * i));
}

void Align(Bytes& data, size_t alignment) {
    data.resize((data.size() + alignment - 1) / alignment * alignment, 0);
}

// A BRRES dictionary's entry: its name and data, as file offsets.
struct DictionaryEntry {
    std::string name;
    size_t nameAt, dataAt;
};

// The dictionary at `at` (+4 count, then 16-byte nodes from +8, the root
// first: +8 the name's and +0xC the data's offset from the dictionary).
bool ReadDictionary(std::span<const uint8_t> data, size_t at, std::vector<DictionaryEntry>& entries) {
    const uint32_t count = Word(data, at + 4);
    entries.clear();

    if (at + 8 + (uint64_t(count) + 1) * 16 > data.size())
        return false;

    for (uint32_t i = 1; i <= count; ++i) {
        const size_t node = at + 8 + size_t(i) * 16;
        const int64_t nameAt = int64_t(at) + int32_t(Word(data, node + 8)), dataAt = int64_t(at) + int32_t(Word(data, node + 12));

        if (nameAt <= 0 || dataAt <= 0 || uint64_t(nameAt) >= data.size() || uint64_t(dataAt) >= data.size())
            return false;

        entries.push_back({TextAt(data, size_t(nameAt)), size_t(nameAt), size_t(dataAt)});
    }

    return true;
}

// The name bit a dictionary node tests (ResDic::Get, 0x800922B4): bit
// `bit & 7` of byte `bit >> 3`, 0 past the name's end.
bool NameBit(const std::string& name, uint32_t bit) {
    const size_t byte = bit >> 3;
    return byte < name.size() && (uint8_t(name[byte]) >> (bit & 7) & 1);
}

struct DictionaryNode {
    uint16_t bit, left, right;
};

// The Patricia trie of `names`, inserted in order after the root (bit
// 0xFFFF): each name's node tests the highest bit where it differs from the
// name its search ends at. Rebuilds the game's dictionaries bit for bit.
std::vector<DictionaryNode> BuildDictionary(const std::vector<std::string>& names) {
    std::vector<DictionaryNode> nodes{{0xFFFF, 0, 0}};
    const std::string none;

    for (uint16_t index = 1; index <= names.size(); ++index) {
        const std::string& name = names[index - 1];
        uint16_t parent = 0, at = nodes[0].left;

        while (nodes[parent].bit > nodes[at].bit) {
            parent = at;
            at = NameBit(name, nodes[at].bit) ? nodes[at].right : nodes[at].left;
        }

        const std::string& other = at ? names[at - 1] : none;
        uint32_t bit = 0;

        for (size_t i = std::max(name.size(), other.size()); i-- > 0;) {
            const uint8_t a = i < name.size() ? uint8_t(name[i]) : 0, b = i < other.size() ? uint8_t(other[i]) : 0;

            if (a != b) {
                bit = uint32_t(i) << 3 | uint32_t(31 - __builtin_clz(unsigned(a ^ b)));
                break;
            }
        }

        parent = 0;
        at = nodes[0].left;
        bool right = false;

        while (nodes[parent].bit > nodes[at].bit && nodes[at].bit > bit) {
            parent = at;
            right = NameBit(name, nodes[at].bit);
            at = right ? nodes[at].right : nodes[at].left;
        }

        const bool set = NameBit(name, bit);
        nodes.push_back({uint16_t(bit), set ? at : index, set ? index : at});
        (right ? nodes[parent].right : nodes[parent].left) = index;
    }

    return nodes;
}

// Gives a replacement BRRES the textures and palettes of the original it
// lacks: the European game looks them up by name and stops on a missing one.
// The Japanese arena file has no icon01 (texture and palette), which the
// European arena menu loads (0x8043C804: "g3d_restex_ac.h: Object not
// valid"). Only for files of textures and palettes alone: the root section
// grows by the new dictionary nodes, everything after it moves back (each
// resource's offset to the file's start changes, none of its own), and the
// copies go after the last name, in place of the end's padding, with their
// names. Nothing changes when the result would pass `limit`: the game loads
// such a file into a block of a fixed size and fails on a larger one.
void AddMissingResources(std::span<const uint8_t> original, Bytes& file, uint32_t limit) {
    const auto valid = [](std::span<const uint8_t> data) {
        return Word(data, 0) == 0x62726573 && Half(data, 4) == 0xFEFF && Word(data, 8) == data.size() && Word(data, Half(data, 12)) == 0x726F6F74;
    };

    if (!valid(original) || !valid(file))
        return;

    const auto texture = [](std::span<const uint8_t> data, size_t at) {
        // TEX0 and PLT0 of versions 1 and 3: one section offset, then the
        // name's at +0x14.
        const uint32_t magic = Word(data, at), bytes = Word(data, at + 4), version = Word(data, at + 8);
        return (magic == 0x54455830 || magic == 0x504C5430) && (version == 1 || version == 3) && bytes >= 0x18 && at + bytes <= data.size();
    };

    const size_t root = Half(file, 12), rootBytes = Word(file, root + 4), rootEnd = root + rootBytes;
    std::vector<DictionaryEntry> originalGroups, groups;

    if (rootEnd > file.size() || !ReadDictionary(original, size_t(Half(original, 12)) + 8, originalGroups) || !ReadDictionary(file, root + 8, groups))
        return;

    struct Group {
        std::vector<DictionaryEntry> entries, added;
    };

    std::vector<Group> built(groups.size());
    uint32_t added = 0;

    for (size_t g = 0; g < groups.size(); ++g) {
        auto& group = built[g];

        if (groups[g].nameAt < rootEnd || !ReadDictionary(file, groups[g].dataAt, group.entries))
            return;

        for (const auto& e : group.entries)
            if (e.nameAt < rootEnd || e.dataAt < rootEnd || !texture(file, e.dataAt))
                return;

        const auto source = std::find_if(originalGroups.begin(), originalGroups.end(), [&](const DictionaryEntry& e) { return e.name == groups[g].name; });
        std::vector<DictionaryEntry> from;

        if (source == originalGroups.end() || !ReadDictionary(original, source->dataAt, from))
            continue;

        for (const auto& e : from)
            if (texture(original, e.dataAt) && std::none_of(group.entries.begin(), group.entries.end(), [&](const DictionaryEntry& h) { return h.name == e.name; }))
                group.added.push_back(e);

        added += uint32_t(group.added.size());
    }

    if (!added)
        return;

    // The new nodes, on 32 bytes so the images stay aligned.
    const size_t shift = (size_t(added) * 16 + 31) & ~size_t(31);
    const auto moved = [&](size_t at) { return at + shift; };
    size_t used = file.size();

    while (used > rootEnd && !file[used - 1])
        --used;

    // The last name's terminator; never into a resource.
    used = std::min(file.size(), (used + 1 + 3) & ~size_t(3));

    for (const auto& group : built)
        for (const auto& e : group.entries)
            used = std::max(used, std::min(file.size(), e.dataAt + Word(file, e.dataAt + 4)));

    Bytes out(file.begin(), file.begin() + rootEnd);
    out.resize(rootEnd + shift, 0);
    out.insert(out.end(), file.begin() + rootEnd, file.begin() + used);
    std::map<std::string, size_t> copiedNames;

    for (auto& group : built) {
        for (auto& e : group.entries) {
            e.nameAt = moved(e.nameAt);
            e.dataAt = moved(e.dataAt);
            PutWord(out, e.dataAt + 12, uint32_t(-int64_t(e.dataAt)));
        }

        for (const auto& e : group.added) {
            // One name for a texture and its palette, before the first.
            auto name = copiedNames.find(e.name);

            if (name == copiedNames.end()) {
                Align(out, 4);
                out.resize(out.size() + 4);
                PutWord(out, out.size() - 4, uint32_t(e.name.size()));
                name = copiedNames.emplace(e.name, out.size()).first;
                out.insert(out.end(), e.name.begin(), e.name.end());
                out.push_back(0);
            }

            const size_t nameAt = name->second;
            Align(out, 32);
            const size_t at = out.size(), bytes = Word(original, e.dataAt + 4);
            out.insert(out.end(), original.begin() + e.dataAt, original.begin() + e.dataAt + bytes);
            PutWord(out, at + 12, uint32_t(-int64_t(at)));
            PutWord(out, at + 20, uint32_t(nameAt - at));
            group.entries.push_back({e.name, nameAt, at});
        }
    }

    // The dictionaries again in the root section: the groups', then each
    // group's.
    size_t at = root + 8;

    const auto write = [&](const std::vector<DictionaryEntry>& entries) {
        std::vector<std::string> names;

        for (const auto& e : entries)
            names.push_back(e.name);

        const auto nodes = BuildDictionary(names);
        const size_t dictionary = at;
        PutWord(out, dictionary, uint32_t(8 + nodes.size() * 16));
        PutWord(out, dictionary + 4, uint32_t(entries.size()));

        for (size_t i = 0; i < nodes.size(); ++i) {
            const size_t node = dictionary + 8 + i * 16;
            PutHalf(out, node, nodes[i].bit);
            PutHalf(out, node + 4, nodes[i].left);
            PutHalf(out, node + 6, nodes[i].right);

            if (i) {
                PutWord(out, node + 8, uint32_t(entries[i - 1].nameAt - dictionary));
                PutWord(out, node + 12, uint32_t(entries[i - 1].dataAt - dictionary));
            }
        }

        at += 8 + nodes.size() * 16;
    };

    size_t needed = 8 + (groups.size() + 1) * 16;

    for (const auto& group : built)
        needed += 8 + (group.entries.size() + 1) * 16;

    if (8 + needed > rootBytes + shift)
        return;

    std::fill(out.begin() + root + 8, out.begin() + rootEnd + shift, 0);
    std::vector<DictionaryEntry> top = groups;
    size_t next = root + 8 + 8 + (groups.size() + 1) * 16;

    for (size_t g = 0; g < groups.size(); ++g) {
        top[g].nameAt = moved(groups[g].nameAt);
        top[g].dataAt = next;
        next += 8 + (built[g].entries.size() + 1) * 16;
    }

    write(top);

    for (const auto& group : built)
        write(group.entries);

    Align(out, 32);

    if (out.size() > limit)
        return;

    PutWord(out, root + 4, uint32_t(rootBytes + shift));
    PutWord(out, 8, uint32_t(out.size()));
    PutHalf(out, 14, uint16_t(Half(out, 14) + added));
    file = std::move(out);
}

// Makes the pack of a translation.
Status Build(const std::filesystem::path& gameData, const std::string& code, const std::string& name, const std::map<std::string, std::string>& strings, Rasterise rasterise, std::vector<Replacement> replacements,
             std::string& summary, bool strict) {
    DiscImage disc;
    MH3_RETURN_IF_ERROR(disc.Load(gameData, false));
    Executable executable;
    MH3_RETURN_IF_ERROR(ReadExecutable(gameData, executable));
    std::vector<Item> items;
    MH3_RETURN_IF_ERROR(Catalogue(disc, executable, items));

    // A merged file may grow past the European one, but not past the block
    // the game loads it into: the arena menu's record at 0x80795F78 {bytes,
    // path} holds 0x54E800 for 04/arena.brres (its 5563776-byte _eng file).
    // Other files keep the European size.
    const uint32_t arenaLimit = Word(executable.data, executable.Offset(0x80795F78));

    for (auto& f : replacements)
        if (const uint32_t bytes = disc.FileSizeOrZero(f.name); bytes && f.name.ends_with(".brres"))
            AddMissingResources(disc.ReadFile(f.name), f.bytes, f.name == "04/arena_eng.brres" ? std::max(arenaLimit, bytes) : bytes);

    Contents pack;
    pack.code = code;
    pack.name = name;
    pack.replacements = std::move(replacements);
    std::map<std::string, uint32_t> stored;
    std::set<uint32_t> known, used;
    std::set<std::string> keys;
    uint32_t translated = 0, shortened = 0;
    const auto store = [&](const std::string& text) {
        const auto [found, fresh] = stored.try_emplace(text, uint32_t(pack.text.size()));

        if (fresh) {
            pack.text.insert(pack.text.end(), text.begin(), text.end());
            pack.text.push_back(0);
        }

        return found->second;
    };

    for (const auto& item : items) {
        const std::string key = Key(item.file, item.entry, item.word);
        keys.insert(key);
        const auto found = strings.find(key);

        if (found == strings.end() || found->second.empty() || found->second == item.english)
            continue;

        ++translated;
        std::string text = found->second;

        if (!Characters(text, used))
            return Status::Error("The text of " + key + " is not valid UTF-8 up to 3 bytes a character");

        if (item.bytes) {
            // A fixed field.
            if (text.size() >= item.bytes) {
                ++shortened;
                size_t end = item.bytes - 1;

                while (end && (uint8_t(text[end]) & 0xC0) == 0x80)
                    --end;

                text.resize(end);
            }

            pack.fields.push_back({item.file, item.entry, item.offset, item.bytes, TextHash(item.english.c_str()), store(text)});
        } else {
            const uint32_t at = store(text);

            if (item.file != kExecutable || item.entry < std::size(kMessages))
                pack.references.push_back({item.file, item.entry, item.file == kExecutable ? kMessages[item.entry].slots + item.word * 4 : item.word, at});

            for (const uint32_t slot : item.also)
                pack.references.push_back({item.file, item.entry, slot, at});
        }
    }

    if (strict)
        for (const auto& [key, text] : strings)
            if (!keys.contains(key))
                return Status::Error("The game has no text " + key);

    // The glyphs the European font does not have.
    const std::span<const uint8_t> dol = executable.data;
    const size_t table = executable.Offset(kEuropeanGlyphTable);

    for (uint32_t i = 0; i < kEuropeanGlyphs; ++i)
        known.insert(Word(dol, table + i * 4) >> 16);

    std::vector<uint32_t> missing;

    for (const uint32_t c : used)
        if (!known.contains(c) && c != '\n' && c != '\t')
            missing.push_back(c);

    if (!missing.empty()) {
        if (!rasterise)
            return Status::Error(std::to_string(missing.size()) + " characters need a font: name one in the translation (\"font\")");

        // The European table holds 228 glyphs of the 256 cells; new ones start after.
        for (uint32_t i = kEuropeanGlyphs; i < 256; ++i)
            pack.glyphs.push_back({0xFFFE, 1});

        Atlas atlas(uint32_t(missing.size()));
        std::vector<uint8_t> cell(kCell * kCell);
        uint32_t index = 256, lacking = 0;

        for (const uint32_t c : missing) {
            std::fill(cell.begin(), cell.end(), 0);

            if (!rasterise(c, cell.data())) {
                ++lacking;
                continue;
            }

            uint32_t x = 0, y = 0;
            GlyphCell(index, kAtlasWidth, x, y);

            for (uint32_t py = 0; py < kCell; ++py)
                for (uint32_t px = 0; px < kCell; ++px)
                    atlas.Put(x * kCell + px, y * kCell + py, cell[py * kCell + px]);

            pack.glyphs.push_back({uint16_t(c), 0});
            ++index;
        }

        pack.atlasWidth = kAtlasWidth;
        pack.atlasHeight = atlas.Height();
        pack.atlas = atlas.Take();

        if (lacking)
            summary += std::to_string(lacking) + " characters are not in the font. ";
    }

    summary += std::to_string(translated) + " of " + std::to_string(items.size()) + " texts, " + std::to_string(missing.size()) + " new characters.";

    if (shortened)
        summary += " " + std::to_string(shortened) + " texts were shortened to fit their fields.";

    return Write(gameData, pack);
}

// The Japanese disc, read in place.
class JapaneseDisc {
  public:
    Status Open(const std::filesystem::path& image) {
        MH3_RETURN_IF_ERROR(RomImage::Open(image, rom, "RMHJ08"));
        Bytes boot;
        MH3_RETURN_IF_ERROR(rom->ReadPartition(0, 0x440, boot));
        const uint64_t fstAt = uint64_t(Word(boot, 0x424)) * 4, fstBytes = uint64_t(Word(boot, 0x428)) * 4;
        dolAt = uint64_t(Word(boot, 0x420)) * 4;

        if (fstBytes < 12 || fstBytes > 1024 * 1024)
            return Status::Error("Invalid disc file table");

        Bytes fst;
        MH3_RETURN_IF_ERROR(rom->ReadPartition(fstAt, size_t(fstBytes), fst));
        const uint32_t count = Word(fst, 8);
        struct Directory {
            uint32_t end;
            std::string path;
        };

        std::vector<Directory> stack{{count, ""}};

        for (uint32_t index = 1; index < count && !stack.empty(); ++index) {
            while (index >= stack.back().end)
                stack.pop_back();

            const uint32_t name = Word(fst, index * 12);
            const std::string path = stack.back().path + TextAt(fst, size_t(count) * 12 + (name & 0xFFFFFF));

            if (name >> 24)
                stack.push_back({Word(fst, index * 12 + 8), path + "/"});
            else
                files[path] = {uint64_t(Word(fst, index * 12 + 4)) * 4, Word(fst, index * 12 + 8)};
        }

        return {};
    }

    Status Read(const std::string& name, Bytes& bytes) const {
        const auto found = files.find(name);

        if (found == files.end())
            return Status::Error("The Japanese disc has no " + name);

        return rom->ReadPartition(found->second.first, found->second.second, bytes);
    }

    Status ReadExecutable(Executable& out) const {
        Bytes head;
        MH3_RETURN_IF_ERROR(rom->ReadPartition(dolAt, 0x100, head));
        uint64_t size = 0x100;

        for (uint32_t i = 0; i < 18; ++i)
            size = std::max(size, uint64_t(Word(head, i * 4)) + Word(head, 0x90 + i * 4));

        return rom->ReadPartition(dolAt, size_t(size), out.data);
    }

  private:
    std::unique_ptr<RomImage> rom;
    std::map<std::string, std::pair<uint64_t, uint32_t>> files;
    uint64_t dolAt = 0;
};

// {archive, entry, word, word step, overlay, slot, slot step, count}
struct Run {
    uint32_t file, entry, word, wordStep, overlay, slot, slotStep, count;
};

constexpr Run kRuns[]{
#include "language_japanese_map.inc"
};

// Files of the Japanese disc that replace files of the European one.
constexpr std::pair<const char*, const char*> kReplacedFiles[]{
    {"id/arena.brres", "04/arena_eng.brres"}, {"id/charmake.tpl", "04/charmake_eng.tpl"}, {"id/co_clear.brres", "04/co_clear_eng.brres"}, {"id/co_retire.brres", "04/co_retire_eng.brres"},
    {"id/cock.brres", "04/cock_eng.brres"},   {"id/cock_d.brres", "04/cock_d_eng.brres"}, {"id/gallery.tpl", "04/gallery_eng.tpl"},     {"id/menu.brres", "04/menu_eng.brres"},
    {"id/result.brres", "04/result_eng.brres"}, {"id/title_bg.tpl", "04/title_bg_eng.tpl"}, {"id/title_menu.tpl", "04/title_menu_eng.tpl"}, {"id/village.brres", "04/village_eng.brres"},
    {"id/waku.brres", "04/waku_eng.brres"},   {"system/loading.tpl", "00/loading_eng.tpl"},
};

constexpr uint32_t kOverlayCount = 5, kScrambled = 8, kPlayer1 = 16, kPlayer2 = 32;
constexpr const char* kOverlayNames[kOverlayCount]{"rel/com_data.rso", "rel/lobby_data.rso", "rel/quest_data.rso", "rel/demo_data.rso", "rel/net_data.rso"};

// Texts the Japanese game puts after a name or a number it draws itself,
// where the European game formats one text: "%s obtained." has the partner
// "を入手しました". Each gets the European text's argument.
enum class Argument { kNameBefore, kNumberBefore, kNumberAfter, kNone, kAfterPrevious };

struct ArgumentRun {
    uint32_t file, entry, word, count;
    Argument argument;
};

constexpr ArgumentRun kArguments[]{
    // obtained, caught; at maximum .. has broken; stolen .. can't carry more;
    // handed over; is extremely hot.
    {kData00, 4, 1215, 1, Argument::kNameBefore}, {kData00, 4, 1217, 1, Argument::kNameBefore}, {kData00, 4, 1224, 6, Argument::kNameBefore}, {kData00, 4, 1234, 4, Argument::kNameBefore},
    {kData00, 4, 1246, 1, Argument::kNameBefore}, {kData00, 4, 1253, 1, Argument::kNameBefore},
    // "%dP" of the Wii Remote that lost its connection.
    {kData00, 4, 1254, 1, Argument::kNumberBefore},
    // The combo jar: "left: %d" and " Quests" for the Japanese "left" and
    // "%d quests". The trade ship: "%d.5d Left" for a "half" after the
    // previous text, "%d days left".
    {kData10, 1, 41, 1, Argument::kNumberAfter},  {kData10, 1, 42, 1, Argument::kNone},        {kData10, 1, 435, 1, Argument::kAfterPrevious},
    {kData11, 1, 41, 1, Argument::kNumberAfter},  {kData11, 1, 42, 1, Argument::kNone},        {kData11, 1, 435, 1, Argument::kAfterPrevious},
};

// The Japanese game's text for the European keys.
Status JapaneseStrings(const JapaneseDisc& disc, std::map<std::string, std::string>& strings) {
    std::vector<Overlay> overlays;

    for (const char* name : kOverlayNames) {
        Bytes bytes;
        MH3_RETURN_IF_ERROR(disc.Read(name, bytes));
        overlays.push_back(ParseOverlay(std::move(bytes)));
    }

    Executable executable;
    MH3_RETURN_IF_ERROR(disc.ReadExecutable(executable));

    for (const auto& run : kRuns)
        for (uint32_t k = 0; k < run.count; ++k) {
            const uint32_t slot = run.slot + k * run.slotStep, which = run.overlay & 7;
            std::span<const uint8_t> data;
            size_t at = 0;

            if (which == kOverlayCount) {
                data = executable.data;
                at = executable.Offset(executable.Pointer(slot));

                if (at >= data.size())
                    continue;
            } else {
                const auto found = overlays[which].slots.find(slot);

                if (found == overlays[which].slots.end())
                    continue;

                data = overlays[which].data;
                at = found->second;
            }

            size_t end = at;

            while (end < data.size() && data[end])
                ++end;

            Bytes raw(data.begin() + at, data.begin() + end);

            if (run.overlay & kScrambled)
                for (auto& byte : raw)
                    byte ^= 0xFF;

            const std::string player = run.overlay & kPlayer1 ? "\xEF\xBC\x91\xEF\xBC\xB0" : run.overlay & kPlayer2 ? "\xEF\xBC\x92\xEF\xBC\xB0" : ""; // full-width 1P, 2P
            strings[Key(run.file, run.entry, run.word + k * run.wordStep)] = player + FromShiftJis(raw);
        }

    // Quests: the same entries, the text scrambled in fixed fields.
    constexpr std::pair<uint32_t, const char*> kQuests[]{{kQuest00, "quest/quest00.bin"}, {kQuest01, "quest/quest01.bin"}, {kQuest03, "quest/quest03.bin"}};

    for (const auto& [file, name] : kQuests) {
        Bytes bytes;
        MH3_RETURN_IF_ERROR(disc.Read(name, bytes));
        const auto entries = Entries(bytes);

        for (uint32_t e = 0; e < entries.size(); ++e)
            for (uint32_t f = 0; f < std::size(kQuestFields); ++f) {
                Bytes raw;

                for (size_t at = entries[e].first + kQuestFields[f].japan; at < bytes.size() && bytes[at]; ++at)
                    raw.push_back(bytes[at] ^ 0xFF);

                strings[Key(file, e, f)] = FromShiftJis(raw);
            }
    }

    for (const auto& run : kArguments)
        for (uint32_t k = 0; k < run.count; ++k) {
            const auto found = strings.find(Key(run.file, run.entry, run.word + k));

            if (found == strings.end())
                continue;

            std::string& text = found->second;
            const bool has = text.find('%') != std::string::npos;

            switch (run.argument) {
            case Argument::kNameBefore:
                if (!has)
                    text = "%s" + text;

                break;

            case Argument::kNumberBefore:
                if (!has)
                    text = "%d" + text;

                break;

            case Argument::kNumberAfter:
                if (!has)
                    text += "%d";

                break;

            case Argument::kNone:
                if (text.starts_with("%d"))
                    text.erase(0, 2);

                break;

            case Argument::kAfterPrevious:
                if (const auto previous = strings.find(Key(run.file, run.entry, run.word + k - 1)); !has && previous != strings.end())
                    text = previous->second + text;

                break;
            }
        }

    return {};
}

// A JSON document: objects, arrays, strings, and the rest skipped.
class Json {
  public:
    explicit Json(const std::string& text) : s(text) {}

    // The top object: each member goes to `member`, which reads its value.
    Status Object(const std::function<Status(const std::string&)>& member) {
        Space();

        if (!Take('{'))
            return Failed("an object");

        Space();

        if (Take('}'))
            return {};

        while (true) {
            std::string key;
            MH3_RETURN_IF_ERROR(String(key));
            Space();

            if (!Take(':'))
                return Failed("':'");

            Space();
            MH3_RETURN_IF_ERROR(member(key));
            Space();

            if (Take('}'))
                return {};

            if (!Take(','))
                return Failed("',' or '}'");

            Space();
        }
    }

    Status String(std::string& out) {
        if (!Take('"'))
            return Failed("a string");

        while (at < s.size()) {
            const char c = s[at++];

            if (c == '"')
                return {};

            if (c != '\\') {
                out += c;
                continue;
            }

            if (at >= s.size())
                break;

            const char e = s[at++];

            switch (e) {
            case 'n':
                out += '\n';
                break;
            case 't':
                out += '\t';
                break;
            case 'r':
            case 'b':
            case 'f':
                break;
            case 'u': {
                uint32_t code = 0;
                MH3_RETURN_IF_ERROR(Hex(code));

                if (code >= 0xD800 && code < 0xE000)
                    return Failed("a character below U+10000");

                PutUtf8(out, code);
                break;
            }
            default:
                out += e;
            }
        }

        return Failed("the end of a string");
    }

    // Any value.
    Status Skip() {
        Space();

        if (at < s.size() && s[at] == '"') {
            std::string ignored;
            return String(ignored);
        }

        if (at < s.size() && (s[at] == '{' || s[at] == '[')) {
            const char open = s[at], close = open == '{' ? '}' : ']';
            int depth = 0;

            while (at < s.size()) {
                if (s[at] == '"') {
                    MH3_RETURN_IF_ERROR(Skip());
                    continue;
                }

                depth += s[at] == open;
                depth -= s[at] == close;
                ++at;

                if (!depth)
                    return {};
            }

            return Failed("a closing bracket");
        }

        while (at < s.size() && !std::strchr(",}] \t\r\n", s[at]))
            ++at;

        return {};
    }

  private:
    void Space() {
        while (at < s.size() && std::strchr(" \t\r\n", s[at]))
            ++at;
    }

    bool Take(char c) {
        if (at >= s.size() || s[at] != c)
            return false;

        ++at;
        return true;
    }

    Status Hex(uint32_t& code) {
        for (unsigned i = 0; i < 4; ++i, ++at) {
            const char c = at < s.size() ? s[at] : 0;
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;

            if (digit < 0)
                return Failed("a hex digit");

            code = code << 4 | uint32_t(digit);
        }

        return {};
    }

    Status Failed(const char* wanted) const {
        const size_t line = size_t(std::count(s.begin(), s.begin() + std::min(at, s.size()), '\n')) + 1;
        return Status::Error("Translation file, line " + std::to_string(line) + ": expected " + wanted);
    }

    const std::string& s;
    size_t at = 0;
};

void PutJson(std::string& out, const std::string& text) {
    out += '"';

    for (const char c : text)
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (uint8_t(c) >= 0x20)
                out += c;
        }

    out += '"';
}

bool ValidCode(const std::string& code) {
    if (code.size() < 2 || code.size() > 16)
        return false;

    for (const char* builtin : {"en", "fr", "de", "it", "es"})
        if (code == builtin)
            return false;

    return std::all_of(code.begin(), code.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}
} // namespace

Status ImportJapanese(const std::filesystem::path& image, const std::filesystem::path& gameData, const Progress& progress, std::string& summary) {
    progress("Reading the Japanese disc");
    JapaneseDisc disc;
    MH3_RETURN_IF_ERROR(disc.Open(image));
    std::map<std::string, std::string> strings;
    progress("Reading the Japanese text");
    MH3_RETURN_IF_ERROR(JapaneseStrings(disc, strings));
    Bytes font;
    MH3_RETURN_IF_ERROR(disc.Read("system/s20rm04.bin", font));
    progress("Reading the Japanese textures");
    std::vector<Replacement> replacements;

    for (const auto& [japanese, european] : kReplacedFiles) {
        Replacement file;
        file.name = european;
        MH3_RETURN_IF_ERROR(disc.Read(japanese, file.bytes));
        replacements.push_back(std::move(file));
    }

    progress("Building the Japanese language");
    return Build(gameData, "ja", "Japanese", strings, JapaneseFont(font), std::move(replacements), summary, false);
}

Status ParseTranslation(const std::string& text, Translation& out) {
    Json json(text);
    bool format = false;
    MH3_RETURN_IF_ERROR(json.Object([&](const std::string& key) -> Status {
        if (key == "code")
            return json.String(out.code);

        if (key == "name")
            return json.String(out.name);

        if (key == "font")
            return json.String(out.font);

        if (key == "format") {
            format = true;
            return json.Skip();
        }

        if (key != "strings")
            return json.Skip();

        return json.Object([&](const std::string& id) { return json.String(out.strings[id]); });
    }));

    if (!format)
        return Status::Error("The translation has no \"format\": is it a Monster Hunter Tri translation file?");

    if (!ValidCode(out.code))
        return Status::Error("The translation's \"code\" must be 2 to 16 lowercase letters, digits or -, and not a language the game has");

    if (out.name.empty() || out.name.size() > 40 || !std::all_of(out.name.begin(), out.name.end(), [](char c) { return c >= 0x20 && c < 0x7F; }))
        return Status::Error("The translation's \"name\" must be up to 40 plain Latin characters: the launcher shows it");

    return {};
}

Status ImportTranslation(const std::filesystem::path& file, const std::filesystem::path& gameData, std::string& code, std::string& summary) {
    std::ifstream in(file, std::ios::binary);

    if (!in)
        return Status::Error("Cannot read " + file.string());

    const std::string text((std::istreambuf_iterator<char>(in)), {});
    Translation translation;
    MH3_RETURN_IF_ERROR(ParseTranslation(text, translation));
    code = translation.code;
    Bytes fontFile;
    Rasterise rasterise;

    if (!translation.font.empty()) {
        std::ifstream font(file.parent_path() / std::filesystem::path(translation.font).filename(), std::ios::binary);

        if (!font)
            return Status::Error("Cannot read the translation's font: " + translation.font);

        fontFile.assign(std::istreambuf_iterator<char>(font), {});
        MH3_RETURN_IF_ERROR(TrueTypeFont(fontFile, rasterise));
    }

    return Build(gameData, translation.code, translation.name, translation.strings, rasterise, {}, summary, true);
}

Status ExportTemplate(const std::filesystem::path& file, const std::filesystem::path& gameData) {
    DiscImage disc;
    MH3_RETURN_IF_ERROR(disc.Load(gameData, false));
    Executable executable;
    MH3_RETURN_IF_ERROR(ReadExecutable(gameData, executable));
    std::vector<Item> items;
    MH3_RETURN_IF_ERROR(Catalogue(disc, executable, items));
    std::string out = "{\n  \"format\": 1,\n  \"code\": \"xx\",\n  \"name\": \"My language\",\n  \"font\": \"\",\n  \"strings\": {\n";
    bool first = true;

    for (const auto& item : items) {
        if (item.english.empty())
            continue;

        out += first ? "    " : ",\n    ";
        first = false;
        PutJson(out, Key(item.file, item.entry, item.word));
        out += ": ";
        PutJson(out, item.english);
    }

    out += "\n  }\n}\n";
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output.write(out.data(), std::streamsize(out.size()));
    output.close();
    return output ? Status{} : Status::Error("Cannot write " + file.string());
}
} // namespace LanguageImport
