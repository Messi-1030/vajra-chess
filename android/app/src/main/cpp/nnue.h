#pragma once

#include "board.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef __AVX2__
#include <immintrin.h>
#ifdef __AVXVNNI__
#define ME1_DPBUSD_EPI32(acc, u8_v, i8_v, vone16) _mm256_dpbusd_epi32((acc), (u8_v), (i8_v))
#else
#define ME1_DPBUSD_EPI32(acc, u8_v, i8_v, vone16) _mm256_add_epi32((acc), _mm256_madd_epi16(_mm256_maddubs_epi16((u8_v), (i8_v)), (vone16)))
#endif
#endif

namespace me1 {
#include <new>

template <typename T, size_t Align = 64>
struct AlignedAllocator {
    using value_type = T;
    AlignedAllocator() noexcept = default;
    template <typename U>
    constexpr AlignedAllocator(const AlignedAllocator<U, Align>&) noexcept {}
    template <typename U>
    struct rebind { using other = AlignedAllocator<U, Align>; };
    T* allocate(size_t n) {
        if (n == 0) return nullptr;
        return static_cast<T*>(::operator new(n * sizeof(T), std::align_val_t(Align)));
    }
    void deallocate(T* p, size_t) noexcept {
        if (p) ::operator delete(p, std::align_val_t(Align));
    }
    template <typename U>
    bool operator==(const AlignedAllocator<U, Align>&) const noexcept { return true; }
    template <typename U>
    bool operator!=(const AlignedAllocator<U, Align>&) const noexcept { return false; }
};



#ifdef __AVX2__
struct NnzLut {
    alignas(64) uint16_t table[256][8];
    constexpr NnzLut() : table{} {
        for (int m = 0; m < 256; ++m) {
            int k = 0;
            for (int b = 0; b < 8; ++b) {
                if (m & (1 << b)) table[m][k++] = static_cast<uint16_t>(b);
            }
        }
    }
};
inline constexpr NnzLut G_NNZ_LUT{};
#endif


constexpr int HALFKP_FEATURES = 40960;
constexpr int HALFKP_HM_FEATURES = 20480;
constexpr int V6_HALFKA_OFFSET   = 20480; // 32 * 64 = 2048 opp-king features
constexpr int V6_PAWNPAIR_OFFSET = 22528; // 2048 pawn-pair + passed/structure features
constexpr int V6_THREAT_OFFSET   = 24576; // 2 * 6 * 6 * 64 = 4608 threat features
constexpr int V6_TOTAL_FEATURES  = 29184;
constexpr int MAX_ACC_SIZE = 1536;
constexpr int MAX_H1_SIZE = 64;
constexpr int MAX_H2_SIZE = 32;
constexpr int MAX_BUCKETS = 8;

constexpr int16_t QA = 256;
constexpr float QA_F = 256.0f;
constexpr float QW_F = 128.0f;
constexpr float QPSQT_F = 1024.0f;
constexpr float INV_QA_QW = 1.0f / (QA_F * QW_F);

inline int orient_sq(int sq, int persp) {
    return (persp == BLACK) ? (sq ^ 56) : sq;
}

inline int halfkp_index(int king_sq, int piece_sq, int ptype, int pcolor, int persp) {
    int ok = orient_sq(king_sq, persp);
    int op = orient_sq(piece_sq, persp);
    int rel_color = (pcolor == persp) ? 0 : 1;
    int pkind = rel_color * 5 + ptype;
    return ok * 640 + pkind * 64 + op;
}

inline int16_t quantize_i16(float x, float scale) {
    float v = std::round(x * scale);
    if (v > 32767.0f) return 32767;
    if (v < -32767.0f) return -32767;
    return static_cast<int16_t>(v);
}

inline int8_t quantize_i8(float x) {
    float v = std::round(x);
    if (v > 127.0f) return 127;
    if (v < -127.0f) return -127;
    return static_cast<int8_t>(v);
}

struct Accumulator {
    alignas(64) int16_t v[2][MAX_ACC_SIZE];
    alignas(32) int32_t psqt[2][MAX_BUCKETS];
};

struct FinnyEntry {
    alignas(64) int16_t v[MAX_ACC_SIZE]{};
    alignas(32) int32_t psqt[MAX_BUCKETS]{};
    U64 bb[2][5]{};
    bool valid = false;
};

struct FinnyTable {
    FinnyEntry entries[2][64];
    void clear() {
        for (int p = 0; p < 2; ++p)
            for (int k = 0; k < 64; ++k)
                entries[p][k].valid = false;
    }
};

struct PawnAccEntry {
    U64 key = 0;
    alignas(64) int16_t v[2][MAX_ACC_SIZE]{};
    alignas(32) int32_t psqt[2][MAX_BUCKETS]{};
    bool valid = false;
};

struct PawnAccCache {
    static constexpr int SIZE = 256;
    static constexpr int MASK = SIZE - 1;
    PawnAccEntry entries[SIZE];
    void clear() {
        for (int i = 0; i < SIZE; ++i) entries[i].valid = false;
    }
};

struct BucketHead {
    alignas(64) int16_t fc1_w[MAX_H1_SIZE][MAX_ACC_SIZE * 2]{};
    // Tightly packed [num_chunks * h1_size * 4] (128B/chunk for h1=32, cutting L1/L2 cache footprint in half)
    alignas(64) int8_t fc1_w_t[MAX_ACC_SIZE * 2 * MAX_H1_SIZE]{};
    float fc1_inv_scale = 2.0f / (QA_F * QW_F);
    alignas(64) float fc1_b[MAX_H1_SIZE]{};
    alignas(64) float fc2_w[MAX_H2_SIZE][MAX_H1_SIZE]{};
    alignas(64) float fc2_w_t[MAX_H1_SIZE][MAX_H2_SIZE]{};
    alignas(64) float fc2_b[MAX_H2_SIZE]{};
    alignas(64) float out_w[MAX_H2_SIZE]{};
    float out_b = 0.0f;
};

class NNUE {
public:
    int acc_size = 256;
    int h1_size = 32;
    int h2_size = 32;
    int num_buckets = 1;
    int num_features = HALFKP_FEATURES;
    bool use_screlu = false;
    bool use_pairwise = false;
    bool has_psqt = false;
    bool use_hm = false;
    bool is_v6 = false;

    inline int feature_index(int king_sq, int piece_sq, int ptype, int pcolor, int persp) const {
        if (!use_hm) return halfkp_index(king_sq, piece_sq, ptype, pcolor, persp);
        int ok = orient_sq(king_sq, persp);
        int op = orient_sq(piece_sq, persp);
        if (ok & 4) { ok ^= 7; op ^= 7; }
        int k_bucket = ((ok >> 3) << 2) | (ok & 3);
        int rel_color = (pcolor == persp) ? 0 : 1;
        int pkind = rel_color * 5 + ptype;
        return k_bucket * 640 + pkind * 64 + op;
    }

    std::vector<int16_t, AlignedAllocator<int16_t, 64>> ft_weight; // 64-byte aligned FT rows
    alignas(64) int16_t ft_bias[MAX_ACC_SIZE]{};
    std::vector<int16_t> psqt_weight; // 40960 * num_buckets (ME1NNUE3 only)

    std::vector<BucketHead> heads;
    bool loaded = false;

    bool load(const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f.is_open()) return false;

        char magic[8];
        f.read(magic, 8);
        if (!f) return false;

        bool v6 = (std::memcmp(magic, "ME1NNUE6", 8) == 0);
        bool is_v5 = (std::memcmp(magic, "ME1NNUE5", 8) == 0);
        bool is_v4 = (std::memcmp(magic, "ME1NNUE4", 8) == 0);
        bool is_v3 = (std::memcmp(magic, "ME1NNUE3", 8) == 0);
        bool is_v2 = (std::memcmp(magic, "ME1NNUE2", 8) == 0);
        bool is_v1 = (std::memcmp(magic, "ME1NNUE1", 8) == 0);
        if (!v6 && !is_v5 && !is_v4 && !is_v3 && !is_v2 && !is_v1) return false;

        uint32_t nf = 0, acc = 0, h1 = 0, h2 = 0, nb = 1;
        f.read(reinterpret_cast<char*>(&nf), 4);
        f.read(reinterpret_cast<char*>(&acc), 4);
        f.read(reinterpret_cast<char*>(&h1), 4);
        f.read(reinterpret_cast<char*>(&h2), 4);
        if (is_v3 || is_v4 || is_v5 || v6) {
            f.read(reinterpret_cast<char*>(&nb), 4);
        }
        uint32_t expected_nf = v6 ? uint32_t(V6_TOTAL_FEATURES)
            : ((is_v4 || is_v5) ? uint32_t(HALFKP_HM_FEATURES) : uint32_t(HALFKP_FEATURES));
        if (nf != expected_nf || acc == 0 || acc > MAX_ACC_SIZE || (acc % 64) != 0
            || h1 == 0 || h1 > MAX_H1_SIZE || h2 == 0 || h2 > MAX_H2_SIZE
            || nb == 0 || nb > MAX_BUCKETS) {
            return false;
        }

        num_features = static_cast<int>(nf);
        acc_size = static_cast<int>(acc);
        h1_size = static_cast<int>(h1);
        h2_size = static_cast<int>(h2);
        num_buckets = static_cast<int>(nb);
        use_screlu = (is_v3 || is_v4);
        use_pairwise = (is_v5 || v6);
        has_psqt = (is_v3 || is_v4 || is_v5 || v6);
        use_hm = (is_v4 || is_v5 || v6);
        is_v6 = v6;

