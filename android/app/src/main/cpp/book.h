#pragma once

#include "board.h"
#include "polyglot_keys.h"
#include "types.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace me1 {

struct PolyglotEntry {
    uint64_t key;
    uint16_t move;
    uint16_t weight;
    uint32_t learn;
};

class PolyglotBook {
public:
    std::vector<PolyglotEntry> entries;
    std::string loaded_path;
    bool loaded = false;

    static inline uint16_t bswap16(uint16_t v) {
        return static_cast<uint16_t>((v >> 8) | (v << 8));
    }

    static inline uint32_t bswap32(uint32_t v) {
        return ((v & 0x000000FFu) << 24)
             | ((v & 0x0000FF00u) << 8)
             | ((v & 0x00FF0000u) >> 8)
             | ((v & 0xFF000000u) >> 24);
    }

    static inline uint64_t bswap64(uint64_t v) {
        return ((v & 0x00000000000000FFULL) << 56)
             | ((v & 0x000000000000FF00ULL) << 40)
             | ((v & 0x0000000000FF0000ULL) << 24)
             | ((v & 0x00000000FF000000ULL) << 8)
             | ((v & 0x000000FF00000000ULL) >> 8)
             | ((v & 0x0000FF0000000000ULL) >> 24)
             | ((v & 0x00FF000000000000ULL) >> 40)
             | ((v & 0xFF00000000000000ULL) >> 56);
    }

    // Exact official Polyglot Zobrist hash (matches python-chess chess.polyglot.zobrist_hash bit-for-bit)
    static uint64_t polyglot_hash(const Board& b) {
        // Polyglot piece kind mapping:
        // 0=BP, 1=WP, 2=BN, 3=WN, 4=BB, 5=WB, 6=BR, 7=WR, 8=BQ, 9=WQ, 10=BK, 11=WK
        static constexpr int PG_KIND[2][6] = {
            {1, 3, 5, 7, 9, 11}, // WHITE: P, N, B, R, Q, K
            {0, 2, 4, 6, 8, 10}  // BLACK: P, N, B, R, Q, K
        };

        uint64_t h = 0;
        for (int c = 0; c < 2; ++c) {
            for (int p = 0; p < 6; ++p) {
                U64 bb = b.bb[c][p];
                int kind = PG_KIND[c][p];
                while (bb) {
                    int sq = pop_lsb(bb);
                    h ^= POLYGLOT_RANDOM[64 * kind + sq];
                }
            }
        }

        // Castling rights: 768=WK, 769=WQ, 770=BK, 771=BQ
        if (b.castle_rights & CASTLE_WK) h ^= POLYGLOT_RANDOM[768];
        if (b.castle_rights & CASTLE_WQ) h ^= POLYGLOT_RANDOM[769];
        if (b.castle_rights & CASTLE_BK) h ^= POLYGLOT_RANDOM[770];
        if (b.castle_rights & CASTLE_BQ) h ^= POLYGLOT_RANDOM[771];

        // En passant: Polyglot ONLY hashes EP file if an enemy pawn can pseudo-legally capture EP!
        if (b.ep_sq != -1) {
            int ep_file = file_of(b.ep_sq);
            int pawn_rank = (b.turn == WHITE) ? 4 : 3; // rank 5 (idx 4) for White STM, rank 4 (idx 3) for Black STM
            U64 our_pawns = b.bb[b.turn][PAWN];
            bool has_ep_pawn = false;
            if (ep_file > 0 && (our_pawns & (1ULL << make_sq(ep_file - 1, pawn_rank)))) has_ep_pawn = true;
            if (ep_file < 7 && (our_pawns & (1ULL << make_sq(ep_file + 1, pawn_rank)))) has_ep_pawn = true;
            if (has_ep_pawn) {
                h ^= POLYGLOT_RANDOM[772 + ep_file];
            }
        }

        // Side to move: Polyglot XORs key 780 when White is to move
        if (b.turn == WHITE) {
            h ^= POLYGLOT_RANDOM[780];
        }
        return h;
    }

