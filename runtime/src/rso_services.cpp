#include "asset_cache.h"
#include "fatal.h"
#include "abi_bridge.h"
#include "village_boot.h"
#include "self_test.h"
#include "language_pack.h"
#include "generated/rso_binding.h"
#include "generated/rso_overlays/map_village.h"
#include "generated/rso_overlays/quest_field.h"
#include "generated/rso_overlays/enemy_field.h"
#include "generated/rso_overlays/map01_field.h"
#include "generated/rso_overlays/map00_field.h"
#include "generated/rso_overlays/map02_field.h"
#include "generated/rso_overlays/map03_field.h"
#include "generated/rso_overlays/map04_field.h"
#include "generated/rso_overlays/map05_field.h"
#include "generated/rso_overlays/map06_field.h"
#include "generated/rso_overlays/map07_field.h"
#include "generated/rso_overlays/map08_field.h"
#include "generated/rso_overlays/map09_field.h"
#include "generated/rso_overlays/map10_field.h"
#include "generated/rso_overlays/map11_field.h"
#include "generated/rso_overlays/net_data.h"
#include "generated/rso_overlays/map_town_online.h"
#include "generated/rso_overlays/map_town_quest.h"
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
struct Module {
    const char* name;
    uint32_t base, text, size, prolog;
    uint64_t checksum;
    bool active = false;
    const RawDispatchRecord* records = nullptr;
    unsigned count = 0;
};

Module modules[]{
    {"hbm_data.rso", HbmBinding::Base, HbmBinding::Text, HbmBinding::Size, 0x8081A8A4, HbmBinding::Checksum},
    {"com_data.rso", ComBinding::Base, ComBinding::Text, ComBinding::Size, 0x8086907C, ComBinding::Checksum},
    {"lobby_data.rso", LobbyBinding::Base, LobbyBinding::Text, LobbyBinding::Size, 0x808C7ED8, LobbyBinding::Checksum},
    {"demo_data.rso", DemoBinding::Base, DemoBinding::Text, DemoBinding::Size, 0x80992FC8, DemoBinding::Checksum},
    {"quest_data.rso", QuestBinding::Base, QuestBinding::Text, QuestBinding::Size, 0x809D60C4, QuestBinding::Checksum},
    {"map_village.rso", MapVillageBinding::Base, MapVillageBinding::Text, MapVillageBinding::Size, MapVillageBinding::Prolog, MapVillageBinding::Checksum, false, MapVillageBinding::Records,
     MapVillageBinding::Count},
    {"quest_data.rso (field)", QuestFieldBinding::Base, QuestFieldBinding::Text, QuestFieldBinding::Size, QuestFieldBinding::Prolog, QuestFieldBinding::Checksum, false, QuestFieldBinding::Records,
     QuestFieldBinding::Count},
    {"em_data.rso", EnemyFieldBinding::Base, EnemyFieldBinding::Text, EnemyFieldBinding::Size, EnemyFieldBinding::Prolog, EnemyFieldBinding::Checksum, false, EnemyFieldBinding::Records,
     EnemyFieldBinding::Count},
    {"map01.rso", Map01FieldBinding::Base, Map01FieldBinding::Text, Map01FieldBinding::Size, Map01FieldBinding::Prolog, Map01FieldBinding::Checksum, false, Map01FieldBinding::Records,
     Map01FieldBinding::Count},
    {"map00.rso", Map00FieldBinding::Base, Map00FieldBinding::Text, Map00FieldBinding::Size, Map00FieldBinding::Prolog, Map00FieldBinding::Checksum, false, Map00FieldBinding::Records,
     Map00FieldBinding::Count},
    {"map02.rso", Map02FieldBinding::Base, Map02FieldBinding::Text, Map02FieldBinding::Size, Map02FieldBinding::Prolog, Map02FieldBinding::Checksum, false, Map02FieldBinding::Records,
     Map02FieldBinding::Count},
    {"map03.rso", Map03FieldBinding::Base, Map03FieldBinding::Text, Map03FieldBinding::Size, Map03FieldBinding::Prolog, Map03FieldBinding::Checksum, false, Map03FieldBinding::Records,
     Map03FieldBinding::Count},
    {"map04.rso", Map04FieldBinding::Base, Map04FieldBinding::Text, Map04FieldBinding::Size, Map04FieldBinding::Prolog, Map04FieldBinding::Checksum, false, Map04FieldBinding::Records,
     Map04FieldBinding::Count},
    {"map05.rso", Map05FieldBinding::Base, Map05FieldBinding::Text, Map05FieldBinding::Size, Map05FieldBinding::Prolog, Map05FieldBinding::Checksum, false, Map05FieldBinding::Records,
     Map05FieldBinding::Count},
    {"map06.rso", Map06FieldBinding::Base, Map06FieldBinding::Text, Map06FieldBinding::Size, Map06FieldBinding::Prolog, Map06FieldBinding::Checksum, false, Map06FieldBinding::Records,
     Map06FieldBinding::Count},
    {"map07.rso", Map07FieldBinding::Base, Map07FieldBinding::Text, Map07FieldBinding::Size, Map07FieldBinding::Prolog, Map07FieldBinding::Checksum, false, Map07FieldBinding::Records,
     Map07FieldBinding::Count},
    {"map08.rso", Map08FieldBinding::Base, Map08FieldBinding::Text, Map08FieldBinding::Size, Map08FieldBinding::Prolog, Map08FieldBinding::Checksum, false, Map08FieldBinding::Records,
     Map08FieldBinding::Count},
    {"map09.rso", Map09FieldBinding::Base, Map09FieldBinding::Text, Map09FieldBinding::Size, Map09FieldBinding::Prolog, Map09FieldBinding::Checksum, false, Map09FieldBinding::Records,
     Map09FieldBinding::Count},
    {"map10.rso", Map10FieldBinding::Base, Map10FieldBinding::Text, Map10FieldBinding::Size, Map10FieldBinding::Prolog, Map10FieldBinding::Checksum, false, Map10FieldBinding::Records,
     Map10FieldBinding::Count},
    {"map11.rso", Map11FieldBinding::Base, Map11FieldBinding::Text, Map11FieldBinding::Size, Map11FieldBinding::Prolog, Map11FieldBinding::Checksum, false, Map11FieldBinding::Records,
     Map11FieldBinding::Count},
    {"net_data.rso", NetDataBinding::Base, NetDataBinding::Text, NetDataBinding::Size, NetDataBinding::Prolog, NetDataBinding::Checksum, false, NetDataBinding::Records, NetDataBinding::Count},
    {"map_town.rso", MapTownOnlineBinding::Base, MapTownOnlineBinding::Text, MapTownOnlineBinding::Size, MapTownOnlineBinding::Prolog, MapTownOnlineBinding::Checksum, false,
     MapTownOnlineBinding::Records, MapTownOnlineBinding::Count},
    // Loc Lac after a quest, at net_data's base.
    {"map_town.rso", MapTownQuestBinding::Base, MapTownQuestBinding::Text, MapTownQuestBinding::Size, MapTownQuestBinding::Prolog, MapTownQuestBinding::Checksum, false,
     MapTownQuestBinding::Records, MapTownQuestBinding::Count},
};

