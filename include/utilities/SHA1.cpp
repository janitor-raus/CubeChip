/*
	This Source Code Form is subject to the terms of the Mozilla Public
	License, v. 2.0. If a copy of the MPL was not distributed with this
	file, You can obtain one at http://mozilla.org/MPL/2.0/.

	Adapted from public domain source code at:
		1) https://github.com/vog/sha1/blob/master/sha1.hpp
		2) https://github.com/noloader/SHA-Intrinsics/blob/master/sha1-x86.c
		3) https://github.com/noloader/SHA-Intrinsics/blob/master/sha1-arm.c
*/

#include "SHA1.hpp"
#include <cstring>
#include <bit>

/*==================================================================*/

#if defined(__x86_64__) || defined(_M_X64)
#  define SHA1_X86_INTRINSICS
#endif

#ifdef SHA1_X86_INTRINSICS
#  ifdef _MSC_VER
#    include <intrin.h>
#  endif
#  include <immintrin.h>
#endif

/*==================================================================*/

#if defined(__aarch64__) || defined(_M_ARM64)
#  define SHA1_ARM_INTRINSICS
#endif

#ifdef SHA1_ARM_INTRINSICS
#  include <arm_neon.h>
	// GCC (non-Apple Clang) may house the SHA crypto intrinsics in arm_acle.h
#  if defined(__GNUC__) && !defined(__apple_build_version__)
#    ifdef __ARM_ACLE
#      include <arm_acle.h>
#    endif
#  endif
#  if defined(_WIN32)
#    ifndef WIN32_LEAN_AND_MEAN
#      define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#      define NOMINMAX
#    endif
#    include <windows.h>
#  elif defined(__linux__) || defined(__FreeBSD__)
#    // AT_HWCAP + getauxval() / elf_aux_info()
#    include <sys/auxv.h>
#    ifndef HWCAP_SHA1
#      // aarch64 HWCAP bit for SHA1. Fixed kernel ABI. Avoids the need to
#      // include <asm/hwcap.h> (Linux UAPI, absent from musl and NDK sysroots).
#      define HWCAP_SHA1 (1ul << 5)
#    endif
#  endif
#endif

/*==================================================================*/

#if !defined(SHA1_X86_INTRINSICS) && !defined(SHA1_ARM_INTRINSICS)
#  ifdef _MSC_VER
#    pragma message("SHA1: no hardware acceleration path compiled in - scalar only, has_hardware_support() will always return 'false'")
#  else
#    warning "SHA1: no hardware acceleration path compiled in - scalar only, has_hardware_support() will always return 'false'"
#  endif
#endif

/*==================================================================*/

#ifdef SHA1_X86_INTRINSICS
static bool sha1_x86_supported() noexcept {
	static const bool result = []() noexcept {
#  ifdef _MSC_VER
		int info[4]{};
		__cpuid(info, 0);
		if (info[0] < 7) {
			return false;
		} else {
			__cpuidex(info, 7, 0);
			return bool((info[1] >> 29) & 1);
		}
#  else
		__builtin_cpu_init();
		return __builtin_cpu_supports("sha");
#  endif
	}();
	return result;
}
#endif

#ifdef SHA1_ARM_INTRINSICS
static bool sha1_arm_supported() noexcept {
	static const bool result = []() noexcept {
#  if defined(__APPLE__)
		// Every Apple Silicon part implements the ARMv8 crypto extensions.
		return true;
#  elif defined(_WIN32)
		// Constant requires NTDDI_VERSION >= NTDDI_WIN10.
		return bool(IsProcessorFeaturePresent(PF_ARM_V8_CRYPTO_INSTRUCTIONS_AVAILABLE));
#  elif defined(__linux__)
		 // Covers Android and musl too
		return (getauxval(AT_HWCAP) & HWCAP_SHA1) != 0;
#  elif defined(__FreeBSD__)
		unsigned long hwcap = 0;
		return elf_aux_info(AT_HWCAP, &hwcap, sizeof(hwcap)) == 0
			&& (hwcap & HWCAP_SHA1) != 0;
#  else
		 // Unknown OS - fall back to scalar, never SIGILL
		return false;
#endif
	}();
	return result;
}
#endif

