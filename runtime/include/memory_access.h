#pragma once

// Guest memory access for translated code and the runtime.
//
// MemoryInline is what translated code uses: guest memory is mapped flat
// (guest_flat_memory.h), so an access is a byte swap around
// `*(T*)(kGuestBase + addr)` - no page table, no bias lookup, no check. An
// access to hardware or to any unmapped address faults and is reported.
//
// MemoryHw has the same helper names and is used by the translated functions
// listed in runtime/src/hardware_access.inc (the translator requalifies their
// MemoryInline:: and PPC_Psq* helpers): a hardware address goes to the device
// models (HardwareRead/HardwareWrite in memory.cpp), anything else is the
// same flat access.
//
// Memory::Read*/Write* is the host API for native runtime code: hardware goes
// to the device models, RAM (physical aliases included) is read directly, and
// anything else throws Memory::AccessViolation.
#include "guest_flat_memory.h"
#include "memory.h"
#include "recomp_mod_loader.h"
#include "gx_panic.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

// Translator-lowered GX FIFO writes are fatal, including coalesced stores and
// GX leaf functions that the translator inlined before native interception.
// Retain the window's ABI until all previously generated shards are rebuilt.
struct GxFifoWindow {
    uint8_t* next;
    uint8_t* end;
};

extern GxFifoWindow gGxFifoWindow;
extern "C" {
void GX_HLE_FIFO_WriteFull(const uint8_t* data, uint32_t sizeBytes);
inline void GX_HLE_FIFO_WriteBytesInline(const uint8_t* bytes, uint32_t size) {
    (void)bytes;
    (void)size;
    PanicLegacyGx("GX FIFO write (translated scalar or burst)");
}

inline void GX_HLE_FIFO_WriteBurst(const uint8_t* data, uint32_t sizeBytes) {
    GX_HLE_FIFO_WriteBytesInline(data, sizeBytes);
}

inline void GX_HLE_FIFO_Write8(uint8_t val) {
    GX_HLE_FIFO_WriteBytesInline(&val, 1);
}

inline void GX_HLE_FIFO_Write16(uint16_t val) {
    const uint16_t bytes = __builtin_bswap16(val);
    GX_HLE_FIFO_WriteBytesInline(reinterpret_cast<const uint8_t*>(&bytes), 2);
}

inline void GX_HLE_FIFO_Write32(uint32_t val) {
    const uint32_t bytes = __builtin_bswap32(val);
    GX_HLE_FIFO_WriteBytesInline(reinterpret_cast<const uint8_t*>(&bytes), 4);
}

inline void GX_HLE_FIFO_WriteFloat(float val) {
    uint32_t bits;
    std::memcpy(&bits, &val, 4);
    GX_HLE_FIFO_Write32(bits);
}
}

#define MKW_MEMORY_FORCE_INLINE __attribute__((always_inline)) inline
#define MKW_MEMORY_NO_INLINE __attribute__((noinline))
#define MKW_MEMORY_COLD __attribute__((cold))

