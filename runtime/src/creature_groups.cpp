// Small-creature group predicates and the passes over them, RMHP08,
// decompiled with Ghidra and the translation. Every step ObjectAgesUpdate
// (0x80345188) counts each of the ten creature groups' members (0x806C1520,
// 0x3C bytes each) among the enemies (move work 3, 0xB18 bytes each) and the
// 128 entries at 0x806A7960 (0x44 bytes each), then matches the groups
// against both: about 2600 predicate calls a step, 4.4% of the devkit's game
// thread in the Deserted Island's area 10 through the guest calls alone. The
// passes, the predicates and their helpers run natively here:
//
//   0x80343A38 (kind, variant) -> the kind's class: 2 for kinds 10-12, 8 for
//     13-14, 7 for 0x16 (6 when variant is 0), 5 for 0x17, 3 for 0x1B-0x1C,
//     4 for 0x20 with variant 2, else 1.
//   0x80343948 (class, id) -> the group with that class (+0) and id (+1), or 0.
//   0x80343AD0 (group) -> the first byte of the class's table at 0x805E9928.
//   0x80344260 (group, entry) -> 1 when the entry (+0 set, +8 clear) is of
//     the group's class and carries its id (+9, not 0xFF).
//   0x803444C4 (group, entry) -> that, or: the group for the entry's class and
//     id exists and shares this group's +0x17 (neither 0xFF), or the class
//     table's byte has bit 8 and the two share +0x14.
//   0x803441C8, 0x803443B4 (group, enemy) -> the two for an enemy alive (+0
//     set, +4 below 2) and not in mode 11 or 12 (+0x1E5): its class from kind
//     +3 and variant +0xA, its id +0x46C.
//   0x803442EC (group): +0xD counts the enemies (0x803441C8) and entries
//     (0x80344260) the group holds.
//   0x803445C8 (group) -> 0 when the group (+2 set) is related to an enemy,
//     else 1 when to an entry in the current area (+0xA, 0x806BB806).
//   0x80344F00: each active group (+0 set, +0x16 not 1) numbers the related
//     enemies (+0x46D, +0xE the count), hands them to 0x803446BC with its
//     leader (the group of its class and id +0x17, else itself), and counts
//     the related entries on; a group of the same class and a member's id
//     later in the list is marked done (the walk numbers it from the member's
//     index, as the original) and takes the count of an earlier one sharing
//     its +0x17.
//
// MH3_PORT_CHECK=CreatureKindClass,CreatureGroupFind,CreatureGroupFlags,
// CreatureGroupHolds,CreatureGroupRelated,CreatureEnemyHolds,
// CreatureEnemyRelated,CreatureGroupCount,CreatureGroupAway,
// CreatureGroupsMatch checks each call against the original.
#include "abi_bridge.h"
#include "guest_globals.h"
#include "guest_call.h"
#include "memory.h"
#include "port_check.h"

#include <cstdint>