uint64_t TextChecksum(uint32_t text, uint32_t size) {
    const auto* bytes = Memory::GetPointer(text, size);
    uint64_t checksum = 0xCBF29CE484222325ULL;

    for (uint32_t i = 0; i < size; ++i)
        checksum = (checksum ^ bytes[i]) * 0x100000001B3ULL;

    return checksum;
}
} // namespace

void RecompMod::CheckRsoExecution(uint32_t address) {
    for (const auto& module : modules)
        if (module.active && address >= module.text && address < module.text + module.size)
            return;
    for (const auto& module : modules) {
        if (address < module.text || address >= module.text + module.size)
            continue;
        // The prolog verifies the new image before entering any translated code.
        if (address == module.prolog)
            return;

        MH3_THROW(std::runtime_error(std::string("Execution of unlinked ") + module.name + " at " + std::to_string(address)));
    }
}

// Keep the original SDK loader/relocator and verify each lifetime independently.
static void VerifyModule(CpuContext* cpu, const char* name, uint32_t base, uint32_t text, uint32_t size, uint64_t expected) {
    if (cpu->gpr[3] != base)
        MH3_THROW(std::runtime_error(std::string(name) + " loaded at an uncompiled address"));

    if (const uint64_t checksum = TextChecksum(text, size); checksum != expected) {
        char where[96];
        std::snprintf(where, sizeof(where), " (base %08X, text checksum %016llX)", base, static_cast<unsigned long long>(checksum));
        MH3_THROW(std::runtime_error(std::string(name) + " linked text differs from static translation" + where));
    }

    Module* profile = nullptr;

    for (auto& module : modules) {
        if (module.base == base && module.text == text && module.size == size && module.checksum == expected)
            profile = &module;
        else if (module.active && text < module.text + module.size && module.text < text + size)
            MH3_THROW(std::runtime_error("Cannot activate overlapping RSO lifetimes"));
    }

    if (!profile)
        MH3_THROW(std::runtime_error("RSO binding has no lifetime profile"));

    RecompMod::RegisterExecutableRange(text, text + size, name);
    profile->active = true;

    // The village, or the City's network screen.
    if (std::string_view(name) == "map_village.rso" || std::string_view(name) == "net_data.rso")
        FinishVillageBoot();
    // An imported language's texts, into the module's pointers once it is
    // linked: every load, wherever it is linked (quest_data has a second
    // lifetime in the field, the result screen's).
    if (const std::string_view module(name); module == "demo_data.rso")
        LanguagePack::PatchDemoData(base);
    else if (module.starts_with("quest_data.rso"))
        LanguagePack::PatchQuestData(base);
    else if (module == "com_data.rso")
        LanguagePack::PatchComData(base);
    else if (module == "net_data.rso")
        LanguagePack::PatchNetData(base);
    // The map's loading screen: extract the audio streams it played before.
    if (std::string_view(name).starts_with("map"))
        if (auto* cache = GameAssetCache())
            cache->PrefetchStreams(name);
    std::cerr << "MH3 RSO: verified " << name << " static binding\n";
}