namespace MemoryInline {

// Guest-address byte order. Distinct from isa/big_endian.h, which is the
// host-pointer codec; do not "unify" them.
inline uint16_t ByteSwap16(uint16_t value) {
    return __builtin_bswap16(value);
}

inline uint32_t ByteSwap32(uint32_t value) {
    return __builtin_bswap32(value);
}

inline uint64_t ByteSwap64(uint64_t value) {
    return __builtin_bswap64(value);
}

template <typename T>
inline T MaybeByteSwap(T value) {
    if constexpr (sizeof(T) == 2)
        return static_cast<T>(ByteSwap16(static_cast<uint16_t>(value)));
    else if constexpr (sizeof(T) == 4)
        return static_cast<T>(ByteSwap32(static_cast<uint32_t>(value)));
    else if constexpr (sizeof(T) == 8)
        return static_cast<T>(ByteSwap64(static_cast<uint64_t>(value)));
    else
        return value;
}

// Guest bytes, halfwords, words and doublewords are read and written as host
// values: a direct load or store at the host address, byte-swapped. may_alias,
// as translated code reaches the same bytes through every width; aligned(1),
// as PowerPC takes misaligned accesses and the game uses them (0x800CF448
// reads a word pair at 0x8061B2B2 at boot). The Cortex-A9 takes those in
// single loads and stores (a doubleword in two LDR/STR), but not merged into
// LDRD/LDM, which a natural alignment would let the compiler do. Debug builds
// (no NDEBUG) and MH3_CHECK_ALIGNMENT builds report the first misaligned
// access of each translated function.
typedef uint8_t __attribute__((may_alias)) HostByte;
typedef uint16_t __attribute__((may_alias, aligned(1))) HostHalf;
typedef uint32_t __attribute__((may_alias, aligned(1))) HostWord;
typedef uint64_t __attribute__((may_alias, aligned(1))) HostDouble;

MKW_MEMORY_NO_INLINE MKW_MEMORY_COLD void ReportMisalignedAccess(const void* host, uint32_t size);

template <typename T>
MKW_MEMORY_FORCE_INLINE void CheckAligned([[maybe_unused]] const uint8_t* host) {
#if !defined(NDEBUG) || defined(MH3_CHECK_ALIGNMENT)
    if (reinterpret_cast<uintptr_t>(host) & (sizeof(T) - 1)) [[unlikely]]
        ReportMisalignedAccess(host, sizeof(T));
#endif
}

// The guest-order value at `host`.
template <typename T>
MKW_MEMORY_FORCE_INLINE T HostLoad(const uint8_t* host) {
    static_assert(sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 || sizeof(T) == 8);

    if constexpr (sizeof(T) == 1)
        return static_cast<T>(*reinterpret_cast<const HostByte*>(host));

    CheckAligned<T>(host);

    if constexpr (sizeof(T) == 2)
        return static_cast<T>(*reinterpret_cast<const HostHalf*>(host));
    else if constexpr (sizeof(T) == 4)
        return static_cast<T>(*reinterpret_cast<const HostWord*>(host));
    else
        return static_cast<T>(*reinterpret_cast<const HostDouble*>(host));
}

template <typename T>
MKW_MEMORY_FORCE_INLINE void HostStore(uint8_t* host, T value) {
    static_assert(sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 || sizeof(T) == 8);

    if constexpr (sizeof(T) == 1) {
        *reinterpret_cast<HostByte*>(host) = static_cast<uint8_t>(value);
        return;
    }

    CheckAligned<T>(host);

    if constexpr (sizeof(T) == 2)
        *reinterpret_cast<HostHalf*>(host) = static_cast<uint16_t>(value);
    else if constexpr (sizeof(T) == 4)
        *reinterpret_cast<HostWord*>(host) = static_cast<uint32_t>(value);
    else
        *reinterpret_cast<HostDouble*>(host) = static_cast<uint64_t>(value);
}

// Gekko stfs conversion is a bit-level narrowing operation.  In particular it
// does not behave like a host double-to-float cast for values which were left
// in double precision, and it has hardware-tested handling for tiny values.
MKW_MEMORY_FORCE_INLINE uint32_t ConvertPpcDoubleToSingleBits(double value) {
    // A value that is exactly a single (every lfs result and single-precision
    // op) narrows to that single's bits, subnormals and NaNs included, and the
    // bit narrowing below gives those same bits. When the caller's value is a
    // widened float, the round trip folds to the value itself and the bit
    // compare to a constant true: the store is the float's bits, with no
    // conversion and no compare. (A floating compare can't fold, since a NaN
    // fails it: that left a vcmp and an FPSCR read on each such store.)
    // Otherwise the test isn't constant and the narrowing runs alone.
    const float single = static_cast<float>(value);
    const double widened = static_cast<double>(single);
    uint64_t bits = 0, widenedBits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    std::memcpy(&widenedBits, &widened, sizeof(widenedBits));

    if (__builtin_constant_p(widenedBits == bits) && widenedBits == bits) {
        uint32_t singleBits;
        std::memcpy(&singleBits, &single, sizeof(singleBits));
        return singleBits;
    }

    // In 32-bit halves: as 64-bit operations, clang moves them to NEON.
    const uint32_t high = static_cast<uint32_t>(bits >> 32), low = static_cast<uint32_t>(bits);
    const uint32_t exponent = (high >> 20) & 0x7FFu;

    // The subnormal-single arm applies to exactly the exponents 874..896; every
    // other exponent takes the plain sign/exponent/fraction narrowing below.
    // Inside that window the exponent field is nonzero, so the magnitude cannot
    // be zero and needs no separate test - the zero case (exponent 0) reaches
    // the narrowing exactly as it did when the two arms shared that test.
    if (exponent - 874u <= 22u) [[unlikely]] {
        const uint32_t narrowed = 0x80000000u | ((high & 0x000FFFFFu) << 11) | (low >> 21);
        return (narrowed >> (905u - exponent)) | (high & 0x80000000u);
    }

    // Results below the documented conversion range are architecturally
    // undefined; this is the behavior measured on Gekko/Broadway hardware.
    return (high & 0xC0000000u) | ((high << 3) & 0x3FFFFFF8u) | (low >> 29);
}

MKW_MEMORY_FORCE_INLINE float PpcSingleBitsToFloat(uint32_t bits) {
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

#ifdef MH3_WRITE_WATCH
// Debug build (MH3_WRITE_WATCH): guest stores into [start, start + length)
// are reported with the translated function doing them. With its list=
// option, only the listed words of the range: one bit per word
// from `start` in g_writeWatchWords.
inline uint32_t g_writeWatchStart = 0, g_writeWatchLength = 0;
inline const uint8_t* g_writeWatchWords = nullptr;
MKW_MEMORY_FORCE_INLINE bool WriteWatched(uint32_t address) {
    const uint32_t offset = address - g_writeWatchStart;

    if (offset >= g_writeWatchLength)
        return false;

    return !g_writeWatchWords || (g_writeWatchWords[offset >> 5] >> ((offset >> 2) & 7) & 1);
}

void RecordWatchedWrite(uint32_t address, uint32_t size, uint64_t value, const void* hostCaller);

// Out of line so its return address is the translated function.
MKW_MEMORY_NO_INLINE MKW_MEMORY_COLD void NoteWatchedWrite(uint32_t address, uint32_t size, uint64_t value);
#endif

// Translated code addresses cached MEM1 and MEM2 (GuestFlat::HostCached, one
// add); the functions listed in runtime/src/alias_access.inc, which also use
// the uncached, physical or locked-cache aliases, use the Alias forms
// (MemoryAlias, MemoryHw), which GuestFlat::Host folds.
template <typename T>
MKW_MEMORY_FORCE_INLINE T FlatLoadAlias(uint32_t address) {
    return MaybeByteSwap(HostLoad<T>(GuestFlat::Host(address)));
}

template <typename T>
MKW_MEMORY_FORCE_INLINE void FlatStoreAlias(uint32_t address, T value) {
#ifdef MH3_WRITE_WATCH
    if (WriteWatched(address) || WriteWatched(address + sizeof(T) - 1)) [[unlikely]]
        NoteWatchedWrite(address, sizeof(T), static_cast<uint64_t>(value));
#endif
    HostStore(GuestFlat::Host(address), MaybeByteSwap(value));
}

template <typename T>
MKW_MEMORY_FORCE_INLINE T FlatLoad(uint32_t address) {
    MH3_NOTE_GUEST_ALIAS(address);
    return MaybeByteSwap(HostLoad<T>(GuestFlat::HostCached(address)));
}

template <typename T>
MKW_MEMORY_FORCE_INLINE void FlatStore(uint32_t address, T value) {
    MH3_NOTE_GUEST_ALIAS(address);
#ifdef MH3_WRITE_WATCH
    if (WriteWatched(address) || WriteWatched(address + sizeof(T) - 1)) [[unlikely]]
        NoteWatchedWrite(address, sizeof(T), static_cast<uint64_t>(value));
#endif
    HostStore(GuestFlat::HostCached(address), MaybeByteSwap(value));
}

// The host address of a paired-single access (ppc_isa_quantized_access.inc).
MKW_MEMORY_FORCE_INLINE uint8_t* PsqHost(uint32_t address) {
    MH3_NOTE_GUEST_ALIAS(address);
    return GuestFlat::HostCached(address);
}

MKW_MEMORY_FORCE_INLINE uint8_t FlatRead8(uint32_t a) {
    return FlatLoad<uint8_t>(a);
}

MKW_MEMORY_FORCE_INLINE uint16_t FlatRead16(uint32_t a) {
    return FlatLoad<uint16_t>(a);
}

MKW_MEMORY_FORCE_INLINE uint32_t FlatRead32(uint32_t a) {
    return FlatLoad<uint32_t>(a);
}

MKW_MEMORY_FORCE_INLINE uint64_t FlatRead64(uint32_t a) {
    return FlatLoad<uint64_t>(a);
}

MKW_MEMORY_FORCE_INLINE float FlatReadFloat32(uint32_t a) {
    return PpcSingleBitsToFloat(FlatLoad<uint32_t>(a));
}

MKW_MEMORY_FORCE_INLINE double FlatReadFloat64(uint32_t a) {
    const uint64_t bits = FlatLoad<uint64_t>(a);
    double value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

MKW_MEMORY_FORCE_INLINE void FlatWrite8(uint32_t a, uint8_t v) {
    FlatStore<uint8_t>(a, v);
}

MKW_MEMORY_FORCE_INLINE void FlatWrite16(uint32_t a, uint16_t v) {
    FlatStore<uint16_t>(a, v);
}

MKW_MEMORY_FORCE_INLINE void FlatWrite32(uint32_t a, uint32_t v) {
    FlatStore<uint32_t>(a, v);
}

MKW_MEMORY_FORCE_INLINE void FlatWrite64(uint32_t a, uint64_t v) {
    FlatStore<uint64_t>(a, v);
}

MKW_MEMORY_FORCE_INLINE void FlatWriteFloat32(uint32_t a, double v) {
    FlatStore<uint32_t>(a, ConvertPpcDoubleToSingleBits(v));
}

MKW_MEMORY_FORCE_INLINE void FlatWriteFloat64(uint32_t a, double v) {
    uint64_t bits;
    std::memcpy(&bits, &v, sizeof(bits));
    FlatStore<uint64_t>(a, bits);
}

// The translator's proven-RAM store family (r1-relative stack slots). With
// nothing to check on any store, it is the same access as FlatWrite*.
MKW_MEMORY_FORCE_INLINE void FlatWriteRam8(uint32_t a, uint8_t v) {
    FlatWrite8(a, v);
}

MKW_MEMORY_FORCE_INLINE void FlatWriteRam16(uint32_t a, uint16_t v) {
    FlatWrite16(a, v);
}

MKW_MEMORY_FORCE_INLINE void FlatWriteRam32(uint32_t a, uint32_t v) {
    FlatWrite32(a, v);
}

MKW_MEMORY_FORCE_INLINE void FlatWriteRam64(uint32_t a, uint64_t v) {
    FlatWrite64(a, v);
}

MKW_MEMORY_FORCE_INLINE void FlatWriteRamFloat32(uint32_t a, double v) {
    FlatWriteFloat32(a, v);
}

MKW_MEMORY_FORCE_INLINE void FlatWriteRamFloat64(uint32_t a, double v) {
    FlatWriteFloat64(a, v);
}

// Stack slots: ordinary guest memory.
inline uint8_t ReadStack8(uint32_t a) {
    return FlatRead8(a);
}

inline uint16_t ReadStack16(uint32_t a) {
    return FlatRead16(a);
}

inline uint32_t ReadStack32(uint32_t a) {
    return FlatRead32(a);
}

inline uint64_t ReadStack64(uint32_t a) {
    return FlatRead64(a);
}

inline void WriteStack8(uint32_t a, uint8_t v) {
    FlatWrite8(a, v);
}

inline void WriteStack16(uint32_t a, uint16_t v) {
    FlatWrite16(a, v);
}

inline void WriteStack32(uint32_t a, uint32_t v) {
    FlatWrite32(a, v);
}

inline void WriteStack64(uint32_t a, uint64_t v) {
    FlatWrite64(a, v);
}

inline void WriteStackFloat32(uint32_t a, double v) {
    FlatWriteFloat32(a, v);
}

inline void WriteStackFloat64(uint32_t a, double v) {
    FlatWriteFloat64(a, v);
}

// Resolved ranges: the translator resolves `base + minOffset` once and then
// addresses the range as host + constant. A null host (a range that wraps
// past 0xFFFFFFFF) sends each access through the guest address instead.
MKW_MEMORY_FORCE_INLINE uint8_t* ResolveRangeHost(uint32_t base, int32_t minOffset, uint32_t length, bool, bool) {
    const uint32_t guestStart = base + static_cast<uint32_t>(minOffset);

    if (length == 0 || guestStart > UINT32_MAX - (length - 1)) [[unlikely]]
        return nullptr;
    return GuestFlat::Host(guestStart);
}

template <typename T>
MKW_MEMORY_FORCE_INLINE bool ReadResolvedScalar(uint8_t* host, uint32_t rangeOffset, T& outValue) {
    if (!host)
        return false;

    outValue = MaybeByteSwap(HostLoad<T>(host + rangeOffset));
    return true;
}

template <typename T>
MKW_MEMORY_FORCE_INLINE bool WriteResolvedScalar(uint8_t* host, uint32_t rangeOffset, T value) {
    if (!host)
        return false;
#ifdef MH3_WRITE_WATCH
    return false; // every store goes through FlatStore's watch
#endif
    HostStore(host + rangeOffset, MaybeByteSwap(value));
    return true;
}

template <typename T>
MKW_MEMORY_FORCE_INLINE T ReadResolved(uint8_t* host, uint32_t rangeOffset, uint32_t address) {
    T value{};

    if (ReadResolvedScalar(host, rangeOffset, value))
        return value;

    return FlatLoad<T>(address);
}

template <typename T>
MKW_MEMORY_FORCE_INLINE void WriteResolved(uint8_t* host, uint32_t rangeOffset, uint32_t address, T value) {
    if (!WriteResolvedScalar(host, rangeOffset, value))
        FlatStore<T>(address, value);
}

MKW_MEMORY_FORCE_INLINE uint8_t ReadResolved8(uint8_t* r, uint32_t o, uint32_t a) {
    return ReadResolved<uint8_t>(r, o, a);
}

MKW_MEMORY_FORCE_INLINE uint16_t ReadResolved16(uint8_t* r, uint32_t o, uint32_t a) {
    return ReadResolved<uint16_t>(r, o, a);
}

MKW_MEMORY_FORCE_INLINE uint32_t ReadResolved32(uint8_t* r, uint32_t o, uint32_t a) {
    return ReadResolved<uint32_t>(r, o, a);
}

MKW_MEMORY_FORCE_INLINE uint64_t ReadResolved64(uint8_t* r, uint32_t o, uint32_t a) {
    return ReadResolved<uint64_t>(r, o, a);
}

MKW_MEMORY_FORCE_INLINE float ReadResolvedFloat32(uint8_t* r, uint32_t o, uint32_t a) {
    return PpcSingleBitsToFloat(ReadResolved<uint32_t>(r, o, a));
}

MKW_MEMORY_FORCE_INLINE double ReadResolvedFloat64(uint8_t* r, uint32_t o, uint32_t a) {
    const uint64_t bits = ReadResolved<uint64_t>(r, o, a);
    double value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

MKW_MEMORY_FORCE_INLINE void WriteResolved8(uint8_t* r, uint32_t o, uint32_t a, uint8_t v) {
    WriteResolved(r, o, a, v);
}

MKW_MEMORY_FORCE_INLINE void WriteResolved16(uint8_t* r, uint32_t o, uint32_t a, uint16_t v) {
    WriteResolved(r, o, a, v);
}

MKW_MEMORY_FORCE_INLINE void WriteResolved32(uint8_t* r, uint32_t o, uint32_t a, uint32_t v) {
    WriteResolved(r, o, a, v);
}

MKW_MEMORY_FORCE_INLINE void WriteResolved64(uint8_t* r, uint32_t o, uint32_t a, uint64_t v) {
    WriteResolved(r, o, a, v);
}

MKW_MEMORY_FORCE_INLINE void WriteResolvedFloat32(uint8_t* r, uint32_t o, uint32_t a, double v) {
    WriteResolved<uint32_t>(r, o, a, ConvertPpcDoubleToSingleBits(v));
}

MKW_MEMORY_FORCE_INLINE void WriteResolvedFloat64(uint8_t* r, uint32_t o, uint32_t a, double v) {
    uint64_t bits;
    std::memcpy(&bits, &v, sizeof(bits));
    WriteResolved<uint64_t>(r, o, a, bits);
}

// Two adjacent words (or halfwords) as one access. `valid` false (a null
// range) makes the caller fall back to the two single accesses.
struct ResolvedLoadPair {
    uint32_t first = 0;
    uint32_t second = 0;
    bool valid = false;
};

MKW_MEMORY_FORCE_INLINE ResolvedLoadPair ReadResolvedPair16(uint8_t* host, uint32_t rangeOffset) {
    if (!host)
        return {};

    // Two halfwords: only halfword-aligned, which the aligned(1) word allows.
    const uint32_t packed = ByteSwap32(*reinterpret_cast<const HostWord*>(host + rangeOffset));
    return {packed >> 16, packed & 0xFFFFu, true};
}

MKW_MEMORY_FORCE_INLINE ResolvedLoadPair ReadResolvedPair32(uint8_t* host, uint32_t rangeOffset) {
    uint64_t packed = 0;

    if (!ReadResolvedScalar(host, rangeOffset, packed))
        return {};

    return {static_cast<uint32_t>(packed >> 32), static_cast<uint32_t>(packed), true};
}

MKW_MEMORY_FORCE_INLINE bool WriteResolvedPair16(uint8_t* host, uint32_t rangeOffset, uint32_t packed) {
    if (!host)
        return false;
#ifdef MH3_WRITE_WATCH
    return false; // every store goes through FlatStore's watch
#endif
    *reinterpret_cast<HostWord*>(host + rangeOffset) = ByteSwap32(packed);
    return true;
}

MKW_MEMORY_FORCE_INLINE bool WriteResolvedPair32(uint8_t* host, uint32_t rangeOffset, uint64_t packed) {
    return WriteResolvedScalar(host, rangeOffset, packed);
}

// The paired-single helpers (isa/ppc_isa_quantized.h) address memory through
// these: GuestFlat::Host directly unless PsqHardware, a guest access otherwise.
constexpr bool PsqHardware(uint32_t) {
    return false;
}

template <typename T>
MKW_MEMORY_FORCE_INLINE T PsqLoad(uint32_t address) {
    return FlatLoad<T>(address);
}

template <typename T>
MKW_MEMORY_FORCE_INLINE void PsqStore(uint32_t address, T value) {
    FlatStore<T>(address, value);
}

} // namespace MemoryInline

// The device models, in memory.cpp: MMIO registers, the GX FIFO and the EFB.
// An address no device claims throws Memory::AccessViolation.
template <typename T>
MKW_MEMORY_NO_INLINE MKW_MEMORY_COLD T HardwareRead(uint32_t address);
template <typename T>
MKW_MEMORY_NO_INLINE MKW_MEMORY_COLD void HardwareWrite(uint32_t address, T value);

namespace MemoryHw {
// Helpers without memory access (byte swaps, float narrowing, the pair
// struct) are MemoryInline's.
using namespace MemoryInline;

template <typename T>
MKW_MEMORY_FORCE_INLINE T Load(uint32_t address) {
    if (GuestFlat::IsHardwareAddress(address)) [[unlikely]]
        return HardwareRead<T>(address);
    return MemoryInline::FlatLoadAlias<T>(address);
}

template <typename T>
MKW_MEMORY_FORCE_INLINE void Store(uint32_t address, T value) {
    if (GuestFlat::IsHardwareAddress(address)) [[unlikely]] {
        HardwareWrite<T>(address, value);
        return;
    }

    MemoryInline::FlatStoreAlias<T>(address, value);
}

#include "memory_access_routed.inc"

// No resolved ranges: a range may cover hardware, so every access goes
// through its guest address.
MKW_MEMORY_FORCE_INLINE uint8_t* ResolveRangeHost(uint32_t, int32_t, uint32_t, bool, bool) {
    return nullptr;
}

MKW_MEMORY_FORCE_INLINE uint8_t ReadResolved8(uint8_t*, uint32_t, uint32_t a) {
    return FlatRead8(a);
}

MKW_MEMORY_FORCE_INLINE uint16_t ReadResolved16(uint8_t*, uint32_t, uint32_t a) {
    return FlatRead16(a);
}

MKW_MEMORY_FORCE_INLINE uint32_t ReadResolved32(uint8_t*, uint32_t, uint32_t a) {
    return FlatRead32(a);
}

MKW_MEMORY_FORCE_INLINE uint64_t ReadResolved64(uint8_t*, uint32_t, uint32_t a) {
    return FlatRead64(a);
}

MKW_MEMORY_FORCE_INLINE float ReadResolvedFloat32(uint8_t*, uint32_t, uint32_t a) {
    return FlatReadFloat32(a);
}

MKW_MEMORY_FORCE_INLINE double ReadResolvedFloat64(uint8_t*, uint32_t, uint32_t a) {
    return FlatReadFloat64(a);
}

MKW_MEMORY_FORCE_INLINE void WriteResolved8(uint8_t*, uint32_t, uint32_t a, uint8_t v) {
    FlatWrite8(a, v);
}

MKW_MEMORY_FORCE_INLINE void WriteResolved16(uint8_t*, uint32_t, uint32_t a, uint16_t v) {
    FlatWrite16(a, v);
}

MKW_MEMORY_FORCE_INLINE void WriteResolved32(uint8_t*, uint32_t, uint32_t a, uint32_t v) {
    FlatWrite32(a, v);
}

MKW_MEMORY_FORCE_INLINE void WriteResolved64(uint8_t*, uint32_t, uint32_t a, uint64_t v) {
    FlatWrite64(a, v);
}

MKW_MEMORY_FORCE_INLINE void WriteResolvedFloat32(uint8_t*, uint32_t, uint32_t a, double v) {
    FlatWriteFloat32(a, v);
}

MKW_MEMORY_FORCE_INLINE void WriteResolvedFloat64(uint8_t*, uint32_t, uint32_t a, double v) {
    FlatWriteFloat64(a, v);
}

MKW_MEMORY_FORCE_INLINE ResolvedLoadPair ReadResolvedPair16(uint8_t*, uint32_t) {
    return {};
}

MKW_MEMORY_FORCE_INLINE ResolvedLoadPair ReadResolvedPair32(uint8_t*, uint32_t) {
    return {};
}

MKW_MEMORY_FORCE_INLINE bool WriteResolvedPair16(uint8_t*, uint32_t, uint32_t) {
    return false;
}

MKW_MEMORY_FORCE_INLINE bool WriteResolvedPair32(uint8_t*, uint32_t, uint64_t) {
    return false;
}

// Paired singles: no direct host access for an address that may be hardware.
constexpr bool PsqHardware(uint32_t address) {
    return GuestFlat::IsHardwareAddress(address);
}

} // namespace MemoryHw

// The functions in runtime/src/alias_access.inc: guest RAM through any alias
// (uncached, physical, the locked cache), which GuestFlat::Host folds into
// the window; every other function addresses cached RAM with one add
// (MemoryInline). No hardware.
namespace MemoryAlias {
using namespace MemoryInline;

template <typename T>
MKW_MEMORY_FORCE_INLINE T Load(uint32_t address) {
    return MemoryInline::FlatLoadAlias<T>(address);
}

template <typename T>
MKW_MEMORY_FORCE_INLINE void Store(uint32_t address, T value) {
    MemoryInline::FlatStoreAlias<T>(address, value);
}

#include "memory_access_routed.inc"

constexpr bool PsqHardware(uint32_t) {
    return false;
}
} // namespace MemoryAlias

// Host API: hardware, RAM through any alias (physical included), or an
// AccessViolation.
namespace MemoryHost {
// Host code reads and writes guest RAM straight through the flat window, with
// no region checks (they took 12-16% of the devkit's game thread, inlined
// into the native ports' Memory::Read and Write calls), at cached MEM1 and
// MEM2 addresses only (GuestFlat::HostCached): the audit below found no other
// kind in boot, the title, the village or the Alatreon quest. Hardware
// registers have their own entry points (Memory::ReadHardware,
// WriteHardware).
//
// MH3_AUDIT_HOST_ACCESS keeps the checked path and reports each place that
// passes anything but a cached MEM1 or MEM2 address (memory.cpp), the way to
// find a caller that still needs its own path.
#ifdef MH3_AUDIT_HOST_ACCESS
MKW_MEMORY_NO_INLINE void AuditHostAccess(uint32_t address, size_t length);

template <typename T>
bool CachedRam(uint32_t address) {
    return address - 0x80000000u <= (24u << 20) - sizeof(T) || address - 0x90000000u <= (64u << 20) - sizeof(T);
}
#endif

template <typename T>
inline T Load(uint32_t address) {
#ifdef MH3_AUDIT_HOST_ACCESS
    if (!CachedRam<T>(address)) {
        AuditHostAccess(address, sizeof(T));

        if (const uint8_t* host = GuestFlat::HostPointer(address, sizeof(T)))
            return MemoryInline::MaybeByteSwap(MemoryInline::HostLoad<T>(host));

        return HardwareRead<T>(address);
    }
#endif
    return MemoryInline::MaybeByteSwap(MemoryInline::HostLoad<T>(GuestFlat::HostCached(address)));
}

template <typename T>
inline void Store(uint32_t address, T value) {
#ifdef MH3_AUDIT_HOST_ACCESS
    if (!CachedRam<T>(address)) {
        AuditHostAccess(address, sizeof(T));

        if (uint8_t* host = GuestFlat::HostPointer(address, sizeof(T))) {
            MemoryInline::HostStore(host, MemoryInline::MaybeByteSwap(value));
            return;
        }

        HardwareWrite<T>(address, value);
        return;
    }
#endif
#ifdef MH3_WRITE_WATCH
    MemoryInline::FlatStore<T>(address, value);
#else
    MemoryInline::HostStore(GuestFlat::HostCached(address), MemoryInline::MaybeByteSwap(value));
#endif
}
} // namespace MemoryHost

inline uint8_t Memory::Read8(uint32_t addr) {
    return MemoryHost::Load<uint8_t>(addr);
}

inline uint16_t Memory::Read16(uint32_t addr) {
    return MemoryHost::Load<uint16_t>(addr);
}

inline uint32_t Memory::Read32(uint32_t addr) {
    return MemoryHost::Load<uint32_t>(addr);
}

inline uint64_t Memory::Read64(uint32_t addr) {
    return MemoryHost::Load<uint64_t>(addr);
}

inline float Memory::ReadFloat32(uint32_t addr) {
    return MemoryInline::PpcSingleBitsToFloat(Read32(addr));
}

inline double Memory::ReadFloat64(uint32_t addr) {
    const uint64_t bits = Read64(addr);
    double value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

inline void Memory::Write8(uint32_t addr, uint8_t val) {
    MemoryHost::Store<uint8_t>(addr, val);
}

inline void Memory::Write16(uint32_t addr, uint16_t val) {
    MemoryHost::Store<uint16_t>(addr, val);
}

inline void Memory::Write32(uint32_t addr, uint32_t val) {
    MemoryHost::Store<uint32_t>(addr, val);
}

inline void Memory::Write64(uint32_t addr, uint64_t val) {
    MemoryHost::Store<uint64_t>(addr, val);
}

inline void Memory::WriteFloat32(uint32_t addr, double val) {
    Write32(addr, MemoryInline::ConvertPpcDoubleToSingleBits(val));
}

inline void Memory::WriteFloat64(uint32_t addr, double val) {
    uint64_t bits;
    std::memcpy(&bits, &val, sizeof(bits));
    Write64(addr, bits);
}

#undef MKW_MEMORY_FORCE_INLINE
#undef MKW_MEMORY_NO_INLINE
#undef MKW_MEMORY_COLD