namespace {

constexpr uint32_t kGroups = 0x806C1520; // 10 of 0x3C bytes
constexpr unsigned kGroupCount = 10;
constexpr uint32_t kClassTables = 0x805E9928; // u32 per class: its table
constexpr unsigned kEntryCount = 128;
constexpr uint32_t kEnemyKind = 3; // the enemies' move work kind

struct CreatureGroup {
    Be<uint8_t> groupClass; // +0x00
    Be<uint8_t> id;         // +0x01
    Be<uint8_t> set;        // +0x02
    Pad<0x0A> pad03;
    Be<uint8_t> held;       // +0x0D
    Be<uint8_t> related;    // +0x0E
    Pad<0x05> pad0F;
    Be<uint8_t> link;       // +0x14
    Pad<0x01> pad15;
    Be<uint8_t> state;      // +0x16
    Be<uint8_t> family;     // +0x17
    Pad<0x24> pad18;
};
static_assert(sizeof(CreatureGroup) == 0x3C);
static_assert(offsetof(CreatureGroup, held) == 0x0D);
static_assert(offsetof(CreatureGroup, related) == 0x0E);
static_assert(offsetof(CreatureGroup, link) == 0x14);
static_assert(offsetof(CreatureGroup, state) == 0x16);
static_assert(offsetof(CreatureGroup, family) == 0x17);

struct CreatureEntry {
    Be<uint8_t> set;     // +0x00
    Pad<0x01> pad01;
    Be<uint8_t> kind;    // +0x02
    Be<uint8_t> variant; // +0x03
    Pad<0x04> pad04;
    Be<uint8_t> gone;    // +0x08
    Be<uint8_t> id;      // +0x09
    Be<uint8_t> area;    // +0x0A
    Pad<0x39> pad0B;
};
static_assert(sizeof(CreatureEntry) == 0x44);
static_assert(offsetof(CreatureEntry, kind) == 0x02);
static_assert(offsetof(CreatureEntry, variant) == 0x03);
static_assert(offsetof(CreatureEntry, gone) == 0x08);
static_assert(offsetof(CreatureEntry, id) == 0x09);
static_assert(offsetof(CreatureEntry, area) == 0x0A);

struct CreatureEnemy {
    Be<uint8_t> set;     // +0x000
    Pad<0x002> pad001;
    Be<uint8_t> kind;    // +0x003
    Be<uint8_t> life;    // +0x004
    Pad<0x005> pad005;
    Be<uint8_t> variant; // +0x00A
    Pad<0x1DA> pad00B;
    Be<uint8_t> mode;    // +0x1E5
    Pad<0x286> pad1E6;
    Be<uint8_t> id;      // +0x46C
    Be<uint8_t> number;  // +0x46D
    Pad<0x6AA> pad46E;
};
static_assert(sizeof(CreatureEnemy) == 0xB18);
static_assert(offsetof(CreatureEnemy, kind) == 0x003);
static_assert(offsetof(CreatureEnemy, life) == 0x004);
static_assert(offsetof(CreatureEnemy, variant) == 0x00A);
static_assert(offsetof(CreatureEnemy, mode) == 0x1E5);
static_assert(offsetof(CreatureEnemy, id) == 0x46C);
static_assert(offsetof(CreatureEnemy, number) == 0x46D);

uint8_t KindClass(uint8_t kind, uint8_t variant) {
    switch (kind) {
    case 0x0A:
    case 0x0B:
    case 0x0C:
        return 2;

    case 0x0D:
    case 0x0E:
        return 8;

    case 0x16:
        return variant ? 7 : 6;

    case 0x17:
        return 5;

    case 0x1B:
    case 0x1C:
        return 3;

    case 0x20:
        return variant == 2 ? 4 : 1;

    default:
        return 1;
    }
}

CreatureGroup* FindGroupPtr(uint8_t groupClass, uint8_t id) {
    auto* groups = &GuestAt<CreatureGroup>(kGroups);

    for (unsigned i = 0; i < kGroupCount; ++i) {
        if (groups[i].groupClass == groupClass && groups[i].id == id)
            return &groups[i];
    }

    return nullptr;
}

uint32_t FindGroup(uint8_t groupClass, uint8_t id) {
    CreatureGroup* group = FindGroupPtr(groupClass, id);
    return group ? GuestAddressOf(group) : 0;
}

uint8_t ClassFlags(const CreatureGroup& group) {
    const auto* tables = &GuestAt<Be<uint32_t>>(kClassTables);
    return GuestAt<Be<uint8_t>>(tables[group.groupClass]);
}

// The entry is live and of the group's class.
bool Live(const CreatureEntry& entry) {
    return entry.set != 0 && entry.gone == 0;
}

uint8_t EntryClass(const CreatureEntry& entry) {
    return KindClass(entry.kind, entry.variant);
}

bool Holds(const CreatureGroup& group, const CreatureEntry& entry) {
    if (!Live(entry) || group.groupClass != EntryClass(entry))
        return false;

    const uint8_t id = entry.id;
    return id != 0xFF && id == group.id;
}

// The group's class and id are these, or its group of them shares its
// family, or (with the class flag 8) its link.
bool RelatedTo(const CreatureGroup& group, uint8_t memberClass, uint8_t id) {
    const uint8_t groupClass = group.groupClass;

    if (groupClass == memberClass && id == group.id && id != 0xFF)
        return true;

    const CreatureGroup* other = FindGroupPtr(groupClass, id);

    if (!other)
        return false;

    const uint8_t family = group.family, otherFamily = other->family;

    if (family == otherFamily && family != 0xFF && otherFamily != 0xFF)
        return true;

    return (ClassFlags(group) & 8) && group.link == other->link;
}

bool Related(const CreatureGroup& group, const CreatureEntry& entry) {
    return Live(entry) && RelatedTo(group, EntryClass(entry), entry.id);
}

// The enemy is alive (em_work_die_ck, 0x8012D068) and not in mode 11 or 12.
bool EnemyActive(const CreatureEnemy& enemy) {
    if (!enemy.set || enemy.life >= 2)
        return false;

    const uint8_t mode = enemy.mode;
    return mode != 11 && mode != 12;
}

uint8_t EnemyClass(const CreatureEnemy& enemy) {
    return KindClass(enemy.kind, enemy.variant);
}

bool EnemyHolds(const CreatureGroup& group, const CreatureEnemy& enemy) {
    if (!EnemyActive(enemy) || group.groupClass != EnemyClass(enemy))
        return false;

    const uint8_t id = enemy.id;
    return id != 0xFF && id == group.id;
}

bool EnemyRelated(const CreatureGroup& group, const CreatureEnemy& enemy) {
    return EnemyActive(enemy) && RelatedTo(group, EnemyClass(enemy), enemy.id);
}

// get_move_work_adrs and get_move_work_max (0x800CFAF4, 0x800CFB34) of the
// enemies.
uint32_t Enemies() {
    const uint32_t table = Globals::System().moveWorks;
    return table ? uint32_t(GuestAt<Be<uint32_t>>(table + 0x10 + 4 * kEnemyKind)) : 0;
}

int32_t EnemyCount() {
    const uint32_t table = Globals::System().moveWorks;
    return table ? int32_t(uint16_t(GuestAt<Be<uint16_t>>(table + 2 * kEnemyKind))) : 0;
}

void Count(uint32_t groupAddr) {
    auto& group = GuestAt<CreatureGroup>(groupAddr);
    uint8_t held = 0;
    const uint32_t enemyAddr = Enemies();
    const int32_t count = EnemyCount();

    // The original's index is a byte.
    if (enemyAddr) {
        const auto* enemies = &GuestAt<CreatureEnemy>(enemyAddr);

        for (uint32_t i = 0; int32_t(i & 0xFF) < count; ++i)
            held += EnemyHolds(group, enemies[i]);
    }

    const auto* entries = &GuestAt<CreatureEntry>(Globals::kSummons);

    for (unsigned i = 0; i < kEntryCount; ++i)
        held += Holds(group, entries[i]);

    group.held = held;
}

bool Away(uint32_t groupAddr) {
    const auto& group = GuestAt<CreatureGroup>(groupAddr);

    if (!group.set)
        return false;

    const uint32_t enemyAddr = Enemies();

    if (enemyAddr) {
        const auto* enemies = &GuestAt<CreatureEnemy>(enemyAddr);

        for (int32_t i = 0, count = EnemyCount(); i < count; ++i) {
            if (EnemyRelated(group, enemies[i]))
                return false;
        }
    }

    const uint8_t area = Globals::AreaNo();
    const auto* entries = &GuestAt<CreatureEntry>(Globals::kSummons);

    for (unsigned i = 0; i < kEntryCount; ++i) {
        if (Related(group, entries[i]) && entries[i].area == area)
            return true;
    }

    return false;
}

// A later group of the class (or, for an entry, another class) with the
// member's id is done: the original walks the groups after this one but
// numbers them from the member's index `from`, so it reads past the list at
// the last groups.
void MarkLater(uint8_t (&done)[kGroupCount], const CreatureGroup& group, unsigned from, uint8_t id, bool sameClass) {
    const uint8_t groupClass = group.groupClass;
    const CreatureGroup* other = &group + 1;

    for (unsigned i = from + 1; i < kGroupCount; ++i, ++other) {
        if ((other->groupClass == groupClass) == sameClass && other->id == id) {
            done[i] = 1;
            return;
        }
    }
}

void Match(CpuContext* cpu) {
    GuestFrame frame(cpu, 0xD0);
    GuestCall game{cpu};
    const uint32_t members = frame[0x18]; // the related enemies, for 0x803446BC
    auto* memberOut = &GuestAt<Be<uint32_t>>(members);
    const uint32_t enemyAddr = Enemies();
    auto* enemies = enemyAddr ? &GuestAt<CreatureEnemy>(enemyAddr) : nullptr;
    const int32_t enemyCount = EnemyCount();
    auto* groups = &GuestAt<CreatureGroup>(kGroups);
    const auto* entries = &GuestAt<CreatureEntry>(Globals::kSummons);
    uint8_t done[kGroupCount] = {};

    for (unsigned g = 0; g < kGroupCount; ++g) {
        CreatureGroup& group = groups[g];

        if (done[g]) {
            const uint8_t groupClass = group.groupClass, family = group.family;

            for (unsigned i = 0; i < g; ++i) {
                const CreatureGroup& other = groups[i];

                if (other.groupClass == groupClass && family != 0xFF && other.family == family)
                    group.related = other.related;
            }

            continue;
        }

        done[g] = 1;

        if (!group.groupClass || group.state == 1)
            continue;

        group.related = 0;

        if (enemies) {
            for (int32_t i = 0; i < enemyCount; ++i) {
                CreatureEnemy& enemy = enemies[i];

                if (!EnemyRelated(group, enemy))
                    continue;

                const uint8_t number = group.related;
                enemy.number = number;
                memberOut[number] = GuestAddressOf(&enemy);
                group.related = uint8_t(number + 1);
                const uint8_t id = enemy.id;

                if (id != group.id)
                    MarkLater(done, group, unsigned(i), id, true);
            }
        }

        if (const uint8_t related = group.related) {
            const uint8_t family = group.family;
            const uint32_t leader = family == 0xFF ? GuestAddressOf(&group) : FindGroup(group.groupClass, family);
            game.Call<0x803446BC>({leader, members, related});
        }

        for (unsigned i = 0; i < kEntryCount; ++i) {
            const CreatureEntry& entry = entries[i];

            if (!Related(group, entry))
                continue;

            group.related = uint8_t(group.related + 1);
            const uint8_t id = entry.id;

            if (id != group.id)
                MarkLater(done, group, i, id, false);
        }
    }
}

void KindClassPort(CpuContext* cpu) {
    cpu->gpr[3] = KindClass(uint8_t(cpu->gpr[3]), uint8_t(cpu->gpr[4]));
}

void FindGroupPort(CpuContext* cpu) {
    cpu->gpr[3] = FindGroup(uint8_t(cpu->gpr[3]), uint8_t(cpu->gpr[4]));
}

void ClassFlagsPort(CpuContext* cpu) {
    cpu->gpr[3] = ClassFlags(GuestAt<CreatureGroup>(cpu->gpr[3]));
}

void HoldsPort(CpuContext* cpu) {
    cpu->gpr[3] = Holds(GuestAt<CreatureGroup>(cpu->gpr[3]), GuestAt<CreatureEntry>(cpu->gpr[4]));
}

void RelatedPort(CpuContext* cpu) {
    cpu->gpr[3] = Related(GuestAt<CreatureGroup>(cpu->gpr[3]), GuestAt<CreatureEntry>(cpu->gpr[4]));
}

void EnemyHoldsPort(CpuContext* cpu) {
    cpu->gpr[3] = EnemyHolds(GuestAt<CreatureGroup>(cpu->gpr[3]), GuestAt<CreatureEnemy>(cpu->gpr[4]));
}

void EnemyRelatedPort(CpuContext* cpu) {
    cpu->gpr[3] = EnemyRelated(GuestAt<CreatureGroup>(cpu->gpr[3]), GuestAt<CreatureEnemy>(cpu->gpr[4]));
}

void CountPort(CpuContext* cpu) {
    Count(cpu->gpr[3]);
}

void AwayPort(CpuContext* cpu) {
    cpu->gpr[3] = Away(cpu->gpr[3]);
}

void Checked(CpuContext* cpu, const char* name, void (*original)(CpuContext*), void (*port)(CpuContext*)) {
    if (PortCheck::Enabled(name))
        PortCheck::RunPure(cpu, name, PortCheck::Returns::Gpr3, original, port);
    else
        port(cpu);
}

} // namespace