        std::memset(ft_bias, 0, sizeof(ft_bias));
        ft_weight.resize(size_t(num_features) * acc_size);
        heads.assign(num_buckets, BucketHead{});

        if (is_v3 || is_v4 || is_v5 || v6) {
            f.read(reinterpret_cast<char*>(ft_weight.data()), ft_weight.size() * sizeof(int16_t));
            f.read(reinterpret_cast<char*>(ft_bias), acc_size * sizeof(int16_t));
            psqt_weight.resize(size_t(num_features) * num_buckets);
            f.read(reinterpret_cast<char*>(psqt_weight.data()), psqt_weight.size() * sizeof(int16_t));

            const size_t fc1_in_dim = (is_v5 || v6) ? size_t(acc_size) : (size_t(acc_size) * 2);
            for (int b = 0; b < num_buckets; ++b) {
                BucketHead& hd = heads[b];
                for (int j = 0; j < h1_size; ++j) {
                    f.read(reinterpret_cast<char*>(hd.fc1_w[j]), fc1_in_dim * sizeof(int16_t));
                }
                f.read(reinterpret_cast<char*>(hd.fc1_b), h1_size * sizeof(float));
                for (int j = 0; j < h2_size; ++j) {
                    f.read(reinterpret_cast<char*>(hd.fc2_w[j]), h1_size * sizeof(float));
                }
                f.read(reinterpret_cast<char*>(hd.fc2_b), h2_size * sizeof(float));
                f.read(reinterpret_cast<char*>(hd.out_w), h2_size * sizeof(float));
                f.read(reinterpret_cast<char*>(&hd.out_b), sizeof(float));
            }
        } else if (is_v2) {
            psqt_weight.clear();
            BucketHead& hd = heads[0];
            f.read(reinterpret_cast<char*>(ft_weight.data()), ft_weight.size() * sizeof(int16_t));
            f.read(reinterpret_cast<char*>(ft_bias), acc_size * sizeof(int16_t));
            for (int j = 0; j < h1_size; ++j) {
                f.read(reinterpret_cast<char*>(hd.fc1_w[j]), size_t(acc_size) * 2 * sizeof(int16_t));
            }
            f.read(reinterpret_cast<char*>(hd.fc1_b), h1_size * sizeof(float));
            for (int j = 0; j < h2_size; ++j) {
                f.read(reinterpret_cast<char*>(hd.fc2_w[j]), h1_size * sizeof(float));
            }
            f.read(reinterpret_cast<char*>(hd.fc2_b), h2_size * sizeof(float));
            f.read(reinterpret_cast<char*>(hd.out_w), h2_size * sizeof(float));
            f.read(reinterpret_cast<char*>(&hd.out_b), sizeof(float));
        } else {
            psqt_weight.clear();
            BucketHead& hd = heads[0];
            std::vector<float> ft_w_f(size_t(HALFKP_FEATURES) * acc_size);
            std::vector<float> ft_b_f(acc_size);
            std::vector<float> fc1_row(size_t(acc_size) * 2);

            f.read(reinterpret_cast<char*>(ft_w_f.data()), ft_w_f.size() * sizeof(float));
            f.read(reinterpret_cast<char*>(ft_b_f.data()), ft_b_f.size() * sizeof(float));
            for (size_t i = 0; i < ft_w_f.size(); ++i) ft_weight[i] = quantize_i16(ft_w_f[i], QA_F);
            for (int i = 0; i < acc_size; ++i) ft_bias[i] = quantize_i16(ft_b_f[i], QA_F);
            for (int j = 0; j < h1_size; ++j) {
                f.read(reinterpret_cast<char*>(fc1_row.data()), fc1_row.size() * sizeof(float));
                for (int i = 0; i < acc_size * 2; ++i) hd.fc1_w[j][i] = quantize_i16(fc1_row[i], QW_F);
            }
            f.read(reinterpret_cast<char*>(hd.fc1_b), h1_size * sizeof(float));
            for (int j = 0; j < h2_size; ++j) {
                f.read(reinterpret_cast<char*>(hd.fc2_w[j]), h1_size * sizeof(float));
            }
            f.read(reinterpret_cast<char*>(hd.fc2_b), h2_size * sizeof(float));
            f.read(reinterpret_cast<char*>(hd.out_w), h2_size * sizeof(float));
            f.read(reinterpret_cast<char*>(&hd.out_b), sizeof(float));
        }

        loaded = static_cast<bool>(f);
        if (loaded) {
            for (int b = 0; b < num_buckets; ++b) {
                const BucketHead& hd = heads[b];
                if (!std::isfinite(hd.out_b)) { loaded = false; break; }
                for (int j = 0; j < h1_size && loaded; ++j)
                    if (!std::isfinite(hd.fc1_b[j])) loaded = false;
                for (int j = 0; j < h2_size && loaded; ++j) {
                    if (!std::isfinite(hd.fc2_b[j]) || !std::isfinite(hd.out_w[j])) loaded = false;
                    for (int i = 0; i < h1_size && loaded; ++i)
                        if (!std::isfinite(hd.fc2_w[j][i])) loaded = false;
                }
            }
        }
        if (loaded) {
            prepare_optimized_weights();
        }
        return loaded;
    }

    void prepare_optimized_weights() {
        const int in_dim = use_pairwise ? acc_size : (acc_size * 2);
        const int num_chunks = in_dim / 4;

        for (int b = 0; b < num_buckets; ++b) {
            BucketHead& hd = heads[b];
            int max_abs = 1;
            for (int j = 0; j < h1_size; ++j) {
                for (int i = 0; i < in_dim; ++i) {
                    int a = std::abs(static_cast<int>(hd.fc1_w[j][i]));
                    if (a > max_abs) max_abs = a;
                }
            }
            float w_scale = (max_abs <= 127) ? 1.0f : (127.0f / static_cast<float>(max_abs));
            hd.fc1_inv_scale = 2.0f / (QA_F * QW_F * w_scale);

            const size_t chunk_stride = static_cast<size_t>(h1_size) * 4;
            for (int c = 0; c < num_chunks; ++c) {
                int8_t* dst_c = hd.fc1_w_t + static_cast<size_t>(c) * chunk_stride;
                for (int j = 0; j < h1_size; ++j) {
                    for (int k = 0; k < 4; ++k) {
                        int16_t raw = hd.fc1_w[j][c * 4 + k];
                        dst_c[j * 4 + k] = (w_scale == 1.0f)
                            ? static_cast<int8_t>(raw)
                            : quantize_i8(static_cast<float>(raw) * w_scale);
                    }
                }
            }
            for (int i = 0; i < h1_size; ++i) {
                for (int j = 0; j < h2_size; ++j) {
                    hd.fc2_w_t[i][j] = hd.fc2_w[j][i];
                }
            }
        }
    }

    inline void vec_add_i16(int16_t* dst, const int16_t* row) const {
#ifdef __AVX2__
        for (int i = 0; i < acc_size; i += 32) {
            __m256i a0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst + i));
            __m256i a1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst + i + 16));
            __m256i b0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + i));
            __m256i b1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + i + 16));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), _mm256_add_epi16(a0, b0));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 16), _mm256_add_epi16(a1, b1));
        }
#else
        for (int i = 0; i < acc_size; ++i) dst[i] = static_cast<int16_t>(dst[i] + row[i]);
#endif
    }

    inline void vec_sub_i16(int16_t* dst, const int16_t* row) const {
#ifdef __AVX2__
        for (int i = 0; i < acc_size; i += 32) {
            __m256i a0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst + i));
            __m256i a1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst + i + 16));
            __m256i b0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + i));
            __m256i b1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + i + 16));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), _mm256_sub_epi16(a0, b0));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 16), _mm256_sub_epi16(a1, b1));
        }
#else
        for (int i = 0; i < acc_size; ++i) dst[i] = static_cast<int16_t>(dst[i] - row[i]);
#endif
    }

    inline void psqt_add(int32_t* dst, int feat_idx) const {
        const int16_t* row = psqt_weight.data() + size_t(feat_idx) * num_buckets;
#ifdef __AVX2__
        if (num_buckets == 8) {
            __m256i a = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst));
            __m256i b = _mm256_cvtepi16_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(row)));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst), _mm256_add_epi32(a, b));
            return;
        }
#endif
        for (int i = 0; i < num_buckets; ++i) dst[i] += row[i];
    }

    inline void psqt_sub(int32_t* dst, int feat_idx) const {
        const int16_t* row = psqt_weight.data() + size_t(feat_idx) * num_buckets;
#ifdef __AVX2__
        if (num_buckets == 8) {
            __m256i a = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst));
            __m256i b = _mm256_cvtepi16_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(row)));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst), _mm256_sub_epi32(a, b));
            return;
        }
#endif
        for (int i = 0; i < num_buckets; ++i) dst[i] -= row[i];
    }

    inline void psqt_sub1_add1(int32_t* dst, const int32_t* src, int ir0, int ia0) const {
        const int16_t* r0 = psqt_weight.data() + size_t(ir0) * num_buckets;
        const int16_t* a0 = psqt_weight.data() + size_t(ia0) * num_buckets;
#ifdef __AVX2__
        if (num_buckets == 8) {
            __m256i v = _mm256_load_si256(reinterpret_cast<const __m256i*>(src));
            v = _mm256_sub_epi32(v, _mm256_cvtepi16_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(r0))));
            v = _mm256_add_epi32(v, _mm256_cvtepi16_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a0))));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst), v);
            return;
        }