/*==================================================================*/

static std::uint32_t block_mix(std::uint32_t* block, std::size_t i) noexcept {
	return std::rotl(
		block[(i + 0xDu) & 0xFu] ^
		block[(i + 0x8u) & 0xFu] ^
		block[(i + 0x2u) & 0xFu] ^
		block[(i + 0x0u) & 0xFu], 1);
}

/*------------------------------------------------------------------*/
/*  (R0+R1), R2, R3, R4 are the different operations used in SHA1   */
/*------------------------------------------------------------------*/

static void R0(
	std::uint32_t* block,
	std::uint32_t v, std::uint32_t& w, std::uint32_t x,
	std::uint32_t y, std::uint32_t& z, std::size_t i
) noexcept {
	z += ((w & (x ^ y)) ^ y) + block[i] + 0x5A827999u + std::rotl(v, 5);
	w  = std::rotl(w, 30);
}

static void R1(
	std::uint32_t* block,
	std::uint32_t v, std::uint32_t& w, std::uint32_t x,
	std::uint32_t y, std::uint32_t& z, std::size_t i
) noexcept {
	block[i] = block_mix(block, i);
	z += ((w & (x ^ y)) ^ y) + block[i] + 0x5A827999u + std::rotl(v, 5);
	w  = std::rotl(w, 30);
}

static void R2(
	std::uint32_t* block,
	std::uint32_t v, std::uint32_t& w, std::uint32_t x,
	std::uint32_t y, std::uint32_t& z, std::size_t i
) noexcept {
	block[i] = block_mix(block, i);
	z += (w ^ x ^ y) + block[i] + 0x6ED9EBA1u + std::rotl(v, 5);
	w  = std::rotl(w, 30);
}

static void R3(
	std::uint32_t* block,
	std::uint32_t v, std::uint32_t& w, std::uint32_t x,
	std::uint32_t y, std::uint32_t& z, std::size_t i
) noexcept {
	block[i] = block_mix(block, i);
	z += (((w | x) & y) | (w & x)) + block[i] + 0x8F1BBCDCu + std::rotl(v, 5);
	w  = std::rotl(w, 30);
}

static void R4(
	std::uint32_t* block,
	std::uint32_t v, std::uint32_t& w, std::uint32_t x,
	std::uint32_t y, std::uint32_t& z, std::size_t i
) noexcept {
	block[i] = block_mix(block, i);
	z += (w ^ x ^ y) + block[i] + 0xCA62C1D6u + std::rotl(v, 5);
	w  = std::rotl(w, 30);
}

