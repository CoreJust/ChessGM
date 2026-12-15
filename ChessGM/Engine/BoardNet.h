#pragma once
#include "Chess/Board.h"
#include <algorithm>
#if defined(__AVX2__)
#include <immintrin.h>
#endif

namespace engine::boardnet {
    constexpr i32 Width = 96;

    // BoardNet.bin stores these arrays consecutively in little-endian order.
    struct Weights {
        i16 input[27648][Width];
        i16 bias[1][Width];
        i16 output[16][Width];
        i16 mix[8][2 * Width];
        i16 projection[8][8];
        i32 mixBias[8];
        i32 tempo[8];
    };

    alignas(32) inline Weights weights;

#if defined(__AVX2__)
    constexpr i32 Lanes = Width / 16;

    inline __m256i read(const i16* row) noexcept {
        return _mm256_load_si256(reinterpret_cast<const __m256i*>(row));
    }

    inline i32 reduce(__m256i value) noexcept {
        auto v = _mm_add_epi32(_mm256_castsi256_si128(value), _mm256_extracti128_si256(value,1));
        v = _mm_hadd_epi32(v,v);
        return _mm_cvtsi128_si32(_mm_hadd_epi32(v,v));
    }

    struct Accumulator {
        __m256i x[Lanes];

        Accumulator() noexcept {
            for (i32 j = 0; j < Lanes; ++j) x[j] = read(weights.bias[0]+16*j);
        }

        inline void add(const i16* row) noexcept {
            for (i32 j = 0; j < Lanes; ++j) x[j] = _mm256_add_epi16(x[j], read(row+16*j));
        }

        void subtract(const i16* row) noexcept {
            for (i32 j = 0; j < Lanes; ++j) x[j] = _mm256_sub_epi16(x[j], read(row+16*j));
        }

        inline i32 project(const i16* row) noexcept {
            auto sum = _mm256_setzero_si256();
            for (i32 j = 0; j < Lanes; ++j) {
                x[j] = _mm256_min_epi16(_mm256_set1_epi16(127), _mm256_max_epi16(x[j], _mm256_setzero_si256()));
                const auto square = _mm256_mullo_epi16(x[j],x[j]);
                sum = _mm256_add_epi32(sum,_mm256_madd_epi16(square,read(row+16*j)));
            }
            return reduce(sum);
        }
    };
#else
    struct Accumulator {
        i16 x[Width];

        Accumulator() noexcept {
            for (i32 j = 0; j < Width; ++j) {
                x[j] = weights.bias[0][j];
            }
        }

        void add(const i16* row) noexcept {
            for (i32 j = 0; j < Width; ++j) {
                x[j] = static_cast<i16>(x[j] + row[j]);
            }
        }

        void subtract(const i16* row) noexcept {
            for (i32 j = 0; j < Width; ++j) {
                x[j] = static_cast<i16>(x[j] - row[j]);
            }
        }

        i32 project(const i16* row) noexcept {
            // Packed AVX2 sums wrap modulo 2^32.
            u32 sum = 0;
            for (i32 j = 0; j < Width; ++j) {
                x[j] = std::clamp<i16>(x[j], 0, 127);
                sum += static_cast<u32>(x[j] * x[j] * row[j]);
            }
            return static_cast<i32>(sum);
        }
    };
#endif

    inline i32 score(const Board& board, i32 phase, Accumulator white, Accumulator black) noexcept {
        auto& us = board.side() == Color::WHITE ? white : black;
        auto& them = board.side() == Color::WHITE ? black : white;
        i64 total = i64(us.project(weights.output[phase*2])) - them.project(weights.output[phase*2 + 1]) + weights.tempo[phase];
        for (i32 i = 0; i < 8; ++i) {
#if defined(__AVX2__)
            auto usSum = _mm256_setzero_si256();
            auto themSum = _mm256_setzero_si256();
            for (i32 j = 0; j < Lanes; ++j) {
                usSum = _mm256_add_epi32(usSum, _mm256_madd_epi16(us.x[j], read(weights.mix[i] + 16 * j)));
                themSum = _mm256_add_epi32(themSum, _mm256_madd_epi16(them.x[j], read(weights.mix[i] + Width + 16 * j)));
            }
            const i32 mixed = reduce(_mm256_add_epi32(usSum, themSum));
#else
            i32 mixed = 0;
            for (i32 j = 0; j < Width; ++j) {
                mixed += us.x[j] * weights.mix[i][j] + them.x[j] * weights.mix[i][Width + j];
            }
#endif
            const i32 h = static_cast<i32>(std::clamp<i64>((i64(mixed) + weights.mixBias[i] + 128) >> 8, 0, 127));
            total += h*h*weights.projection[phase][i];
        }
        const auto score = static_cast<i32>((total * 200) / (127LL * 127 * 1024));
        const auto material = board.materialByColor(board.side()) - board.materialByColor(board.side().getOpposite());
        return std::clamp(score + 90 * material, -3000, 3000);
    }
}