extern "C" void func_80343A38(CpuContext* cpu);
extern "C" void MH3_CreatureKindClass(CpuContext* cpu) {
    Checked(cpu, "CreatureKindClass", func_80343A38, KindClassPort);
}
REGISTER_NATIVE_FUNCTION_AS(0x80343A38, MH3_CreatureKindClass, "CreatureKindClass");

extern "C" void func_80343948(CpuContext* cpu);
extern "C" void MH3_CreatureGroupFind(CpuContext* cpu) {
    Checked(cpu, "CreatureGroupFind", func_80343948, FindGroupPort);
}
REGISTER_NATIVE_FUNCTION_AS(0x80343948, MH3_CreatureGroupFind, "CreatureGroupFind");

extern "C" void func_80343AD0(CpuContext* cpu);
extern "C" void MH3_CreatureGroupFlags(CpuContext* cpu) {
    Checked(cpu, "CreatureGroupFlags", func_80343AD0, ClassFlagsPort);
}
REGISTER_NATIVE_FUNCTION_AS(0x80343AD0, MH3_CreatureGroupFlags, "CreatureGroupFlags");

extern "C" void func_80344260(CpuContext* cpu);
extern "C" void MH3_CreatureGroupHolds(CpuContext* cpu) {
    Checked(cpu, "CreatureGroupHolds", func_80344260, HoldsPort);
}
REGISTER_NATIVE_FUNCTION_AS(0x80344260, MH3_CreatureGroupHolds, "CreatureGroupHolds");