void SHA1::transform_scalar(std::uint32_t* digest, const std::uint8_t* src, std::size_t transforms) noexcept {
	// early-out, don't modify digest
	if (!transforms) { return; }

	auto a = digest[0];
	auto b = digest[1];
	auto c = digest[2];
	auto d = digest[3];
	auto e = digest[4];

	while (transforms--) {
		std::uint32_t block[c_block_size];
		std::memcpy(block, src, c_block_bytes);
		if constexpr (std::endian::native != std::endian::big) {
			for (auto i = 0u; i < c_block_size; ++i) {
#ifdef _MSC_VER
				block[i] = _byteswap_ulong(block[i]);
#else
				block[i] = __builtin_bswap32(block[i]);
#endif
			}
		}

		// 4 rounds of 20 operations each, loop unrolled
		R0(block, a, b, c, d, e,  0); R0(block, e, a, b, c, d,  1); R0(block, d, e, a, b, c,  2); R0(block, c, d, e, a, b,  3);
		R0(block, b, c, d, e, a,  4); R0(block, a, b, c, d, e,  5); R0(block, e, a, b, c, d,  6); R0(block, d, e, a, b, c,  7);
		R0(block, c, d, e, a, b,  8); R0(block, b, c, d, e, a,  9); R0(block, a, b, c, d, e, 10); R0(block, e, a, b, c, d, 11);
		R0(block, d, e, a, b, c, 12); R0(block, c, d, e, a, b, 13); R0(block, b, c, d, e, a, 14); R0(block, a, b, c, d, e, 15);
		R1(block, e, a, b, c, d,  0); R1(block, d, e, a, b, c,  1); R1(block, c, d, e, a, b,  2); R1(block, b, c, d, e, a,  3);
		R2(block, a, b, c, d, e,  4); R2(block, e, a, b, c, d,  5); R2(block, d, e, a, b, c,  6); R2(block, c, d, e, a, b,  7);
		R2(block, b, c, d, e, a,  8); R2(block, a, b, c, d, e,  9); R2(block, e, a, b, c, d, 10); R2(block, d, e, a, b, c, 11);
		R2(block, c, d, e, a, b, 12); R2(block, b, c, d, e, a, 13); R2(block, a, b, c, d, e, 14); R2(block, e, a, b, c, d, 15);
		R2(block, d, e, a, b, c,  0); R2(block, c, d, e, a, b,  1); R2(block, b, c, d, e, a,  2); R2(block, a, b, c, d, e,  3);
		R2(block, e, a, b, c, d,  4); R2(block, d, e, a, b, c,  5); R2(block, c, d, e, a, b,  6); R2(block, b, c, d, e, a,  7);
		R3(block, a, b, c, d, e,  8); R3(block, e, a, b, c, d,  9); R3(block, d, e, a, b, c, 10); R3(block, c, d, e, a, b, 11);
		R3(block, b, c, d, e, a, 12); R3(block, a, b, c, d, e, 13); R3(block, e, a, b, c, d, 14); R3(block, d, e, a, b, c, 15);
		R3(block, c, d, e, a, b,  0); R3(block, b, c, d, e, a,  1); R3(block, a, b, c, d, e,  2); R3(block, e, a, b, c, d,  3);
		R3(block, d, e, a, b, c,  4); R3(block, c, d, e, a, b,  5); R3(block, b, c, d, e, a,  6); R3(block, a, b, c, d, e,  7);
		R3(block, e, a, b, c, d,  8); R3(block, d, e, a, b, c,  9); R3(block, c, d, e, a, b, 10); R3(block, b, c, d, e, a, 11);
		R4(block, a, b, c, d, e, 12); R4(block, e, a, b, c, d, 13); R4(block, d, e, a, b, c, 14); R4(block, c, d, e, a, b, 15);
		R4(block, b, c, d, e, a,  0); R4(block, a, b, c, d, e,  1); R4(block, e, a, b, c, d,  2); R4(block, d, e, a, b, c,  3);
		R4(block, c, d, e, a, b,  4); R4(block, b, c, d, e, a,  5); R4(block, a, b, c, d, e,  6); R4(block, e, a, b, c, d,  7);
		R4(block, d, e, a, b, c,  8); R4(block, c, d, e, a, b,  9); R4(block, b, c, d, e, a, 10); R4(block, a, b, c, d, e, 11);
		R4(block, e, a, b, c, d, 12); R4(block, d, e, a, b, c, 13); R4(block, c, d, e, a, b, 14); R4(block, b, c, d, e, a, 15);

		src += c_block_bytes;
	}

	digest[0] += a;
	digest[1] += b;
	digest[2] += c;
	digest[3] += d;
	digest[4] += e;
}

/*==================================================================*/