#endif
        for (int i = 0; i < num_buckets; ++i) dst[i] = src[i] - r0[i] + a0[i];
    }

    inline void psqt_sub2_add1(int32_t* dst, const int32_t* src, int ir0, int ir1, int ia0) const {
        const int16_t* r0 = psqt_weight.data() + size_t(ir0) * num_buckets;
        const int16_t* r1 = psqt_weight.data() + size_t(ir1) * num_buckets;
        const int16_t* a0 = psqt_weight.data() + size_t(ia0) * num_buckets;
#ifdef __AVX2__
        if (num_buckets == 8) {
            __m256i v = _mm256_load_si256(reinterpret_cast<const __m256i*>(src));
            v = _mm256_sub_epi32(v, _mm256_cvtepi16_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(r0))));
            v = _mm256_sub_epi32(v, _mm256_cvtepi16_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(r1))));
            v = _mm256_add_epi32(v, _mm256_cvtepi16_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a0))));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst), v);
            return;
        }
#endif
        for (int i = 0; i < num_buckets; ++i) dst[i] = src[i] - r0[i] - r1[i] + a0[i];
    }

    inline void psqt_sub2_add2(int32_t* dst, const int32_t* src, int ir0, int ir1, int ia0, int ia1) const {
        const int16_t* r0 = psqt_weight.data() + size_t(ir0) * num_buckets;
        const int16_t* r1 = psqt_weight.data() + size_t(ir1) * num_buckets;
        const int16_t* a0 = psqt_weight.data() + size_t(ia0) * num_buckets;
        const int16_t* a1 = psqt_weight.data() + size_t(ia1) * num_buckets;
#ifdef __AVX2__
        if (num_buckets == 8) {
            __m256i v = _mm256_load_si256(reinterpret_cast<const __m256i*>(src));
            v = _mm256_sub_epi32(v, _mm256_cvtepi16_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(r0))));
            v = _mm256_sub_epi32(v, _mm256_cvtepi16_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(r1))));
            v = _mm256_add_epi32(v, _mm256_cvtepi16_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a0))));
            v = _mm256_add_epi32(v, _mm256_cvtepi16_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a1))));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst), v);
            return;
        }
#endif
        for (int i = 0; i < num_buckets; ++i) dst[i] = src[i] - r0[i] - r1[i] + a0[i] + a1[i];
    }

    inline void fused_sub1_add1(int16_t* dst, const int16_t* src,
                                const int16_t* r0, const int16_t* a0) const {
#ifdef __AVX2__
        int i = 0;
        for (; i + 64 <= acc_size; i += 64) {
            __m256i s0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i));
            __m256i s1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i + 16));
            __m256i s2 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i + 32));
            __m256i s3 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i + 48));
            s0 = _mm256_sub_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i)));
            s1 = _mm256_sub_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i + 16)));
            s2 = _mm256_sub_epi16(s2, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i + 32)));
            s3 = _mm256_sub_epi16(s3, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i + 48)));
            s0 = _mm256_add_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i)));
            s1 = _mm256_add_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i + 16)));
            s2 = _mm256_add_epi16(s2, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i + 32)));
            s3 = _mm256_add_epi16(s3, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i + 48)));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), s0);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 16), s1);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 32), s2);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 48), s3);
        }
        for (; i < acc_size; i += 32) {
            __m256i s0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i));
            __m256i s1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i + 16));
            s0 = _mm256_sub_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i)));
            s1 = _mm256_sub_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i + 16)));
            s0 = _mm256_add_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i)));
            s1 = _mm256_add_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i + 16)));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), s0);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 16), s1);
        }
#else
        for (int i = 0; i < acc_size; ++i) dst[i] = static_cast<int16_t>(src[i] - r0[i] + a0[i]);
#endif
    }

    inline void fused_sub2_add1(int16_t* dst, const int16_t* src,
                                const int16_t* r0, const int16_t* r1, const int16_t* a0) const {
#ifdef __AVX2__
        int i = 0;
        for (; i + 64 <= acc_size; i += 64) {
            __m256i s0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i));
            __m256i s1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i + 16));
            __m256i s2 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i + 32));
            __m256i s3 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i + 48));
            s0 = _mm256_sub_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i)));
            s1 = _mm256_sub_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i + 16)));
            s2 = _mm256_sub_epi16(s2, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i + 32)));
            s3 = _mm256_sub_epi16(s3, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i + 48)));
            s0 = _mm256_sub_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r1 + i)));
            s1 = _mm256_sub_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r1 + i + 16)));
            s2 = _mm256_sub_epi16(s2, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r1 + i + 32)));
            s3 = _mm256_sub_epi16(s3, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r1 + i + 48)));
            s0 = _mm256_add_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i)));
            s1 = _mm256_add_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i + 16)));
            s2 = _mm256_add_epi16(s2, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i + 32)));
            s3 = _mm256_add_epi16(s3, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i + 48)));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), s0);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 16), s1);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 32), s2);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 48), s3);
        }
        for (; i < acc_size; i += 32) {
            __m256i s0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i));
            __m256i s1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i + 16));
            s0 = _mm256_sub_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i)));
            s1 = _mm256_sub_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i + 16)));
            s0 = _mm256_sub_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r1 + i)));
            s1 = _mm256_sub_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r1 + i + 16)));
            s0 = _mm256_add_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i)));
            s1 = _mm256_add_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i + 16)));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), s0);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 16), s1);
        }
#else
        for (int i = 0; i < acc_size; ++i) dst[i] = static_cast<int16_t>(src[i] - r0[i] - r1[i] + a0[i]);
#endif
    }

    inline void fused_sub2_add2(int16_t* dst, const int16_t* src,
                                const int16_t* r0, const int16_t* r1,
                                const int16_t* a0, const int16_t* a1) const {
#ifdef __AVX2__
        for (int i = 0; i < acc_size; i += 32) {
            __m256i s0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i));
            __m256i s1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i + 16));
            s0 = _mm256_sub_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i)));
            s1 = _mm256_sub_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r0 + i + 16)));
            s0 = _mm256_sub_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r1 + i)));
            s1 = _mm256_sub_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r1 + i + 16)));
            s0 = _mm256_add_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i)));
            s1 = _mm256_add_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a0 + i + 16)));
            s0 = _mm256_add_epi16(s0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a1 + i)));
            s1 = _mm256_add_epi16(s1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a1 + i + 16)));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), s0);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 16), s1);
        }
#else
        for (int i = 0; i < acc_size; ++i) dst[i] = static_cast<int16_t>(src[i] - r0[i] - r1[i] + a0[i] + a1[i]);
