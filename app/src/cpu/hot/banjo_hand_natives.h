// Generic mechanical-copy helpers from sa2-nx / sasrt-nx and the ultimate base.
// Burnout has no hand-written guest replacements.
#pragma once
#include <cstdint>
#include <cstring>
#include <rex/ppc/context.h>
#include "cpu/banjo_hot_common.h"
namespace banjo::hand {
namespace detail {

// 16 bytes through a register (any alignment; one NEON load or store on the A57).
struct B16 {
  uint8_t b[16];
};
[[gnu::always_inline]] inline B16 L16(const uint8_t* p) {
  B16 v;
  std::memcpy(v.b, p, 16);
  return v;
}
[[gnu::always_inline]] inline void S16(uint8_t* p, const B16& v) { std::memcpy(p, v.b, 16); }

// 1 <= n <= 64; all loads before all stores (memmove semantics for dst <= src overlap).
[[gnu::always_inline]] inline void CopySmall(uint8_t* d, const uint8_t* s, uint32_t n) {
  if (n >= 16) {
    if (n > 32) {
      const B16 a = L16(s), b = L16(s + 16), c = L16(s + n - 32), e = L16(s + n - 16);
      S16(d, a);
      S16(d + 16, b);
      S16(d + n - 32, c);
      S16(d + n - 16, e);
    } else {
      const B16 a = L16(s), e = L16(s + n - 16);
      S16(d, a);
      S16(d + n - 16, e);
    }
  } else if (n >= 8) {
    uint64_t a, e;
    std::memcpy(&a, s, 8);
    std::memcpy(&e, s + n - 8, 8);
    std::memcpy(d, &a, 8);
    std::memcpy(d + n - 8, &e, 8);
  } else if (n >= 4) {
    uint32_t a, e;
    std::memcpy(&a, s, 4);
    std::memcpy(&e, s + n - 4, 4);
    std::memcpy(d, &a, 4);
    std::memcpy(d + n - 4, &e, 4);
  } else if (n >= 2) {
    uint16_t a, e;
    std::memcpy(&a, s, 2);
    std::memcpy(&e, s + n - 2, 2);
    std::memcpy(d, &a, 2);
    std::memcpy(d + n - 2, &e, 2);
  } else {
    *d = *s;
  }
}

// 64 < n <= 128; all loads before all stores. (Banjo's calls: a fifth are 64 to 127 bytes.)
[[gnu::always_inline]] inline void CopyMedium(uint8_t* d, const uint8_t* s, uint32_t n) {
  const B16 a = L16(s), b = L16(s + 16), c = L16(s + 32), e = L16(s + 48);
  const B16 f = L16(s + n - 64), g = L16(s + n - 48), h = L16(s + n - 32), i = L16(s + n - 16);
  S16(d, a);
  S16(d + 16, b);
  S16(d + 32, c);
  S16(d + 48, e);
  S16(d + n - 64, f);
  S16(d + n - 48, g);
  S16(d + n - 32, h);
  S16(d + n - 16, i);
}

// 1 <= n <= 64, every byte = v.
[[gnu::always_inline]] inline void FillSmall(uint8_t* d, uint8_t v, uint32_t n) {
  if (n >= 16) {
    B16 x;
    std::memset(x.b, v, 16);
    S16(d, x);
    S16(d + n - 16, x);
    if (n > 32) {
      S16(d + 16, x);
      S16(d + n - 32, x);
    }
  } else {
    const uint64_t x = uint64_t(v) * 0x0101010101010101ull;
    if (n >= 8) {
      std::memcpy(d, &x, 8);
      std::memcpy(d + n - 8, &x, 8);
    } else if (n >= 4) {
      std::memcpy(d, &x, 4);
      std::memcpy(d + n - 4, &x, 4);
    } else if (n >= 2) {
      std::memcpy(d, &x, 2);
      std::memcpy(d + n - 2, &x, 2);
    } else {
      *d = v;
    }
  }
}

// [a, a + n) is one stretch of host memory: it does not wrap around 4 GB and (on hosts with the physical-view
// offset) does not cross its boundary. n >= 1.
[[gnu::always_inline]] inline bool Straight(uint32_t a, uint32_t n) {
  if (uint64_t(a) + n > 0x100000000ull) return false;
  return ::banjo::hot::PhysOff(a) == ::banjo::hot::PhysOff(a + n - 1u);
}

// sasrt-nx (2026-11-11, port 74; its idea 57, sasrt-nx's of 2026-11-08): the four stvewx of one vector at e0, e0 + 4,
// e0 + 8, e0 + 12 (e0 4-aligned), merged by tools/localize_native.py (merge_vector_stores): word j of [e0, e0 + 16) gets
// the vector's lane 3 - (((e0 >> 2) + j) & 3) (the generated code's lane-by-address form); with the host's lane order
// that is the vector rotated by (e0 >> 2) & 3 lanes, then one byte-swapped 16-byte store, and the four card marks of
// the four stores (REX_CARD as this header is read: before banjo_hot_prelude.h's card runs, so they mark at once).
// false: the logged form's run is over (nothing written).
template <class S>
[[gnu::always_inline]] inline bool StoreWordsOfVector(uint8_t* base, S& s, uint32_t e0, const PPCVRegister& v) {
  if (!s.Note(e0, 16u)) return false;
  simde__m128i h = simde_mm_load_si128((const simde__m128i*)v.u8);
  switch ((e0 >> 2) & 3u) {
    case 1:
      h = simde_mm_shuffle_epi32(h, 0x93);  // lanes (3, 0, 1, 2)
      break;
    case 2:
      h = simde_mm_shuffle_epi32(h, 0x4E);  // lanes (2, 3, 0, 1)
      break;
    case 3:
      h = simde_mm_shuffle_epi32(h, 0x39);  // lanes (1, 2, 3, 0)
      break;
    default:
      break;
  }
  simde_mm_storeu_si128((simde__m128i*)REX_RAW_ADDR(e0), REX_BSWAP128(h));
  REX_CARD(e0);
  REX_CARD(e0 + 4u);
  REX_CARD(e0 + 8u);
  REX_CARD(e0 + 12u);
  return true;
}

}  // namespace detail
}  // namespace banjo::hand