#ifdef SHA1_X86_INTRINSICS
#  if defined(__clang__) || defined(__GNUC__)
[[gnu::target("sha,ssse3,sse4.1")]]
#  endif
void SHA1::transform_hw_x86(std::uint32_t* digest, const std::uint8_t* src, std::size_t transforms) noexcept {
	__m128i abcd, abcd_save, e0, e0_save, e1;
	__m128i msg0, msg1, msg2, msg3;

	// Load state. digest[] is [A,B,C,D] as uint32_t in memory order, so after loading:
	// bits[31:0]=A ... bits[127:96]=D. SHA-NI wants A at bits[127:96], so reverse word order.
	abcd = _mm_shuffle_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(digest)), 0x1B);
	e0 = _mm_set_epi32(std::int32_t(digest[4]), 0, 0, 0);

	// Load message words from raw big-endian bytes. The mask performs a full 16-byte reversal:
	// byteswap within each 32-bit word AND reverse word order, placing W[0] at bits[127:96].
	const __m128i mask = _mm_set_epi8(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);

	while (transforms--) {
		abcd_save = abcd;
		e0_save   = e0;

		msg0 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(src +  0)), mask);
		msg1 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(src + 16)), mask);
		msg2 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(src + 32)), mask);
		msg3 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(src + 48)), mask);

		// Rounds 0-3
		e0   = _mm_add_epi32(e0, msg0);
		e1   = abcd;
		abcd = _mm_sha1rnds4_epu32(abcd, e0,   0);

		// Rounds 4-7
		e1   = _mm_sha1nexte_epu32(e1,   msg1);
		e0   = abcd;
		abcd = _mm_sha1rnds4_epu32(abcd, e1,   0);
		msg0 = _mm_sha1msg1_epu32(msg0, msg1);

		// Rounds 8-11
		e0   = _mm_sha1nexte_epu32(e0,   msg2);
		e1   = abcd;
		abcd = _mm_sha1rnds4_epu32(abcd, e0,   0);
		msg1 = _mm_sha1msg1_epu32(msg1, msg2);
		msg0 = _mm_xor_si128(msg0, msg2);

		// Rounds 12-15
		e1   = _mm_sha1nexte_epu32(e1,   msg3);
		e0   = abcd;
		msg0 = _mm_sha1msg2_epu32(msg0, msg3);
		abcd = _mm_sha1rnds4_epu32(abcd, e1,   0);
		msg2 = _mm_sha1msg1_epu32(msg2, msg3);
		msg1 = _mm_xor_si128(msg1, msg3);

		// Rounds 16-19
		e0   = _mm_sha1nexte_epu32(e0,   msg0);
		e1   = abcd;
		msg1 = _mm_sha1msg2_epu32(msg1, msg0);
		abcd = _mm_sha1rnds4_epu32(abcd, e0,   0);
		msg3 = _mm_sha1msg1_epu32(msg3, msg0);
		msg2 = _mm_xor_si128(msg2, msg0);

		// Rounds 20-23
		e1   = _mm_sha1nexte_epu32(e1,   msg1);
		e0   = abcd;
		msg2 = _mm_sha1msg2_epu32(msg2, msg1);
		abcd = _mm_sha1rnds4_epu32(abcd, e1,   1);
		msg0 = _mm_sha1msg1_epu32(msg0, msg1);
		msg3 = _mm_xor_si128(msg3, msg1);

		// Rounds 24-27
		e0   = _mm_sha1nexte_epu32(e0,   msg2);
		e1   = abcd;
		msg3 = _mm_sha1msg2_epu32(msg3, msg2);
		abcd = _mm_sha1rnds4_epu32(abcd, e0,   1);
		msg1 = _mm_sha1msg1_epu32(msg1, msg2);
		msg0 = _mm_xor_si128(msg0, msg2);

		// Rounds 28-31
		e1   = _mm_sha1nexte_epu32(e1,   msg3);
		e0   = abcd;
		msg0 = _mm_sha1msg2_epu32(msg0, msg3);
		abcd = _mm_sha1rnds4_epu32(abcd, e1,   1);
		msg2 = _mm_sha1msg1_epu32(msg2, msg3);
		msg1 = _mm_xor_si128(msg1, msg3);

		// Rounds 32-35
		e0   = _mm_sha1nexte_epu32(e0,   msg0);
		e1   = abcd;
		msg1 = _mm_sha1msg2_epu32(msg1, msg0);
		abcd = _mm_sha1rnds4_epu32(abcd, e0,   1);
		msg3 = _mm_sha1msg1_epu32(msg3, msg0);
		msg2 = _mm_xor_si128(msg2, msg0);

		// Rounds 36-39
		e1   = _mm_sha1nexte_epu32(e1,   msg1);
		e0   = abcd;
		msg2 = _mm_sha1msg2_epu32(msg2, msg1);
		abcd = _mm_sha1rnds4_epu32(abcd, e1,   1);
		msg0 = _mm_sha1msg1_epu32(msg0, msg1);
		msg3 = _mm_xor_si128(msg3, msg1);

		// Rounds 40-43
		e0   = _mm_sha1nexte_epu32(e0,   msg2);
		e1   = abcd;
		msg3 = _mm_sha1msg2_epu32(msg3, msg2);
		abcd = _mm_sha1rnds4_epu32(abcd, e0,   2);
		msg1 = _mm_sha1msg1_epu32(msg1, msg2);
		msg0 = _mm_xor_si128(msg0, msg2);

		// Rounds 44-47
		e1   = _mm_sha1nexte_epu32(e1,   msg3);
		e0   = abcd;
		msg0 = _mm_sha1msg2_epu32(msg0, msg3);
		abcd = _mm_sha1rnds4_epu32(abcd, e1,   2);
		msg2 = _mm_sha1msg1_epu32(msg2, msg3);
		msg1 = _mm_xor_si128(msg1, msg3);

		// Rounds 48-51
		e0   = _mm_sha1nexte_epu32(e0,   msg0);
		e1   = abcd;
		msg1 = _mm_sha1msg2_epu32(msg1, msg0);
		abcd = _mm_sha1rnds4_epu32(abcd, e0,   2);
		msg3 = _mm_sha1msg1_epu32(msg3, msg0);
		msg2 = _mm_xor_si128(msg2, msg0);

		// Rounds 52-55
		e1   = _mm_sha1nexte_epu32(e1,   msg1);
		e0   = abcd;
		msg2 = _mm_sha1msg2_epu32(msg2, msg1);
		abcd = _mm_sha1rnds4_epu32(abcd, e1,   2);
		msg0 = _mm_sha1msg1_epu32(msg0, msg1);
		msg3 = _mm_xor_si128(msg3, msg1);

		// Rounds 56-59
		e0   = _mm_sha1nexte_epu32(e0,   msg2);
		e1   = abcd;
		msg3 = _mm_sha1msg2_epu32(msg3, msg2);
		abcd = _mm_sha1rnds4_epu32(abcd, e0,   2);
		msg1 = _mm_sha1msg1_epu32(msg1, msg2);
		msg0 = _mm_xor_si128(msg0, msg2);

		// Rounds 60-63
		e1   = _mm_sha1nexte_epu32(e1,   msg3);
		e0   = abcd;
		msg0 = _mm_sha1msg2_epu32(msg0, msg3);
		abcd = _mm_sha1rnds4_epu32(abcd, e1,   3);
		msg2 = _mm_sha1msg1_epu32(msg2, msg3);
		msg1 = _mm_xor_si128(msg1, msg3);

		// Rounds 64-67
		e0   = _mm_sha1nexte_epu32(e0,   msg0);
		e1   = abcd;
		msg1 = _mm_sha1msg2_epu32(msg1, msg0);
		abcd = _mm_sha1rnds4_epu32(abcd, e0,   3);
		msg3 = _mm_sha1msg1_epu32(msg3, msg0);
		msg2 = _mm_xor_si128(msg2, msg0);

		// Rounds 68-71
		e1   = _mm_sha1nexte_epu32(e1,   msg1);
		e0   = abcd;
		msg2 = _mm_sha1msg2_epu32(msg2, msg1);
		abcd = _mm_sha1rnds4_epu32(abcd, e1,   3);
		msg3 = _mm_xor_si128(msg3, msg1);

		// Rounds 72-75
		e0   = _mm_sha1nexte_epu32(e0,   msg2);
		e1   = abcd;
		msg3 = _mm_sha1msg2_epu32(msg3, msg2);
		abcd = _mm_sha1rnds4_epu32(abcd, e0,   3);

		// Rounds 76-79
		e1   = _mm_sha1nexte_epu32(e1,   msg3);
		e0   = abcd;
		abcd = _mm_sha1rnds4_epu32(abcd, e1,   3);

		// Accumulate state
		e0   = _mm_sha1nexte_epu32(e0, e0_save);
		abcd = _mm_add_epi32(abcd, abcd_save);

		src += c_block_bytes;
	}

	// Store state (reverse word order back to match m_digest[] layout)
	_mm_storeu_si128(reinterpret_cast<__m128i*>(digest), _mm_shuffle_epi32(abcd, 0x1B));
	digest[4] = std::uint32_t(_mm_extract_epi32(e0, 3));
}
#endif