#endif
    }

    inline void apply_perspective_delta(int persp, const MoveDelta& d,
                                        const Accumulator& prev, Accumulator& next) const {
        const int ksq = (persp == WHITE) ? d.wk_sq : d.bk_sq;
        if (ksq < 0 || ksq >= 64) return;
        const int16_t* base = ft_weight.data();
        const size_t stride = static_cast<size_t>(acc_size);
        const int16_t* src = prev.v[persp];
        int16_t* dst = next.v[persp];

        if (d.num_removed == 1 && d.num_added == 1) {
            int ir0 = feature_index(ksq, d.removed[0].sq, d.removed[0].ptype, d.removed[0].color, persp);
            int ia0 = feature_index(ksq, d.added[0].sq, d.added[0].ptype, d.added[0].color, persp);
            fused_sub1_add1(dst, src, base + size_t(ir0) * stride, base + size_t(ia0) * stride);
            if (has_psqt) psqt_sub1_add1(next.psqt[persp], prev.psqt[persp], ir0, ia0);
        } else if (d.num_removed == 2 && d.num_added == 1) {
            int ir0 = feature_index(ksq, d.removed[0].sq, d.removed[0].ptype, d.removed[0].color, persp);
            int ir1 = feature_index(ksq, d.removed[1].sq, d.removed[1].ptype, d.removed[1].color, persp);
            int ia0 = feature_index(ksq, d.added[0].sq, d.added[0].ptype, d.added[0].color, persp);
            fused_sub2_add1(dst, src, base + size_t(ir0) * stride, base + size_t(ir1) * stride, base + size_t(ia0) * stride);
            if (has_psqt) psqt_sub2_add1(next.psqt[persp], prev.psqt[persp], ir0, ir1, ia0);
        } else if (d.num_removed == 2 && d.num_added == 2) {
            int ir0 = feature_index(ksq, d.removed[0].sq, d.removed[0].ptype, d.removed[0].color, persp);
            int ir1 = feature_index(ksq, d.removed[1].sq, d.removed[1].ptype, d.removed[1].color, persp);
            int ia0 = feature_index(ksq, d.added[0].sq, d.added[0].ptype, d.added[0].color, persp);
            int ia1 = feature_index(ksq, d.added[1].sq, d.added[1].ptype, d.added[1].color, persp);
            fused_sub2_add2(dst, src, base + size_t(ir0) * stride, base + size_t(ir1) * stride,
                            base + size_t(ia0) * stride, base + size_t(ia1) * stride);
            if (has_psqt) psqt_sub2_add2(next.psqt[persp], prev.psqt[persp], ir0, ir1, ia0, ia1);
        } else {
            std::memcpy(dst, src, stride * sizeof(int16_t));
            if (has_psqt) std::memcpy(next.psqt[persp], prev.psqt[persp], sizeof(next.psqt[persp]));
            for (int k = 0; k < d.num_removed; ++k) {
                const auto& ch = d.removed[k];
                int idx = feature_index(ksq, ch.sq, ch.ptype, ch.color, persp);
                vec_sub_i16(dst, base + size_t(idx) * stride);
                if (has_psqt) psqt_sub(next.psqt[persp], idx);
            }
            for (int k = 0; k < d.num_added; ++k) {
                const auto& ch = d.added[k];
                int idx = feature_index(ksq, ch.sq, ch.ptype, ch.color, persp);
                vec_add_i16(dst, base + size_t(idx) * stride);
                if (has_psqt) psqt_add(next.psqt[persp], idx);
            }
        }
    }

    void refresh_perspective(const Board& b, int persp, Accumulator& acc) const {
        int16_t* dst = acc.v[persp];
        std::memcpy(dst, ft_bias, acc_size * sizeof(int16_t));
        if (has_psqt) {
            std::memset(acc.psqt[persp], 0, sizeof(acc.psqt[persp]));
        }
        int ksq = b.king_sq(persp);
        if (ksq < 0 || ksq >= 64) return;
        for (int c = 0; c < 2; ++c) {
            for (int pt = 0; pt < 5; ++pt) {
                U64 pieces = b.bb[c][pt];
                while (pieces) {
                    int sq = pop_lsb(pieces);
                    int idx = feature_index(ksq, sq, pt, c, persp);
                    vec_add_i16(dst, ft_weight.data() + size_t(idx) * acc_size);
                    if (has_psqt) psqt_add(acc.psqt[persp], idx);
                }
            }
        }
    }

    void refresh_perspective_finny(const Board& b, int persp, Accumulator& acc, FinnyTable& finny) const {
        int ksq = b.king_sq(persp);
        if (ksq < 0 || ksq >= 64) {
            refresh_perspective(b, persp, acc);
            return;
        }
        int ok = orient_sq(ksq, persp);
        FinnyEntry& fe = finny.entries[persp][ok];
        if (!fe.valid) {
            std::memcpy(fe.v, ft_bias, static_cast<size_t>(acc_size) * sizeof(int16_t));
            if (has_psqt) std::memset(fe.psqt, 0, sizeof(fe.psqt));
            std::memset(fe.bb, 0, sizeof(fe.bb));
            fe.valid = true;
        }

        int rem_idx[32];
        int add_idx[32];
        int n_rem = 0, n_add = 0;
        for (int c = 0; c < 2; ++c) {
            for (int pt = 0; pt < 5; ++pt) {
                U64 cur = b.bb[c][pt];
                U64 prev = fe.bb[c][pt];
                if (cur == prev) continue;
                U64 removed = prev & ~cur;
                U64 added = cur & ~prev;
                while (removed) {
                    int sq = pop_lsb(removed);
                    rem_idx[n_rem++] = feature_index(ksq, sq, pt, c, persp);
                }
                while (added) {
                    int sq = pop_lsb(added);
                    add_idx[n_add++] = feature_index(ksq, sq, pt, c, persp);
                }
                fe.bb[c][pt] = cur;
            }
        }

        int16_t* dst = acc.v[persp];
        const int16_t* base = ft_weight.data();
        const size_t stride = static_cast<size_t>(acc_size);

        if (n_rem == 0 && n_add == 0) {
            std::memcpy(dst, fe.v, stride * sizeof(int16_t));
            if (has_psqt) std::memcpy(acc.psqt[persp], fe.psqt, sizeof(fe.psqt));
            return;
        }

#ifdef __AVX2__
        // Register-resident 4-YMM (64 int16) batched diff update: reads fe.v ONCE, writes fe.v & dst ONCE
        int i = 0;
        for (; i + 64 <= acc_size; i += 64) {
            __m256i r0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(fe.v + i));
            __m256i r1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(fe.v + i + 16));
            __m256i r2 = _mm256_load_si256(reinterpret_cast<const __m256i*>(fe.v + i + 32));
            __m256i r3 = _mm256_load_si256(reinterpret_cast<const __m256i*>(fe.v + i + 48));
            for (int k = 0; k < n_rem; ++k) {
                const int16_t* row = base + size_t(rem_idx[k]) * stride + i;
                r0 = _mm256_sub_epi16(r0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row)));
                r1 = _mm256_sub_epi16(r1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 16)));
                r2 = _mm256_sub_epi16(r2, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 32)));
                r3 = _mm256_sub_epi16(r3, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 48)));
            }
            for (int k = 0; k < n_add; ++k) {
                const int16_t* row = base + size_t(add_idx[k]) * stride + i;
                r0 = _mm256_add_epi16(r0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row)));
                r1 = _mm256_add_epi16(r1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 16)));
                r2 = _mm256_add_epi16(r2, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 32)));
                r3 = _mm256_add_epi16(r3, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 48)));
            }
            _mm256_store_si256(reinterpret_cast<__m256i*>(fe.v + i), r0);
            _mm256_store_si256(reinterpret_cast<__m256i*>(fe.v + i + 16), r1);
            _mm256_store_si256(reinterpret_cast<__m256i*>(fe.v + i + 32), r2);
            _mm256_store_si256(reinterpret_cast<__m256i*>(fe.v + i + 48), r3);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), r0);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 16), r1);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 32), r2);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 48), r3);
        }
        for (; i < acc_size; i += 32) {
            __m256i r0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(fe.v + i));
            __m256i r1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(fe.v + i + 16));
            for (int k = 0; k < n_rem; ++k) {
                const int16_t* row = base + size_t(rem_idx[k]) * stride + i;
                r0 = _mm256_sub_epi16(r0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row)));
                r1 = _mm256_sub_epi16(r1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 16)));
            }
            for (int k = 0; k < n_add; ++k) {
                const int16_t* row = base + size_t(add_idx[k]) * stride + i;
                r0 = _mm256_add_epi16(r0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row)));
                r1 = _mm256_add_epi16(r1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 16)));
            }
            _mm256_store_si256(reinterpret_cast<__m256i*>(fe.v + i), r0);
            _mm256_store_si256(reinterpret_cast<__m256i*>(fe.v + i + 16), r1);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), r0);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 16), r1);
        }
#else
        for (int k = 0; k < n_rem; ++k) vec_sub_i16(fe.v, base + size_t(rem_idx[k]) * stride);
        for (int k = 0; k < n_add; ++k) vec_add_i16(fe.v, base + size_t(add_idx[k]) * stride);
        std::memcpy(dst, fe.v, stride * sizeof(int16_t));
#endif
        if (has_psqt) {
            for (int k = 0; k < n_rem; ++k) psqt_sub(fe.psqt, rem_idx[k]);
            for (int k = 0; k < n_add; ++k) psqt_add(fe.psqt, add_idx[k]);
            std::memcpy(acc.psqt[persp], fe.psqt, sizeof(fe.psqt));
        }
    }

    void refresh(const Board& b, Accumulator& acc) const {
        refresh_perspective(b, WHITE, acc);
        refresh_perspective(b, BLACK, acc);
    }

    void apply_delta(const Board& board_after, const MoveDelta& d,
                     const Accumulator& prev, Accumulator& next) const {
        if (d.wk_moved) {
            refresh_perspective(board_after, WHITE, next);
        } else {
            apply_perspective_delta(WHITE, d, prev, next);
        }
        if (d.bk_moved) {
            refresh_perspective(board_after, BLACK, next);
        } else {
            apply_perspective_delta(BLACK, d, prev, next);
        }
    }