    bool load(const std::string& path) {
        entries.clear();
        loaded = false;
        loaded_path.clear();

        std::ifstream ifs(path, std::ios::binary | std::ios::ate);
        if (!ifs.is_open()) return false;

        std::streamsize sz = ifs.tellg();
        if (sz <= 0 || (sz % 16) != 0) return false;
        ifs.seekg(0, std::ios::beg);

        size_t count = static_cast<size_t>(sz / 16);
        entries.resize(count);

        std::vector<uint8_t> raw(static_cast<size_t>(sz));
        if (!ifs.read(reinterpret_cast<char*>(raw.data()), sz)) {
            entries.clear();
            return false;
        }

        for (size_t i = 0; i < count; ++i) {
            const uint8_t* p = raw.data() + i * 16;
            uint64_t k = 0;
            uint16_t m = 0, w = 0;
            uint32_t l = 0;
            std::memcpy(&k, p, 8);
            std::memcpy(&m, p + 8, 2);
            std::memcpy(&w, p + 10, 2);
            std::memcpy(&l, p + 12, 4);
            entries[i].key = bswap64(k);
            entries[i].move = bswap16(m);
            entries[i].weight = bswap16(w);
            entries[i].learn = bswap32(l);
        }

        loaded_path = path;
        loaded = !entries.empty();
        return loaded;
    }

    Move probe(Board& b, bool best_only = false) const {
        if (!loaded || entries.empty()) return MOVE_NONE;
        uint64_t key = polyglot_hash(b);

        auto it = std::lower_bound(
            entries.begin(), entries.end(), key,
            [](const PolyglotEntry& e, uint64_t k) { return e.key < k; }
        );
        if (it == entries.end() || it->key != key) return MOVE_NONE;

        MoveList legal;
        b.generate_legal_moves(legal, false);
        if (legal.empty()) return MOVE_NONE;

        struct Candidate {
            Move move;
            uint32_t weight;
        };
        std::vector<Candidate> cands;
        uint64_t total_w = 0;

        for (; it != entries.end() && it->key == key; ++it) {
            uint16_t pm = it->move;
            int to_sq = pm & 63;
            int from_sq = (pm >> 6) & 63;
            int promo_code = (pm >> 12) & 7;
            int promo_piece = NO_PIECE;
            if (promo_code == 1) promo_piece = KNIGHT;
            else if (promo_code == 2) promo_piece = BISHOP;
            else if (promo_code == 3) promo_piece = ROOK;
            else if (promo_code == 4) promo_piece = QUEEN;

            // Polyglot encodes castling as King -> Rook square; normalize to King -> Dest square
            if (b.piece_on[from_sq] == KING) {
                if (from_sq == 4 && to_sq == 7) to_sq = 6;
                else if (from_sq == 4 && to_sq == 0) to_sq = 2;
                else if (from_sq == 60 && to_sq == 63) to_sq = 62;
                else if (from_sq == 60 && to_sq == 56) to_sq = 58;
            }

            for (int i = 0; i < legal.size(); ++i) {
                Move lm = legal[i];
                if (move_from(lm) == from_sq && move_to(lm) == to_sq && move_promo(lm) == promo_piece) {
                    uint32_t w = std::max<uint32_t>(1, it->weight);
                    cands.push_back({lm, w});
                    total_w += w;
                    break;
                }
            }
        }

        if (cands.empty()) return MOVE_NONE;

        if (best_only || cands.size() == 1) {
            auto best_it = std::max_element(
                cands.begin(), cands.end(),
                [](const Candidate& a, const Candidate& b) { return a.weight < b.weight; }
            );
            return best_it->move;
        }

        // Weighted random selection among book moves
        static thread_local std::mt19937_64 rng(std::random_device{}());
        std::uniform_int_distribution<uint64_t> dist(0, total_w - 1);
        uint64_t pick = dist(rng);
        uint64_t acc = 0;
        for (const auto& c : cands) {
            acc += c.weight;
            if (pick < acc) return c.move;
        }
        return cands.front().move;
    }
};

} // namespace me1