#ifdef SHA1_ARM_INTRINSICS
#  if defined(__clang__) || defined(__GNUC__)
[[gnu::target("arch=armv8-a+crypto")]]
#  endif
void SHA1::transform_hw_arm(std::uint32_t* digest, const std::uint8_t* src, std::size_t transforms) noexcept {
	uint32x4_t abcd, abcd_save;
	uint32x4_t tmp0, tmp1;
	uint32x4_t msg0, msg1, msg2, msg3;
	std::uint32_t e0, e0_save, e1;

	// Load state
	abcd = vld1q_u32(digest);
	e0   = digest[4];

	while (transforms--) {
		abcd_save = abcd;
		e0_save   = e0;

		// Load message; vrev32q_u8 byte-swaps within each 32-bit lane (big-endian → little-endian).
		// Note: per-word reversal only — word order is NOT reversed, unlike the x86 path.
		msg0 = vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(src +  0)));
		msg1 = vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(src + 16)));
		msg2 = vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(src + 32)));
		msg3 = vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(src + 48)));

		tmp0 = vaddq_u32(msg0, vdupq_n_u32(0x5A827999u));
		tmp1 = vaddq_u32(msg1, vdupq_n_u32(0x5A827999u));

		// Rounds 0-3
		e1   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1cq_u32(abcd, e0,  tmp0);
		tmp0 = vaddq_u32(msg2, vdupq_n_u32(0x5A827999u));
		msg0 = vsha1su0q_u32(msg0, msg1, msg2);

		// Rounds 4-7
		e0   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1cq_u32(abcd, e1,  tmp1);
		tmp1 = vaddq_u32(msg3, vdupq_n_u32(0x5A827999u));
		msg0 = vsha1su1q_u32(msg0, msg3);
		msg1 = vsha1su0q_u32(msg1, msg2, msg3);

		// Rounds 8-11
		e1   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1cq_u32(abcd, e0,  tmp0);
		tmp0 = vaddq_u32(msg0, vdupq_n_u32(0x5A827999u));
		msg1 = vsha1su1q_u32(msg1, msg0);
		msg2 = vsha1su0q_u32(msg2, msg3, msg0);

		// Rounds 12-15
		e0   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1cq_u32(abcd, e1,  tmp1);
		tmp1 = vaddq_u32(msg1, vdupq_n_u32(0x6ED9EBA1u));
		msg2 = vsha1su1q_u32(msg2, msg1);
		msg3 = vsha1su0q_u32(msg3, msg0, msg1);

		// Rounds 16-19
		e1   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1cq_u32(abcd, e0,  tmp0);
		tmp0 = vaddq_u32(msg2, vdupq_n_u32(0x6ED9EBA1u));
		msg3 = vsha1su1q_u32(msg3, msg2);
		msg0 = vsha1su0q_u32(msg0, msg1, msg2);

		// Rounds 20-23
		e0   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1pq_u32(abcd, e1,  tmp1);
		tmp1 = vaddq_u32(msg3, vdupq_n_u32(0x6ED9EBA1u));
		msg0 = vsha1su1q_u32(msg0, msg3);
		msg1 = vsha1su0q_u32(msg1, msg2, msg3);

		// Rounds 24-27
		e1   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1pq_u32(abcd, e0,  tmp0);
		tmp0 = vaddq_u32(msg0, vdupq_n_u32(0x6ED9EBA1u));
		msg1 = vsha1su1q_u32(msg1, msg0);
		msg2 = vsha1su0q_u32(msg2, msg3, msg0);

		// Rounds 28-31
		e0   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1pq_u32(abcd, e1,  tmp1);
		tmp1 = vaddq_u32(msg1, vdupq_n_u32(0x6ED9EBA1u));
		msg2 = vsha1su1q_u32(msg2, msg1);
		msg3 = vsha1su0q_u32(msg3, msg0, msg1);

		// Rounds 32-35
		e1   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1pq_u32(abcd, e0,  tmp0);
		tmp0 = vaddq_u32(msg2, vdupq_n_u32(0x8F1BBCDCu));
		msg3 = vsha1su1q_u32(msg3, msg2);
		msg0 = vsha1su0q_u32(msg0, msg1, msg2);

		// Rounds 36-39
		e0   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1pq_u32(abcd, e1,  tmp1);
		tmp1 = vaddq_u32(msg3, vdupq_n_u32(0x8F1BBCDCu));
		msg0 = vsha1su1q_u32(msg0, msg3);
		msg1 = vsha1su0q_u32(msg1, msg2, msg3);

		// Rounds 40-43
		e1   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1mq_u32(abcd, e0,  tmp0);
		tmp0 = vaddq_u32(msg0, vdupq_n_u32(0x8F1BBCDCu));
		msg1 = vsha1su1q_u32(msg1, msg0);
		msg2 = vsha1su0q_u32(msg2, msg3, msg0);

		// Rounds 44-47
		e0   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1mq_u32(abcd, e1,  tmp1);
		tmp1 = vaddq_u32(msg1, vdupq_n_u32(0x8F1BBCDCu));
		msg2 = vsha1su1q_u32(msg2, msg1);
		msg3 = vsha1su0q_u32(msg3, msg0, msg1);

		// Rounds 48-51
		e1   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1mq_u32(abcd, e0,  tmp0);
		tmp0 = vaddq_u32(msg2, vdupq_n_u32(0x8F1BBCDCu));
		msg3 = vsha1su1q_u32(msg3, msg2);
		msg0 = vsha1su0q_u32(msg0, msg1, msg2);

		// Rounds 52-55
		e0   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1mq_u32(abcd, e1,  tmp1);
		tmp1 = vaddq_u32(msg3, vdupq_n_u32(0xCA62C1D6u));
		msg0 = vsha1su1q_u32(msg0, msg3);
		msg1 = vsha1su0q_u32(msg1, msg2, msg3);

		// Rounds 56-59
		e1   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1mq_u32(abcd, e0,  tmp0);
		tmp0 = vaddq_u32(msg0, vdupq_n_u32(0xCA62C1D6u));
		msg1 = vsha1su1q_u32(msg1, msg0);
		msg2 = vsha1su0q_u32(msg2, msg3, msg0);

		// Rounds 60-63
		e0   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1pq_u32(abcd, e1,  tmp1);
		tmp1 = vaddq_u32(msg1, vdupq_n_u32(0xCA62C1D6u));
		msg2 = vsha1su1q_u32(msg2, msg1);
		msg3 = vsha1su0q_u32(msg3, msg0, msg1);

		// Rounds 64-67
		e1   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1pq_u32(abcd, e0,  tmp0);
		tmp0 = vaddq_u32(msg2, vdupq_n_u32(0xCA62C1D6u));
		msg3 = vsha1su1q_u32(msg3, msg2);
		msg0 = vsha1su0q_u32(msg0, msg1, msg2);

		// Rounds 68-71
		e0   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1pq_u32(abcd, e1,  tmp1);
		tmp1 = vaddq_u32(msg3, vdupq_n_u32(0xCA62C1D6u));
		msg0 = vsha1su1q_u32(msg0, msg3);

		// Rounds 72-75
		e1   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1pq_u32(abcd, e0,  tmp0);

		// Rounds 76-79
		e0   = vsha1h_u32(vgetq_lane_u32(abcd, 0));
		abcd = vsha1pq_u32(abcd, e1,  tmp1);

		// Accumulate state
		e0  += e0_save;
		abcd = vaddq_u32(abcd_save, abcd);

		src += c_block_bytes;
	}

	// Store state
	vst1q_u32(digest, abcd);
	digest[4] = e0;
}
#endif

