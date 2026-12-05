#pragma once

// Guest data at fixed addresses as host structs: a struct mirrors the guest
// layout with Be<T> fields (big-endian, read and written in place with the
// direct accessors of memory_access.h), and GuestAt<T>(address) casts the
// address to it.
//
//   struct SystemWork { Be<uint8_t> language; ... };
//   GuestAt<SystemWork>(0x8065AA60).framePhase = 1;
//
// Fields keep the guest's natural alignment (as the host's for these sizes);
// declare each struct's size and its fields' offsets with static_assert. A
// gap is a Pad<N>. Stores through a struct bypass MH3_WRITE_WATCH.
#include "guest_flat_memory.h"
#include "memory_access.h"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>

template <typename T>
class Be {
    static_assert(std::is_arithmetic_v<T> && (sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4), "Be<T>: 8-, 16- or 32-bit values");

    using Bits = std::conditional_t<sizeof(T) == 1, uint8_t, std::conditional_t<sizeof(T) == 2, uint16_t, uint32_t>>;

    alignas(sizeof(T)) uint8_t bytes_[sizeof(T)];

public:
    Be() = delete; // laid over guest memory only

    Be(const Be&) = delete;

    Be& operator=(const Be& other) {
        return *this = T(other);
    }

    operator T() const {
        return std::bit_cast<T>(MemoryInline::MaybeByteSwap(*reinterpret_cast<const Bits*>(bytes_)));
    }

    Be& operator=(T value) {
        *reinterpret_cast<Bits*>(bytes_) = MemoryInline::MaybeByteSwap(std::bit_cast<Bits>(value));
        return *this;
    }

    T operator++() {
        return *this = T(*this + 1), T(*this);
    }

    T operator--() {
        return *this = T(*this - 1), T(*this);
    }

    Be& operator+=(T value) {
        return *this = T(*this + value);
    }

    Be& operator-=(T value) {
        return *this = T(*this - value);
    }

    Be& operator|=(T value) {
        return *this = T(*this | value);
    }

    Be& operator&=(T value) {
        return *this = T(*this & value);
    }

    // The field's guest address.
    uint32_t Address() const;
};

// Bytes the struct does not name.
template <size_t N>
struct Pad {
    uint8_t bytes[N];
};

// The guest data at `address` (cached MEM1 or MEM2) as T.
template <typename T>
T& GuestAt(uint32_t address) {
    return *reinterpret_cast<T*>(GuestFlat::HostCached(address));
}

// The cached guest address of a host address GuestFlat::HostCached gave.
inline uint32_t GuestAddressOf(const void* host) {
#if defined(__vita__) || defined(__EMSCRIPTEN__)
    return uint32_t(reinterpret_cast<uintptr_t>(host) - (GuestFlat::kGuestBase - 0x80000000u));
#else
    return uint32_t(reinterpret_cast<uintptr_t>(host) - GuestFlat::kGuestBase);
#endif
}

template <typename T>
uint32_t Be<T>::Address() const {
    return GuestAddressOf(bytes_);
}