#ifdef __AVX2__
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((always_inline))
#endif
    inline int evaluate_avx2_head(const uint8_t* input_u8, const uint16_t* nz_chunks, int nnz,
                                  float psqt_val, const BucketHead& hd) const {
        const __m256i vzero = _mm256_setzero_si256();
        const __m256i vone16 = _mm256_set1_epi16(1);
        alignas(64) float h1[MAX_H1_SIZE];
        const uint32_t* in32 = reinterpret_cast<const uint32_t*>(input_u8);
        const __m256 vscale = _mm256_set1_ps(hd.fc1_inv_scale);
        const __m256 vzero_f = _mm256_setzero_ps();
        const __m256 vone_f = _mm256_set1_ps(1.0f);

        if (h1_size == 32) {
            __m256i a0 = vzero, a1 = vzero, a2 = vzero, a3 = vzero;
            __m256i b0 = vzero, b1 = vzero, b2 = vzero, b3 = vzero;
            int k = 0;
            for (; k + 1 < nnz; k += 2) {
                int c0 = nz_chunks[k];
                int c1 = nz_chunks[k + 1];
                __m256i vin0 = _mm256_set1_epi32(static_cast<int>(in32[c0]));
                __m256i vin1 = _mm256_set1_epi32(static_cast<int>(in32[c1]));
                const int8_t* w0 = hd.fc1_w_t + static_cast<size_t>(c0) * 128;
                const int8_t* w1 = hd.fc1_w_t + static_cast<size_t>(c1) * 128;
                a0 = ME1_DPBUSD_EPI32(a0, vin0, _mm256_load_si256(reinterpret_cast<const __m256i*>(w0 + 0)),  vone16);
                b0 = ME1_DPBUSD_EPI32(b0, vin1, _mm256_load_si256(reinterpret_cast<const __m256i*>(w1 + 0)),  vone16);
                a1 = ME1_DPBUSD_EPI32(a1, vin0, _mm256_load_si256(reinterpret_cast<const __m256i*>(w0 + 32)), vone16);
                b1 = ME1_DPBUSD_EPI32(b1, vin1, _mm256_load_si256(reinterpret_cast<const __m256i*>(w1 + 32)), vone16);
                a2 = ME1_DPBUSD_EPI32(a2, vin0, _mm256_load_si256(reinterpret_cast<const __m256i*>(w0 + 64)), vone16);
                b2 = ME1_DPBUSD_EPI32(b2, vin1, _mm256_load_si256(reinterpret_cast<const __m256i*>(w1 + 64)), vone16);
                a3 = ME1_DPBUSD_EPI32(a3, vin0, _mm256_load_si256(reinterpret_cast<const __m256i*>(w0 + 96)), vone16);
                b3 = ME1_DPBUSD_EPI32(b3, vin1, _mm256_load_si256(reinterpret_cast<const __m256i*>(w1 + 96)), vone16);
            }
            if (k < nnz) {
                int c = nz_chunks[k];
                __m256i vin = _mm256_set1_epi32(static_cast<int>(in32[c]));
                const int8_t* w = hd.fc1_w_t + static_cast<size_t>(c) * 128;
                a0 = ME1_DPBUSD_EPI32(a0, vin, _mm256_load_si256(reinterpret_cast<const __m256i*>(w + 0)),  vone16);
                a1 = ME1_DPBUSD_EPI32(a1, vin, _mm256_load_si256(reinterpret_cast<const __m256i*>(w + 32)), vone16);
                a2 = ME1_DPBUSD_EPI32(a2, vin, _mm256_load_si256(reinterpret_cast<const __m256i*>(w + 64)), vone16);
                a3 = ME1_DPBUSD_EPI32(a3, vin, _mm256_load_si256(reinterpret_cast<const __m256i*>(w + 96)), vone16);
            }
            a0 = _mm256_add_epi32(a0, b0);
            a1 = _mm256_add_epi32(a1, b1);
            a2 = _mm256_add_epi32(a2, b2);
            a3 = _mm256_add_epi32(a3, b3);
            auto finish8 = [&](__m256i acc32, int offset) {
                __m256 f = _mm256_fmadd_ps(_mm256_cvtepi32_ps(acc32), vscale, _mm256_load_ps(hd.fc1_b + offset));
                f = _mm256_min_ps(_mm256_max_ps(f, vzero_f), vone_f);
                _mm256_store_ps(h1 + offset, f);
            };
            finish8(a0, 0); finish8(a1, 8); finish8(a2, 16); finish8(a3, 24);
        } else if (h1_size == 64) {
            __m256i a0 = vzero, a1 = vzero, a2 = vzero, a3 = vzero;
            __m256i a4 = vzero, a5 = vzero, a6 = vzero, a7 = vzero;
            for (int k = 0; k < nnz; ++k) {
                int c = nz_chunks[k];
                __m256i vin = _mm256_set1_epi32(static_cast<int>(in32[c]));
                const int8_t* w = hd.fc1_w_t + static_cast<size_t>(c) * 256;
                a0 = ME1_DPBUSD_EPI32(a0, vin, _mm256_load_si256(reinterpret_cast<const __m256i*>(w + 0)), vone16);
                a1 = ME1_DPBUSD_EPI32(a1, vin, _mm256_load_si256(reinterpret_cast<const __m256i*>(w + 32)), vone16);
                a2 = ME1_DPBUSD_EPI32(a2, vin, _mm256_load_si256(reinterpret_cast<const __m256i*>(w + 64)), vone16);
                a3 = ME1_DPBUSD_EPI32(a3, vin, _mm256_load_si256(reinterpret_cast<const __m256i*>(w + 96)), vone16);
                a4 = ME1_DPBUSD_EPI32(a4, vin, _mm256_load_si256(reinterpret_cast<const __m256i*>(w + 128)), vone16);
                a5 = ME1_DPBUSD_EPI32(a5, vin, _mm256_load_si256(reinterpret_cast<const __m256i*>(w + 160)), vone16);
                a6 = ME1_DPBUSD_EPI32(a6, vin, _mm256_load_si256(reinterpret_cast<const __m256i*>(w + 192)), vone16);
                a7 = ME1_DPBUSD_EPI32(a7, vin, _mm256_load_si256(reinterpret_cast<const __m256i*>(w + 224)), vone16);
            }
            auto finish8 = [&](__m256i acc32, int offset) {
                __m256 f = _mm256_fmadd_ps(_mm256_cvtepi32_ps(acc32), vscale, _mm256_load_ps(hd.fc1_b + offset));
                f = _mm256_min_ps(_mm256_max_ps(f, vzero_f), vone_f);
                _mm256_store_ps(h1 + offset, f);
            };
            finish8(a0, 0);  finish8(a1, 8);  finish8(a2, 16); finish8(a3, 24);
            finish8(a4, 32); finish8(a5, 40); finish8(a6, 48); finish8(a7, 56);
        } else {
            alignas(64) int32_t acc_buf[MAX_H1_SIZE]{};
            const size_t chunk_stride = static_cast<size_t>(h1_size) * 4;
            for (int k = 0; k < nnz; ++k) {
                int c = nz_chunks[k];
                __m256i vin = _mm256_set1_epi32(static_cast<int>(in32[c]));
                const int8_t* w = hd.fc1_w_t + static_cast<size_t>(c) * chunk_stride;
                for (int j = 0; j < h1_size; j += 8) {
                    __m256i cur = _mm256_load_si256(reinterpret_cast<const __m256i*>(acc_buf + j));
                    cur = ME1_DPBUSD_EPI32(cur, vin, _mm256_load_si256(reinterpret_cast<const __m256i*>(w + j * 4)), vone16);
                    _mm256_store_si256(reinterpret_cast<__m256i*>(acc_buf + j), cur);
                }
            }
            for (int j = 0; j < h1_size; ++j) {
                float sum = hd.fc1_b[j] + static_cast<float>(acc_buf[j]) * hd.fc1_inv_scale;
                h1[j] = sum < 0.0f ? 0.0f : (sum > 1.0f ? 1.0f : sum);
            }
        }

        if (h2_size == 32) {
            __m256 b0 = _mm256_load_ps(hd.fc2_b + 0);
            __m256 b1 = _mm256_load_ps(hd.fc2_b + 8);
            __m256 b2 = _mm256_load_ps(hd.fc2_b + 16);
            __m256 b3 = _mm256_load_ps(hd.fc2_b + 24);

            for (int i = 0; i < h1_size; ++i) {
                __m256 vv = _mm256_set1_ps(h1[i]);
                const float* w = hd.fc2_w_t[i];
                b0 = _mm256_fmadd_ps(vv, _mm256_load_ps(w + 0), b0);
                b1 = _mm256_fmadd_ps(vv, _mm256_load_ps(w + 8), b1);
                b2 = _mm256_fmadd_ps(vv, _mm256_load_ps(w + 16), b2);
                b3 = _mm256_fmadd_ps(vv, _mm256_load_ps(w + 24), b3);
            }

            b0 = _mm256_min_ps(_mm256_max_ps(b0, vzero_f), vone_f);
            b1 = _mm256_min_ps(_mm256_max_ps(b1, vzero_f), vone_f);
            b2 = _mm256_min_ps(_mm256_max_ps(b2, vzero_f), vone_f);
            b3 = _mm256_min_ps(_mm256_max_ps(b3, vzero_f), vone_f);

            __m256 prod = _mm256_mul_ps(b0, _mm256_load_ps(hd.out_w + 0));
            prod = _mm256_fmadd_ps(b1, _mm256_load_ps(hd.out_w + 8), prod);
            prod = _mm256_fmadd_ps(b2, _mm256_load_ps(hd.out_w + 16), prod);
            prod = _mm256_fmadd_ps(b3, _mm256_load_ps(hd.out_w + 24), prod);

            __m128 lo = _mm256_castps256_ps128(prod);
            __m128 hi = _mm256_extractf128_ps(prod, 1);
            __m128 s = _mm_add_ps(lo, hi);
            s = _mm_add_ps(s, _mm_movehl_ps(s, s));
            s = _mm_add_ss(s, _mm_shuffle_ps(s, s, 1));
            float out = psqt_val + hd.out_b + _mm_cvtss_f32(s);
            return static_cast<int>(out * 100.0f + (out >= 0.0f ? 0.5f : -0.5f));
        }

        alignas(64) float h2[MAX_H2_SIZE];
        for (int j = 0; j < h2_size; ++j) {
            float sum = hd.fc2_b[j];
            const float* w = hd.fc2_w[j];
            for (int i = 0; i < h1_size; ++i) sum += w[i] * h1[i];
            h2[j] = sum < 0.0f ? 0.0f : (sum > 1.0f ? 1.0f : sum);
        }
        float out = psqt_val + hd.out_b;
        for (int j = 0; j < h2_size; ++j) out += hd.out_w[j] * h2[j];
        return static_cast<int>(out * 100.0f + (out >= 0.0f ? 0.5f : -0.5f));
    }