/*==================================================================*/

void SHA1::transform(std::uint32_t* digest, const std::uint8_t* src, std::size_t transforms) noexcept {
#ifdef SHA1_X86_INTRINSICS
	if (sha1_x86_supported()) { transform_hw_x86(digest, src, transforms); return; }
#endif
#ifdef SHA1_ARM_INTRINSICS
	if (sha1_arm_supported()) { transform_hw_arm(digest, src, transforms); return; }
#endif
	transform_scalar(digest, src, transforms);
}

bool SHA1::has_hardware_support() noexcept {
#ifdef SHA1_X86_INTRINSICS
	if (sha1_x86_supported()) { return true; }
#endif
#ifdef SHA1_ARM_INTRINSICS
	if (sha1_arm_supported()) { return true; }
#endif
	return false;
}

/*==================================================================*/

void SHA1::reset() noexcept {
	m_digest[0] = 0x67452301u;
	m_digest[1] = 0xEFCDAB89u;
	m_digest[2] = 0x98BADCFEu;
	m_digest[3] = 0x10325476u;
	m_digest[4] = 0xC3D2E1F0u;

	std::memset(m_buffer, 0u, c_block_buffer_size);
	m_hash_bytes = m_tail_size = 0u;
}

void SHA1::update(const char* src, std::size_t byte_count) noexcept {
	auto data_buffer = reinterpret_cast<const std::uint8_t*>(src);

	// if the buffer is partially filled, top it up first
	if (m_tail_size > 0u) {
		const auto remaining  = c_block_bytes - m_tail_size;
		const auto chunk_size = std::uint32_t(byte_count < remaining ? byte_count : remaining);

		std::memcpy(m_buffer + m_tail_size, data_buffer, chunk_size);

		m_tail_size += chunk_size;
		data_buffer += chunk_size;
		byte_count  -= chunk_size;

		if (m_tail_size == c_block_bytes) {
			transform(m_digest, m_buffer, 1u);
			m_tail_size   = 0u;
			m_hash_bytes += c_block_bytes;
		}
	}

	// process full blocks directly from the input — no copy
	if (const auto total_blocks = byte_count >> 6u) {
		const auto total_bytes = total_blocks * c_block_bytes;

		transform(m_digest, data_buffer, total_blocks);
		data_buffer  += total_bytes;
		byte_count   -= total_bytes;
		m_hash_bytes += total_bytes;
	}

	// stash any remaining partial block in the buffer
	if (byte_count > 0u) {
		std::memcpy(m_buffer, data_buffer, byte_count);
		m_tail_size = std::uint32_t(byte_count);
	}
}

