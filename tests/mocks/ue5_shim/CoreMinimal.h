#pragma once

/**
 * Minimal UE5 CoreMinimal.h shim for compiling real src_game/Source/ALIVEGame
 * non-UObject codecs (AliveProto.cpp) directly on host with standard g++.
 */
#include <cstdint>
#include <cstring>
#include <vector>

using uint8  = std::uint8_t;
using uint16 = std::uint16_t;
using uint32 = std::uint32_t;
using uint64 = std::uint64_t;
using int32  = std::int32_t;
using int64  = std::int64_t;

#define ALIVEGAME_API
#define USTRUCT(...)
#define UPROPERTY(...)
#define UFUNCTION(...)
#define GENERATED_BODY()

template <typename T>
class TArray {
public:
    TArray() = default;
    TArray(const T* ptr, int32 count) : data_(ptr, ptr + count) {}

    int32 Num() const noexcept { return static_cast<int32>(data_.size()); }
    void  Add(const T& v) { data_.push_back(v); }
    void  Reserve(int32 n) { data_.reserve(static_cast<std::size_t>(n)); }
    bool  IsEmpty() const noexcept { return data_.empty(); }

    T&       operator[](int32 i) { return data_[static_cast<std::size_t>(i)]; }
    const T& operator[](int32 i) const { return data_[static_cast<std::size_t>(i)]; }

    T*       GetData() noexcept { return data_.data(); }
    const T* GetData() const noexcept { return data_.data(); }

private:
    std::vector<T> data_{};
};

struct FMemory {
    static void* Memcpy(void* dst, const void* src, std::size_t count) {
        return std::memcpy(dst, src, count);
    }
};