#endif

    int evaluate(const Accumulator& acc, int turn, int piece_count = 32) const {
        const int bucket = (num_buckets > 1)
            ? std::min(num_buckets - 1, std::max(0, (piece_count - 3) / 4))
            : 0;
        const BucketHead& hd = heads[bucket];
        const int16_t* stm = acc.v[turn];
        const int16_t* opp = acc.v[opp_color(turn)];
        float psqt_val = 0.0f;
        if (has_psqt) {
            psqt_val = 0.5f * static_cast<float>(acc.psqt[turn][bucket] - acc.psqt[opp_color(turn)][bucket]) / QPSQT_F;
        }

#ifdef __AVX2__
        alignas(64) uint8_t input_u8[MAX_ACC_SIZE * 2];
        alignas(64) uint16_t nz_chunks[MAX_ACC_SIZE * 2 / 4 + 8];
        int nnz = 0;

        const __m256i vzero = _mm256_setzero_si256();
        const __m256i vmax = _mm256_set1_epi16(QA);
        const __m256i vone16 = _mm256_set1_epi16(1);
        const __m256i v64 = _mm256_set1_epi16(64);

        auto emit_nnz = [&](__m256i packed, int base_c) {
            uint32_t mask = static_cast<uint32_t>(_mm256_movemask_ps(
                _mm256_castsi256_ps(_mm256_cmpeq_epi32(packed, vzero)))) ^ 0xFFu;
            __m128i vbase = _mm_set1_epi16(static_cast<int16_t>(base_c));
            __m128i vidx = _mm_add_epi16(
                vbase, _mm_load_si128(reinterpret_cast<const __m128i*>(G_NNZ_LUT.table[mask])));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(nz_chunks + nnz), vidx);
            nnz += __builtin_popcount(mask);
        };

        auto pack_half_screlu = [&](const int16_t* src, uint8_t* dst, int base_chunk_offset) {
            for (int i = 0; i < acc_size; i += 32) {
                __m256i a0 = _mm256_min_epi16(_mm256_max_epi16(
                    _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i)), vzero), vmax);
                __m256i a1 = _mm256_min_epi16(_mm256_max_epi16(
                    _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i + 16)), vzero), vmax);
                a0 = _mm256_srli_epi16(_mm256_add_epi16(a0, vone16), 1);
                a1 = _mm256_srli_epi16(_mm256_add_epi16(a1, vone16), 1);
                a0 = _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(a0, a0), v64), 7);
                a1 = _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(a1, a1), v64), 7);
                __m256i packed = _mm256_permute4x64_epi64(
                    _mm256_packus_epi16(a0, a1), _MM_SHUFFLE(3, 1, 2, 0));
                _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), packed);
                emit_nnz(packed, base_chunk_offset + (i >> 2));
            }
        };

        auto pack_half_crelu = [&](const int16_t* src, uint8_t* dst, int base_chunk_offset) {
            for (int i = 0; i < acc_size; i += 32) {
                __m256i a0 = _mm256_min_epi16(_mm256_max_epi16(
                    _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i)), vzero), vmax);
                __m256i a1 = _mm256_min_epi16(_mm256_max_epi16(
                    _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i + 16)), vzero), vmax);
                a0 = _mm256_srli_epi16(_mm256_add_epi16(a0, vone16), 1);
                a1 = _mm256_srli_epi16(_mm256_add_epi16(a1, vone16), 1);
                __m256i packed = _mm256_permute4x64_epi64(
                    _mm256_packus_epi16(a0, a1), _MM_SHUFFLE(3, 1, 2, 0));
                _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), packed);
                emit_nnz(packed, base_chunk_offset + (i >> 2));
            }
        };

        if (use_pairwise) {
            const int half = acc_size >> 1;
            auto pack_pairwise = [&](const int16_t* src, uint8_t* dst, int base_chunk_offset) {
                for (int i = 0; i < half; i += 32) {
                    __m256i a0 = _mm256_min_epi16(_mm256_max_epi16(
                        _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i)), vzero), vmax);
                    __m256i a1 = _mm256_min_epi16(_mm256_max_epi16(
                        _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i + 16)), vzero), vmax);
                    __m256i b0 = _mm256_min_epi16(_mm256_max_epi16(
                        _mm256_load_si256(reinterpret_cast<const __m256i*>(src + half + i)), vzero), vmax);
                    __m256i b1 = _mm256_min_epi16(_mm256_max_epi16(
                        _mm256_load_si256(reinterpret_cast<const __m256i*>(src + half + i + 16)), vzero), vmax);
                    a0 = _mm256_srli_epi16(_mm256_add_epi16(a0, vone16), 1);
                    a1 = _mm256_srli_epi16(_mm256_add_epi16(a1, vone16), 1);
                    b0 = _mm256_srli_epi16(_mm256_add_epi16(b0, vone16), 1);
                    b1 = _mm256_srli_epi16(_mm256_add_epi16(b1, vone16), 1);
                    a0 = _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(a0, b0), v64), 7);
                    a1 = _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(a1, b1), v64), 7);
                    __m256i packed = _mm256_permute4x64_epi64(
                        _mm256_packus_epi16(a0, a1), _MM_SHUFFLE(3, 1, 2, 0));
                    _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), packed);
                    emit_nnz(packed, base_chunk_offset + (i >> 2));
                }
            };
            pack_pairwise(stm, input_u8, 0);
            pack_pairwise(opp, input_u8 + half, half >> 2);
        } else if (use_screlu) {
            pack_half_screlu(stm, input_u8, 0);
            pack_half_screlu(opp, input_u8 + acc_size, acc_size >> 2);
        } else {
            pack_half_crelu(stm, input_u8, 0);
            pack_half_crelu(opp, input_u8 + acc_size, acc_size >> 2);
        }

        return evaluate_avx2_head(input_u8, nz_chunks, nnz, psqt_val, hd);
#else
        const int in_dim = use_pairwise ? acc_size : (acc_size * 2);
        alignas(32) float input[MAX_ACC_SIZE * 2];
        if (use_pairwise) {
            const int half = acc_size >> 1;
            for (int i = 0; i < half; ++i) {
                float sa = std::max(0.0f, std::min(1.0f, static_cast<float>(stm[i]) / QA_F));
                float sb = std::max(0.0f, std::min(1.0f, static_cast<float>(stm[half + i]) / QA_F));
                float oa = std::max(0.0f, std::min(1.0f, static_cast<float>(opp[i]) / QA_F));
                float ob = std::max(0.0f, std::min(1.0f, static_cast<float>(opp[half + i]) / QA_F));
                input[i] = sa * sb;
                input[half + i] = oa * ob;
            }
        } else {
            for (int i = 0; i < acc_size; ++i) {
                float a = std::max(0.0f, std::min(1.0f, static_cast<float>(stm[i]) / QA_F));
                float b = std::max(0.0f, std::min(1.0f, static_cast<float>(opp[i]) / QA_F));
                if (use_screlu) { a *= a; b *= b; }
                input[i] = a;
                input[acc_size + i] = b;
            }
        }
        alignas(32) float h1[MAX_H1_SIZE];
        for (int j = 0; j < h1_size; ++j) {
            float sum = hd.fc1_b[j];
            for (int i = 0; i < in_dim; ++i) sum += (static_cast<float>(hd.fc1_w[j][i]) / QW_F) * input[i];
            h1[j] = sum < 0.0f ? 0.0f : (sum > 1.0f ? 1.0f : sum);
        }
        alignas(32) float h2[MAX_H2_SIZE];
        for (int j = 0; j < h2_size; ++j) {
            float sum = hd.fc2_b[j];
            for (int i = 0; i < h1_size; ++i) sum += hd.fc2_w[j][i] * h1[i];
            h2[j] = sum < 0.0f ? 0.0f : (sum > 1.0f ? 1.0f : sum);
        }
        float out = psqt_val + hd.out_b;
        for (int j = 0; j < h2_size; ++j) out += hd.out_w[j] * h2[j];
        return static_cast<int>(out * 100.0f + (out >= 0.0f ? 0.5f : -0.5f));