SHA1::Digest SHA1::final() noexcept {
	const auto total_hashed_bits =
		8u * (m_hash_bytes + m_tail_size);

	// insert message end bit, then pad to end of block with zeroes
	m_buffer[m_tail_size++] = std::uint8_t('\x80');

	std::memset(m_buffer + m_tail_size, 0u, c_block_buffer_size - m_tail_size);

	if (m_tail_size > c_block_bytes - 8u) {
		transform(m_digest, m_buffer, 1u);
		std::memset(m_buffer, 0u, c_block_bytes - 8u);
	}

	// append total_hashed_bits as a big-endian 64-bit integer at bytes [56..63]
#ifdef _MSC_VER
	const auto be_u64 = _byteswap_uint64(total_hashed_bits);
#else
	const auto be_u64 = __builtin_bswap64(total_hashed_bits);
#endif
	std::memcpy(&m_buffer[56], &be_u64, sizeof(be_u64));
	transform(m_digest, m_buffer, 1u);

	Digest digest{};

	if constexpr (std::endian::native != std::endian::big) {
		const auto* digest_src = reinterpret_cast<const std::uint8_t*>(m_digest);
		for (auto i = 0u; auto& byte : digest.raw) {
			// serialize digest words to BE format before copying
			byte = digest_src[i++ ^ (c_digest_word_bytes - 1u)];
		}
	} else {
		std::memcpy(digest.raw, m_digest, c_digest_total_size);
	}

	reset();
	return digest;
}
