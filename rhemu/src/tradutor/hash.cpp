#define XXH_INLINE_ALL
#include "hash.h"

#include "../../third_party/xxhash.h"

namespace rh::tr {
uint64_t xxh3(const void* d, size_t n) { return XXH3_64bits(d, n); }
uint64_t xxh3_semente(const void* d, size_t n, uint64_t s) { return XXH3_64bits_withSeed(d, n, s); }
}  // namespace rh::tr