bool RecompMod::RsoLinked(std::string_view name) {
    return std::any_of(std::begin(modules), std::end(modules), [&](const Module& module) { return module.active && name == module.name; });
}

bool RecompMod::TryDispatchRsoOverlay(uint32_t address, CpuContext* cpu) {
    Module* owner = nullptr;

    for (auto& module : modules)
        if (module.active && address >= module.text && address < module.text + module.size) {
            owner = &module;
            break;
        }
    if (owner && !owner->records)
        return false;

    if (!owner) {
        // The field maps (mapNN.rso) all load at one base with the prolog at
        // the same place: the linked text tells them apart.
        Module* candidate = nullptr;

        for (auto& module : modules) {
            if (!module.records || address != module.prolog || cpu->gpr[3] != module.base)
                continue;

            if (!candidate)
                candidate = &module;

            if (TextChecksum(module.text, module.size) == module.checksum) {
                candidate = &module;
                break;
            }
        }

        if (candidate) {
            VerifyModule(cpu, candidate->name, candidate->base, candidate->text, candidate->size, candidate->checksum);
            owner = candidate;
        }
    }

    if (!owner)
        return false;

    const auto* end = owner->records + owner->count;
    const auto* record = std::lower_bound(owner->records, end, address, [](const RawDispatchRecord& candidate, uint32_t target) { return candidate.address < target; });

    if (record != end && record->address == address)
        return TryDispatchRawCpuTarget(record, cpu);
    // An active overlay must never fall through to an overlapping boot image.
    ReportMissingCpuTarget(address, cpu);
}

void RunRsoOverlaySelfTests(CpuContext* cpu) {
    using namespace MapVillageBinding;
    const auto saved = *cpu;
    auto& demo = modules[3];
    auto& overlay = modules[5];

    if (demo.active || overlay.active)
        MH3_THROW(std::runtime_error("Overlay tests require an unloaded runtime"));

    struct Restore {
        CpuContext* cpu;
        CpuContext saved;
        Module& demo;
        Module& overlay;
        ~Restore() {
            *cpu = saved;
            demo.active = false;
            overlay.active = false;
        }
    } restore{cpu, saved, demo, overlay};
    cpu->gpr[3] = Base;
    demo.active = true;

    if (RecompMod::TryDispatchRsoOverlay(Prolog, cpu))
        MH3_THROW(std::runtime_error("Village overlay intercepted the active demo image"));

    demo.active = false;

    if (CheckRejections && (!Rejects([&] { RecompMod::TryDispatchRsoOverlay(Prolog, cpu); }) || overlay.active))
        MH3_THROW(std::runtime_error("Overlay accepted an unverified image"));
    // Exercise the generated register-global-object leaf under an active overlay
    // fixture. Its address overlaps demo code; only the overlay entry may run.
    overlay.active = true;
    constexpr uint32_t chain = 0x8097E2E0, node = 0x80006000;
    const uint32_t oldChain = Memory::Read32(chain);
    Memory::Write32(chain, 0x11223344);
    cpu->gpr[3] = 0xA5;
    cpu->gpr[4] = 0xB6;
    cpu->gpr[5] = node;
    const bool dispatched = RecompMod::TryDispatchRsoOverlay(Text, cpu);
    const bool correct = Memory::Read32(chain) == node && Memory::Read32(node) == 0x11223344 && Memory::Read32(node + 4) == 0xB6 && Memory::Read32(node + 8) == 0xA5;
    Memory::Write32(chain, oldChain);

    if (!dispatched || !correct)
        MH3_THROW(std::runtime_error("Overlay dispatch selected the wrong compiled image"));

    overlay.active = false;
    cpu->gpr[3] = QuestFieldBinding::Base;
    modules[2].active = true;
    const bool stoleLobby = RecompMod::TryDispatchRsoOverlay(QuestFieldBinding::Prolog, cpu);
    modules[2].active = false;

    if (stoleLobby)
        MH3_THROW(std::runtime_error("Field quest overlay intercepted active lobby code"));

    if (CheckRejections && (!Rejects([&] { RecompMod::TryDispatchRsoOverlay(QuestFieldBinding::Prolog, cpu); }) || modules[6].active))
        MH3_THROW(std::runtime_error("Field quest overlay accepted an unverified image"));
}