extern "C" void func_803444C4(CpuContext* cpu);
extern "C" void MH3_CreatureGroupRelated(CpuContext* cpu) {
    Checked(cpu, "CreatureGroupRelated", func_803444C4, RelatedPort);
}
REGISTER_NATIVE_FUNCTION_AS(0x803444C4, MH3_CreatureGroupRelated, "CreatureGroupRelated");

extern "C" void func_803441C8(CpuContext* cpu);
extern "C" void MH3_CreatureEnemyHolds(CpuContext* cpu) {
    Checked(cpu, "CreatureEnemyHolds", func_803441C8, EnemyHoldsPort);
}
REGISTER_NATIVE_FUNCTION_AS(0x803441C8, MH3_CreatureEnemyHolds, "CreatureEnemyHolds");

extern "C" void func_803443B4(CpuContext* cpu);
extern "C" void MH3_CreatureEnemyRelated(CpuContext* cpu) {
    Checked(cpu, "CreatureEnemyRelated", func_803443B4, EnemyRelatedPort);
}
REGISTER_NATIVE_FUNCTION_AS(0x803443B4, MH3_CreatureEnemyRelated, "CreatureEnemyRelated");

extern "C" void func_803442EC(CpuContext* cpu);
extern "C" void MH3_CreatureGroupCount(CpuContext* cpu) {
    PortCheck::Call(cpu, "CreatureGroupCount", func_803442EC, CountPort);
}
REGISTER_NATIVE_FUNCTION_AS(0x803442EC, MH3_CreatureGroupCount, "CreatureGroupCount");

extern "C" void func_803445C8(CpuContext* cpu);
extern "C" void MH3_CreatureGroupAway(CpuContext* cpu) {
    Checked(cpu, "CreatureGroupAway", func_803445C8, AwayPort);
}
REGISTER_NATIVE_FUNCTION_AS(0x803445C8, MH3_CreatureGroupAway, "CreatureGroupAway");

extern "C" void func_80344F00(CpuContext* cpu);
extern "C" void MH3_CreatureGroupsMatch(CpuContext* cpu) {
    PortCheck::Call(cpu, "CreatureGroupsMatch", func_80344F00, Match);
}
REGISTER_NATIVE_FUNCTION_AS(0x80344F00, MH3_CreatureGroupsMatch, "CreatureGroupsMatch");