#endif
    }

    // --- ME1NNUE6: HalfKA Opp-King + Pawn-Pairs/Structure + Threat Inputs ---
    inline int v6_extract_pawn_features(const Board& b, int persp, int hm, int* out_idx) const {
        int n = 0;
        // Collect pawns per mapped file [0..7], storing (rank 0..5, rel_color 0..1)
        uint8_t file_ranks[8][8];
        uint8_t file_cols[8][8];
        int file_cnt[8]{};

        // Also track presence bitmasks [rel_c][file] over ranks 0..5 for O(1) passed/protected/phalanx/isolated
        uint8_t rmask[2][8]{};

        for (int c = 0; c < 2; ++c) {
            int rel_c = (c == persp) ? 0 : 1;
            U64 pawns = b.bb[c][PAWN];
            while (pawns) {
                int sq = pop_lsb(pawns);
                int msq = orient_sq(sq, persp) ^ hm;
                int f = msq & 7;
                int r = (msq >> 3) - 1; // ranks 2..7 -> 0..5
                if (r < 0 || r > 5) continue;
                rmask[rel_c][f] |= static_cast<uint8_t>(1u << r);
                int k = file_cnt[f]++;
                file_ranks[f][k] = static_cast<uint8_t>(r);
                file_cols[f][k] = static_cast<uint8_t>(rel_c);
            }
        }

        // Sort each file's pawns by rank ascending (tiny insertion sort, typically 0..2 pawns per file)
        for (int f = 0; f < 8; ++f) {
            int cnt = file_cnt[f];
            for (int i = 1; i < cnt; ++i) {
                uint8_t kr = file_ranks[f][i];
                uint8_t kc = file_cols[f][i];
                int j = i - 1;
                while (j >= 0 && file_ranks[f][j] > kr) {
                    file_ranks[f][j + 1] = file_ranks[f][j];
                    file_cols[f][j + 1] = file_cols[f][j];
                    --j;
                }
                file_ranks[f][j + 1] = kr;
                file_cols[f][j + 1] = kc;
            }
        }

        // Sub-block 2a: Same-file pawn pairs (480 features)
        for (int f = 0; f < 8; ++f) {
            int cnt = file_cnt[f];
            for (int i = 0; i < cnt; ++i) {
                int r1 = file_ranks[f][i], c1 = file_cols[f][i];
                for (int j = i + 1; j < cnt; ++j) {
                    int r2 = file_ranks[f][j], c2 = file_cols[f][j];
                    int pair_id = r1 * (11 - r1) / 2 + (r2 - r1 - 1);
                    out_idx[n++] = V6_PAWNPAIR_OFFSET + f * 60 + pair_id * 4 + c1 * 2 + c2;
                }
            }
        }

        // Sub-block 2b: Adjacent-file pawn pairs (1008 features)
        for (int f = 0; f < 7; ++f) {
            int cnt1 = file_cnt[f], cnt2 = file_cnt[f + 1];
            if (!cnt1 || !cnt2) continue;
            int base_f = V6_PAWNPAIR_OFFSET + 480 + f * 144;
            for (int i = 0; i < cnt1; ++i) {
                int r1 = file_ranks[f][i], c1 = file_cols[f][i];
                for (int j = 0; j < cnt2; ++j) {
                    int r2 = file_ranks[f + 1][j], c2 = file_cols[f + 1][j];
                    out_idx[n++] = base_f + (r1 * 6 + r2) * 4 + c1 * 2 + c2;
                }
            }
        }

        // Sub-block 2c: Passed / Protected / Phalanx / Isolated flags (384 features)
        for (int f = 0; f < 8; ++f) {
            int cnt = file_cnt[f];
            uint8_t adj_f_w = (f > 0 ? rmask[0][f - 1] : 0) | (f < 7 ? rmask[0][f + 1] : 0);
            uint8_t adj_f_b = (f > 0 ? rmask[1][f - 1] : 0) | (f < 7 ? rmask[1][f + 1] : 0);
            uint8_t span_w = rmask[0][f] | adj_f_w;
            uint8_t span_b = rmask[1][f] | adj_f_b;

            for (int i = 0; i < cnt; ++i) {
                int r = file_ranks[f][i];
                int rc = file_cols[f][i];
                int sq_off = rc * 48 + r * 8 + f;
                uint8_t enemy_span = (rc == 0) ? span_b : span_w;
                uint8_t friendly_adj = (rc == 0) ? adj_f_w : adj_f_b;

                // Passed: no enemy pawn ahead on {f-1, f, f+1}
                uint8_t ahead_mask = (rc == 0)
                    ? static_cast<uint8_t>(0x3Fu & ~((1u << (r + 1)) - 1u))
                    : static_cast<uint8_t>((1u << r) - 1u);
                if ((enemy_span & ahead_mask) == 0) {
                    out_idx[n++] = V6_PAWNPAIR_OFFSET + 1488 + sq_off;
                }
                // Protected: friendly pawn diagonally behind
                int behind_r = (rc == 0) ? (r - 1) : (r + 1);
                if (behind_r >= 0 && behind_r <= 5 && (friendly_adj & (1u << behind_r))) {
                    out_idx[n++] = V6_PAWNPAIR_OFFSET + 1488 + 96 + sq_off;
                }
                // Phalanx: friendly pawn on same rank adjacent file
                if (friendly_adj & (1u << r)) {
                    out_idx[n++] = V6_PAWNPAIR_OFFSET + 1488 + 192 + sq_off;
                }
                // Isolated: no friendly pawn on adjacent files
                if (friendly_adj == 0) {
                    out_idx[n++] = V6_PAWNPAIR_OFFSET + 1488 + 288 + sq_off;
                }
            }
        }
        return n;
    }

    // Single-pass dual-perspective threat extractor: computes all sliding/leaper attacks ONCE
    // and emits both WHITE and BLACK perspective feature indices simultaneously.
    inline void v6_extract_threat_features_both(const Board& b, int hm_w, int hm_b,
                                                int* out_w, int& nw, int* out_b, int& nb) const {
        const U64 all = b.all_occ;
        constexpr U64 NOT_FILE_A = 0xFEFEFEFEFEFEFEFEULL;
        constexpr U64 NOT_FILE_H = 0x7F7F7F7F7F7F7F7FULL;
        const int xor_b = 56 ^ hm_b;

        auto emit_both = [&](U64 atk, int atk_c, int atk_pt) {
            if (!atk) return;
            const int dir_w = (atk_c == WHITE) ? 0 : 1;
            const int dir_b = dir_w ^ 1;
            const int base_w = V6_THREAT_OFFSET + (dir_w * 36 + atk_pt * 6) * 64;
            const int base_b = V6_THREAT_OFFSET + (dir_b * 36 + atk_pt * 6) * 64;
            while (atk) {
                int tsq = pop_lsb(atk);
                int tpt64 = b.piece_on[tsq] << 6;
                out_w[nw++] = base_w + tpt64 + (tsq ^ hm_w);
                out_b[nb++] = base_b + tpt64 + (tsq ^ xor_b);
            }
        };

        for (int atk_c = 0; atk_c < 2; ++atk_c) {
            const U64 enemy_occ = b.occ[opp_color(atk_c)];
            if (!enemy_occ) continue;

            // 0: Pawn attacks (union in 2 shifts)
            U64 p_bb = b.bb[atk_c][PAWN];
            U64 p_atk = (atk_c == WHITE)
                ? (((p_bb & NOT_FILE_A) << 7) | ((p_bb & NOT_FILE_H) << 9))
                : (((p_bb & NOT_FILE_H) >> 7) | ((p_bb & NOT_FILE_A) >> 9));
            emit_both(p_atk & enemy_occ, atk_c, PAWN);

            // 1: Knight attacks
            U64 n_atk = 0;
            U64 knights = b.bb[atk_c][KNIGHT];
            while (knights) n_atk |= G_TABLES.knight_attacks[pop_lsb(knights)];
            emit_both(n_atk & enemy_occ, atk_c, KNIGHT);

            // 2: Bishop attacks
            U64 b_atk = 0;
            U64 bishops = b.bb[atk_c][BISHOP];
            while (bishops) b_atk |= bishop_attacks(pop_lsb(bishops), all);
            emit_both(b_atk & enemy_occ, atk_c, BISHOP);

            // 3: Rook attacks
            U64 r_atk = 0;
            U64 rooks = b.bb[atk_c][ROOK];
            while (rooks) r_atk |= rook_attacks(pop_lsb(rooks), all);
            emit_both(r_atk & enemy_occ, atk_c, ROOK);

            // 4: Queen attacks
            U64 q_atk = 0;
            U64 queens = b.bb[atk_c][QUEEN];
            while (queens) {
                int sq = pop_lsb(queens);
                q_atk |= bishop_attacks(sq, all) | rook_attacks(sq, all);
            }
            emit_both(q_atk & enemy_occ, atk_c, QUEEN);

            // 5: King attacks
            int ksq = b.king_sq(atk_c);
            if (ksq >= 0 && ksq < 64) {
                emit_both(G_TABLES.king_attacks[ksq] & enemy_occ, atk_c, KING);
            }
        }
    }

    // Zero-init row summation with precomputed row pointers & 8-YMM register tiling (used on PawnAccCache misses)
    inline void v6_sum_rows_zero(int16_t* dst, const int* idx, int n_idx) const {
        const int16_t* base = ft_weight.data();
        const size_t stride = static_cast<size_t>(acc_size);
        const int16_t* rows[640];
        for (int k = 0; k < n_idx; ++k) rows[k] = base + size_t(idx[k]) * stride;
#ifdef __AVX2__
        int i = 0;
        for (; i + 128 <= acc_size; i += 128) {
            __m256i r0 = _mm256_setzero_si256();
            __m256i r1 = _mm256_setzero_si256();
            __m256i r2 = _mm256_setzero_si256();
            __m256i r3 = _mm256_setzero_si256();
            __m256i r4 = _mm256_setzero_si256();
            __m256i r5 = _mm256_setzero_si256();
            __m256i r6 = _mm256_setzero_si256();
            __m256i r7 = _mm256_setzero_si256();
            for (int k = 0; k < n_idx; ++k) {
                const int16_t* row = rows[k] + i;
                r0 = _mm256_add_epi16(r0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 0)));
                r1 = _mm256_add_epi16(r1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 16)));
                r2 = _mm256_add_epi16(r2, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 32)));
                r3 = _mm256_add_epi16(r3, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 48)));
                r4 = _mm256_add_epi16(r4, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 64)));
                r5 = _mm256_add_epi16(r5, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 80)));
                r6 = _mm256_add_epi16(r6, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 96)));
                r7 = _mm256_add_epi16(r7, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 112)));
            }
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 0), r0);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 16), r1);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 32), r2);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 48), r3);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 64), r4);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 80), r5);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 96), r6);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 112), r7);
        }
        for (; i < acc_size; i += 32) {
            __m256i r0 = _mm256_setzero_si256();
            __m256i r1 = _mm256_setzero_si256();
            for (int k = 0; k < n_idx; ++k) {
                const int16_t* row = rows[k] + i;
                r0 = _mm256_add_epi16(r0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row)));
                r1 = _mm256_add_epi16(r1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + 16)));
            }
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), r0);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 16), r1);
        }
#else
        for (int i = 0; i < acc_size; ++i) {
            int sum = 0;
            for (int k = 0; k < n_idx; ++k) sum += rows[k][i];
            dst[i] = static_cast<int16_t>(sum);
        }