extern "C" void func_804DB614(CpuContext*);
extern "C" void MH3_RSOUnlink(CpuContext* cpu) {
    Module* unloading = nullptr;

    for (auto& module : modules)
        if (module.active && module.base == cpu->gpr[3])
            unloading = &module;
    // The SDK returns false for a module absent from its list. Preserve that
    // behavior without changing the verified lifetime in the host registry.
    if (unloading && (Memory::Read32(unloading->base) || Memory::Read32(unloading->base + 4))) {
        if (!unloading->active || TextChecksum(unloading->text, unloading->size) != unloading->checksum)
            MH3_THROW(std::runtime_error(std::string("Cannot unlink unverified ") + unloading->name));

        unloading->active = false;
        RecompMod::UnregisterExecutableRange(unloading->text, unloading->text + unloading->size);
    } else
        unloading = nullptr;

    func_804DB614(cpu);

    if (unloading) {
        if (cpu->gpr[3] != 1)
            MH3_THROW(std::runtime_error("RSO unlink did not complete"));

        std::cerr << "MH3 RSO: unlinked " << unloading->name << " static binding\n";
    }
}
REGISTER_NATIVE_FUNCTION_AS(0x804DB614, MH3_RSOUnlink, "MH3_RSOUnlink");

extern "C" void func_8081A8A4(CpuContext*);
extern "C" void MH3_HbmProlog(CpuContext* cpu) {
    using namespace HbmBinding;
    VerifyModule(cpu, "hbm_data.rso", Base, Text, Size, Checksum);
    func_8081A8A4(cpu);
}
REGISTER_NATIVE_FUNCTION_AS(0x8081A8A4, MH3_HbmProlog, "MH3_HbmProlog");

extern "C" void func_8086907C(CpuContext*);
extern "C" void MH3_ComProlog(CpuContext* cpu) {
    using namespace ComBinding;
    VerifyModule(cpu, "com_data.rso", Base, Text, Size, Checksum);
    func_8086907C(cpu);
}
REGISTER_NATIVE_FUNCTION_AS(0x8086907C, MH3_ComProlog, "MH3_ComProlog");

extern "C" void func_808C7ED8(CpuContext*);
extern "C" void MH3_LobbyProlog(CpuContext* cpu) {
    using namespace LobbyBinding;
    VerifyModule(cpu, "lobby_data.rso", Base, Text, Size, Checksum);
    func_808C7ED8(cpu);
}
REGISTER_NATIVE_FUNCTION_AS(0x808C7ED8, MH3_LobbyProlog, "MH3_LobbyProlog");

extern "C" void func_80992FC8(CpuContext*);
extern "C" void MH3_DemoProlog(CpuContext* cpu) {
    using namespace DemoBinding;
    VerifyModule(cpu, "demo_data.rso", Base, Text, Size, Checksum);
    func_80992FC8(cpu);
}
REGISTER_NATIVE_FUNCTION_AS(0x80992FC8, MH3_DemoProlog, "MH3_DemoProlog");

extern "C" void func_809D60C4(CpuContext*);
extern "C" void MH3_QuestProlog(CpuContext* cpu) {
    using namespace QuestBinding;
    VerifyModule(cpu, "quest_data.rso", Base, Text, Size, Checksum);
    func_809D60C4(cpu);
}
REGISTER_NATIVE_FUNCTION_AS(0x809D60C4, MH3_QuestProlog, "MH3_QuestProlog");
