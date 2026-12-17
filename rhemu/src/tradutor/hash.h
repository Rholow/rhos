// RH-Emu — xxh3 (xxHash 0.8.3, BSD-2, third_party/xxhash.h).
#pragma once
#include <cstddef>
#include <cstdint>

namespace rh::tr {
uint64_t xxh3(const void* dados, size_t tamanho);
uint64_t xxh3_semente(const void* dados, size_t tamanho, uint64_t semente);
}  // namespace rh::tr