#endif
    }

    int evaluate_v6(const Board& b, const Accumulator& base_acc, PawnAccCache& pawn_cache, int piece_count = 32) const {
        const int wk = b.king_sq(WHITE);
        const int bk = b.king_sq(BLACK);
        if (wk < 0 || bk < 0) return evaluate(base_acc, b.turn, piece_count);

        const int ok_w = orient_sq(wk, WHITE);
        const int ok_b = orient_sq(bk, BLACK);
        const int hm_w = (ok_w & 4) ? 7 : 0;
        const int hm_b = (ok_b & 4) ? 7 : 0;
        const int hm[2] = {hm_w, hm_b};
        const int k_bucket[2] = {
            (((ok_w ^ hm_w) >> 3) << 2) | ((ok_w ^ hm_w) & 3),
            (((ok_b ^ hm_b) >> 3) << 2) | ((ok_b ^ hm_b) & 3)
        };
        const int opp_ksq[2] = {bk, wk};

        // 1. Lookup or compute Pawn-Pair + Structure accumulator (95%+ hit rate on pawn_hash)
        U64 pkey = b.pawn_hash ^ (hm_w ? 0x9E3779B97F4A7C15ULL : 0ULL) ^ (hm_b ? 0xBF58476D1CE4E5B9ULL : 0ULL);
        PawnAccEntry& pe = pawn_cache.entries[pkey & PawnAccCache::MASK];
        if (!pe.valid || pe.key != pkey) {
            pe.key = pkey;
            pe.valid = true;
            const size_t stride = static_cast<size_t>(acc_size);
            int p_idx[640];
            for (int persp = 0; persp < 2; ++persp) {
                if (has_psqt) std::memset(pe.psqt[persp], 0, sizeof(pe.psqt[persp]));
                int np = v6_extract_pawn_features(b, persp, hm[persp], p_idx);
                if (np > 0) {
                    v6_sum_rows_zero(pe.v[persp], p_idx, np);
                    if (has_psqt) {
                        for (int k = 0; k < np; ++k) psqt_add(pe.psqt[persp], p_idx[k]);
                    }
                } else {
                    std::memset(pe.v[persp], 0, stride * sizeof(int16_t));
                }
            }
        }

        // 2. Single-pass extraction of HalfKA Opp-King + Threat Inputs for BOTH perspectives
        int extra_idx[2][512];
        int n_ex[2] = {1, 1};
        extra_idx[WHITE][0] = V6_HALFKA_OFFSET + k_bucket[WHITE] * 64 + (orient_sq(opp_ksq[WHITE], WHITE) ^ hm_w);
        extra_idx[BLACK][0] = V6_HALFKA_OFFSET + k_bucket[BLACK] * 64 + (orient_sq(opp_ksq[BLACK], BLACK) ^ hm_b);
        v6_extract_threat_features_both(b, hm_w, hm_b, extra_idx[WHITE], n_ex[WHITE], extra_idx[BLACK], n_ex[BLACK]);

        const int turn = b.turn;
        const int opp = opp_color(turn);
        const int bucket = (num_buckets > 1)
            ? std::min(num_buckets - 1, std::max(0, (piece_count - 3) / 4))
            : 0;
        const BucketHead& hd = heads[bucket];

        // 3. Single-bucket PSQT accumulation (only computes the active material bucket!)
        float psqt_val = 0.0f;
        if (has_psqt) {
            int32_t psqt_stm = base_acc.psqt[turn][bucket] + pe.psqt[turn][bucket];
            const int16_t* pw = psqt_weight.data();
            const size_t nb = static_cast<size_t>(num_buckets);
            for (int k = 0; k < n_ex[turn]; ++k) {
                psqt_stm += pw[static_cast<size_t>(extra_idx[turn][k]) * nb + bucket];
            }
            int32_t psqt_opp = base_acc.psqt[opp][bucket] + pe.psqt[opp][bucket];
            for (int k = 0; k < n_ex[opp]; ++k) {
                psqt_opp += pw[static_cast<size_t>(extra_idx[opp][k]) * nb + bucket];
            }
            psqt_val = 0.5f * static_cast<float>(psqt_stm - psqt_opp) / QPSQT_F;
        }

#ifdef __AVX2__
        // 4. Register-fused FT row summation + Pairwise ClippedReLU + NNZ emission (zero full_acc stack buffer!)
        alignas(64) uint8_t input_u8[MAX_ACC_SIZE * 2];
        alignas(64) uint16_t nz_chunks[MAX_ACC_SIZE * 2 / 4 + 8];
        int nnz = 0;

        const __m256i vzero = _mm256_setzero_si256();
        const __m256i vmax = _mm256_set1_epi16(QA);
        const __m256i vone16 = _mm256_set1_epi16(1);
        const __m256i v64 = _mm256_set1_epi16(64);
        const int16_t* ft_base = ft_weight.data();
        const size_t stride = static_cast<size_t>(acc_size);
        const int half = acc_size >> 1;

        auto emit_nnz = [&](__m256i packed, int base_c) {
            uint32_t mask = static_cast<uint32_t>(_mm256_movemask_ps(
                _mm256_castsi256_ps(_mm256_cmpeq_epi32(packed, vzero)))) ^ 0xFFu;
            __m128i vbase = _mm_set1_epi16(static_cast<int16_t>(base_c));
            __m128i vidx = _mm_add_epi16(
                vbase, _mm_load_si128(reinterpret_cast<const __m128i*>(G_NNZ_LUT.table[mask])));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(nz_chunks + nnz), vidx);
            nnz += __builtin_popcount(mask);
        };

        auto fused_pack_pairwise = [&](int persp, uint8_t* dst, int base_chunk_offset) {
            const int16_t* base_v = base_acc.v[persp];
            const int16_t* pawn_v = pe.v[persp];
            const int ne = n_ex[persp];
            const int16_t* rows[512];
            for (int k = 0; k < ne; ++k) rows[k] = ft_base + static_cast<size_t>(extra_idx[persp][k]) * stride;

            for (int i = 0; i < half; i += 32) {
                __m256i a0 = _mm256_add_epi16(
                    _mm256_load_si256(reinterpret_cast<const __m256i*>(base_v + i)),
                    _mm256_load_si256(reinterpret_cast<const __m256i*>(pawn_v + i)));
                __m256i a1 = _mm256_add_epi16(
                    _mm256_load_si256(reinterpret_cast<const __m256i*>(base_v + i + 16)),
                    _mm256_load_si256(reinterpret_cast<const __m256i*>(pawn_v + i + 16)));
                __m256i b0 = _mm256_add_epi16(
                    _mm256_load_si256(reinterpret_cast<const __m256i*>(base_v + half + i)),
                    _mm256_load_si256(reinterpret_cast<const __m256i*>(pawn_v + half + i)));
                __m256i b1 = _mm256_add_epi16(
                    _mm256_load_si256(reinterpret_cast<const __m256i*>(base_v + half + i + 16)),
                    _mm256_load_si256(reinterpret_cast<const __m256i*>(pawn_v + half + i + 16)));

                for (int k = 0; k < ne; ++k) {
                    const int16_t* r = rows[k];
                    a0 = _mm256_add_epi16(a0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r + i)));
                    a1 = _mm256_add_epi16(a1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r + i + 16)));
                    b0 = _mm256_add_epi16(b0, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r + half + i)));
                    b1 = _mm256_add_epi16(b1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(r + half + i + 16)));
                }

                a0 = _mm256_min_epi16(_mm256_max_epi16(a0, vzero), vmax);
                a1 = _mm256_min_epi16(_mm256_max_epi16(a1, vzero), vmax);
                b0 = _mm256_min_epi16(_mm256_max_epi16(b0, vzero), vmax);
                b1 = _mm256_min_epi16(_mm256_max_epi16(b1, vzero), vmax);

                a0 = _mm256_srli_epi16(_mm256_add_epi16(a0, vone16), 1);
                a1 = _mm256_srli_epi16(_mm256_add_epi16(a1, vone16), 1);
                b0 = _mm256_srli_epi16(_mm256_add_epi16(b0, vone16), 1);
                b1 = _mm256_srli_epi16(_mm256_add_epi16(b1, vone16), 1);

                a0 = _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(a0, b0), v64), 7);
                a1 = _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(a1, b1), v64), 7);

                __m256i packed = _mm256_permute4x64_epi64(
                    _mm256_packus_epi16(a0, a1), _MM_SHUFFLE(3, 1, 2, 0));
                _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), packed);
                emit_nnz(packed, base_chunk_offset + (i >> 2));
            }
        };

        fused_pack_pairwise(turn, input_u8, 0);
        fused_pack_pairwise(opp, input_u8 + half, half >> 2);
        return evaluate_avx2_head(input_u8, nz_chunks, nnz, psqt_val, hd);
#else
        Accumulator full_acc;
        const int16_t* ft_base = ft_weight.data();
        const size_t stride = static_cast<size_t>(acc_size);
        for (int persp = 0; persp < 2; ++persp) {
            for (int i = 0; i < acc_size; ++i) {
                int sum = static_cast<int>(base_acc.v[persp][i]) + static_cast<int>(pe.v[persp][i]);
                for (int k = 0; k < n_ex[persp]; ++k) {
                    sum += ft_base[static_cast<size_t>(extra_idx[persp][k]) * stride + i];
                }
                full_acc.v[persp][i] = static_cast<int16_t>(sum);
            }
            if (has_psqt) {
                full_acc.psqt[persp][bucket] = base_acc.psqt[persp][bucket] + pe.psqt[persp][bucket];
                for (int k = 0; k < n_ex[persp]; ++k) {
                    full_acc.psqt[persp][bucket] += psqt_weight[static_cast<size_t>(extra_idx[persp][k]) * num_buckets + bucket];
                }
            }
        }
        return evaluate(full_acc, turn, piece_count);
#endif
    }

    int evaluate_board(const Board& b) const {
        Accumulator acc;
        refresh(b, acc);
        if (is_v6) {
            PawnAccCache tmp_cache;
            return evaluate_v6(b, acc, tmp_cache, popcount(b.all_occ));
        }
        return evaluate(acc, b.turn, popcount(b.all_occ));
    }
};

} // namespace me1
