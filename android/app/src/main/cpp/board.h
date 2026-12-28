#pragma once

#include "types.h"

#include <array>
#include <cctype>
#include <sstream>
#include <string>
#include <vector>
#ifdef __BMI2__
#include <immintrin.h>
#endif

namespace me1 {

inline int pop_lsb(U64& b) {
    int sq = __builtin_ctzll(b);
    b &= b - 1;
    return sq;
}

inline int lsb(U64 b) {
    return __builtin_ctzll(b);
}

inline int popcount(U64 b) {
    return __builtin_popcountll(b);
}


struct MagicEntry {
    U64 mask = 0;
#ifdef __BMI2__
    const U64* table = nullptr;
    uint32_t offset = 0;
#else
    U64 magic = 0;
    uint32_t offset = 0;
    uint8_t shift = 0;
#endif
};

inline U64 slow_bishop_attacks(int sq, U64 occ) {
    U64 att = 0;
    int f = file_of(sq), r = rank_of(sq);
    for (int nf = f + 1, nr = r + 1; nf < 8 && nr < 8; ++nf, ++nr) {
        U64 bit = 1ULL << make_sq(nf, nr);
        att |= bit;
        if (occ & bit) break;
    }
    for (int nf = f - 1, nr = r + 1; nf >= 0 && nr < 8; --nf, ++nr) {
        U64 bit = 1ULL << make_sq(nf, nr);
        att |= bit;
        if (occ & bit) break;
    }
    for (int nf = f + 1, nr = r - 1; nf < 8 && nr >= 0; ++nf, --nr) {
        U64 bit = 1ULL << make_sq(nf, nr);
        att |= bit;
        if (occ & bit) break;
    }
    for (int nf = f - 1, nr = r - 1; nf >= 0 && nr >= 0; --nf, --nr) {
        U64 bit = 1ULL << make_sq(nf, nr);
        att |= bit;
        if (occ & bit) break;
    }
    return att;
}

inline U64 slow_rook_attacks(int sq, U64 occ) {
    U64 att = 0;
    int f = file_of(sq), r = rank_of(sq);
    for (int nf = f + 1; nf < 8; ++nf) {
        U64 bit = 1ULL << make_sq(nf, r);
        att |= bit;
        if (occ & bit) break;
    }
    for (int nf = f - 1; nf >= 0; --nf) {
        U64 bit = 1ULL << make_sq(nf, r);
        att |= bit;
        if (occ & bit) break;
    }
    for (int nr = r + 1; nr < 8; ++nr) {
        U64 bit = 1ULL << make_sq(f, nr);
        att |= bit;
        if (occ & bit) break;
    }
    for (int nr = r - 1; nr >= 0; --nr) {
        U64 bit = 1ULL << make_sq(f, nr);
        att |= bit;
        if (occ & bit) break;
    }
    return att;
}

struct Tables {
    U64 knight_attacks[64]{};
    U64 king_attacks[64]{};
    U64 pawn_attacks[2][64]{};
    int castle_mask[64]{};

    U64 zobrist_piece[2][6][64]{};
    U64 zobrist_castle[16]{};
    U64 zobrist_ep[9]{}; // 0..7 file, 8=none
    U64 zobrist_side = 0;

    MagicEntry bishop_magics[64]{};
    MagicEntry rook_magics[64]{};
    std::vector<U64> magic_table;

    Tables() {
        // SplitMix64 deterministic Zobrist keys
        U64 seed = 0x9E3779B97F4A7C15ULL;
        auto next_u64 = [&]() -> U64 {
            U64 z = (seed += 0x9E3779B97F4A7C15ULL);
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            return z ^ (z >> 31);
        };

        for (int c = 0; c < 2; ++c)
            for (int p = 0; p < 6; ++p)
                for (int s = 0; s < 64; ++s)
                    zobrist_piece[c][p][s] = next_u64();
        for (int i = 0; i < 16; ++i) zobrist_castle[i] = next_u64();
        for (int i = 0; i < 9; ++i) zobrist_ep[i] = next_u64();
        zobrist_side = next_u64();

        for (int s = 0; s < 64; ++s) castle_mask[s] = 15;
        castle_mask[0] &= ~CASTLE_WQ;
        castle_mask[4] &= ~(CASTLE_WK | CASTLE_WQ);
        castle_mask[7] &= ~CASTLE_WK;
        castle_mask[56] &= ~CASTLE_BQ;
        castle_mask[60] &= ~(CASTLE_BK | CASTLE_BQ);
        castle_mask[63] &= ~CASTLE_BK;

        const int kn_df[8] = {-2, -1, 1, 2, 2, 1, -1, -2};
        const int kn_dr[8] = {-1, -2, -2, -1, 1, 2, 2, 1};
        for (int sq = 0; sq < 64; ++sq) {
            int f = file_of(sq), r = rank_of(sq);
            U64 ka = 0, na = 0;
            for (int i = 0; i < 8; ++i) {
                int nf = f + kn_df[i], nr = r + kn_dr[i];
                if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
                    na |= 1ULL << make_sq(nf, nr);
            }
            for (int df = -1; df <= 1; ++df) {
                for (int dr = -1; dr <= 1; ++dr) {
                    if (df == 0 && dr == 0) continue;
                    int nf = f + df, nr = r + dr;
                    if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
                        ka |= 1ULL << make_sq(nf, nr);
                }
            }
            knight_attacks[sq] = na;
            king_attacks[sq] = ka;

            U64 wpa = 0, bpa = 0;
            if (r + 1 < 8) {
                if (f > 0) wpa |= 1ULL << make_sq(f - 1, r + 1);
                if (f < 7) wpa |= 1ULL << make_sq(f + 1, r + 1);
            }
            if (r - 1 >= 0) {
                if (f > 0) bpa |= 1ULL << make_sq(f - 1, r - 1);
                if (f < 7) bpa |= 1ULL << make_sq(f + 1, r - 1);
            }
            pawn_attacks[WHITE][sq] = wpa;
            pawn_attacks[BLACK][sq] = bpa;
        }

        // Deterministic Fancy Magic Bitboard initialization (O(1) slider attacks)
        U64 mseed = 0x123456789ABCDEF0ULL;
        auto mrand = [&]() -> U64 {
            U64 z = (mseed += 0x9E3779B97F4A7C15ULL);
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            return z ^ (z >> 31);
        };
        auto sparse_rand = [&]() -> U64 { return mrand() & mrand() & mrand(); };

        magic_table.reserve(107648);
        auto init_slider = [&](bool is_rook) {
            U64 occs[4096];
            U64 atts[4096];
            U64 used[4096];
            for (int sq = 0; sq < 64; ++sq) {
                int f = file_of(sq), r = rank_of(sq);
                U64 mask = 0;
                if (is_rook) {
                    for (int nf = f + 1; nf <= 6; ++nf) mask |= 1ULL << make_sq(nf, r);
                    for (int nf = f - 1; nf >= 1; --nf) mask |= 1ULL << make_sq(nf, r);
                    for (int nr = r + 1; nr <= 6; ++nr) mask |= 1ULL << make_sq(f, nr);
                    for (int nr = r - 1; nr >= 1; --nr) mask |= 1ULL << make_sq(f, nr);
                } else {
                    for (int nf = f + 1, nr = r + 1; nf <= 6 && nr <= 6; ++nf, ++nr) mask |= 1ULL << make_sq(nf, nr);
                    for (int nf = f - 1, nr = r + 1; nf >= 1 && nr <= 6; --nf, ++nr) mask |= 1ULL << make_sq(nf, nr);
                    for (int nf = f + 1, nr = r - 1; nf <= 6 && nr >= 1; ++nf, --nr) mask |= 1ULL << make_sq(nf, nr);
                    for (int nf = f - 1, nr = r - 1; nf >= 1 && nr >= 1; --nf, --nr) mask |= 1ULL << make_sq(nf, nr);
                }
                int bits = popcount(mask);
                int count = 1 << bits;
                int shift = 64 - bits;

                // Enumerate all subsets of mask via Carry-Rippler
                U64 sub = 0;
                for (int i = 0; i < count; ++i) {
                    occs[i] = sub;
                    atts[i] = is_rook ? slow_rook_attacks(sq, sub) : slow_bishop_attacks(sq, sub);
                    sub = (sub - mask) & mask;
                }

                MagicEntry& me = is_rook ? rook_magics[sq] : bishop_magics[sq];
                me.mask = mask;
                me.offset = static_cast<uint32_t>(magic_table.size());
                magic_table.resize(magic_table.size() + count, 0ULL);
#ifdef __BMI2__
                (void)used;
                (void)shift;
                for (int i = 0; i < count; ++i) {
                    uint32_t idx = static_cast<uint32_t>(_pext_u64(occs[i], mask));
                    magic_table[me.offset + idx] = atts[i];
                }
#else
                U64 magic = 0;
                while (true) {
                    U64 cand = sparse_rand();
                    if (popcount((mask * cand) & 0xFF00000000000000ULL) < 6 && bits >= 6) continue;
                    for (int i = 0; i < count; ++i) used[i] = ~0ULL;
                    bool ok = true;
                    for (int i = 0; i < count; ++i) {
                        uint32_t idx = static_cast<uint32_t>((occs[i] * cand) >> shift);
                        if (used[idx] == ~0ULL) used[idx] = atts[i];
                        else if (used[idx] != atts[i]) { ok = false; break; }
                    }
                    if (ok) { magic = cand; break; }
                }
                me.magic = magic;
                me.shift = static_cast<uint8_t>(shift);
                for (int i = 0; i < count; ++i) {
                    uint32_t idx = static_cast<uint32_t>((occs[i] * magic) >> shift);
                    magic_table[me.offset + idx] = atts[i];
                }
#endif
            }
        };
        init_slider(false);
        init_slider(true);
#ifdef __BMI2__
        // Bind direct table pointers after all magic_table resizes complete
        const U64* mt_base = magic_table.data();
        for (int sq = 0; sq < 64; ++sq) {
            bishop_magics[sq].table = mt_base + bishop_magics[sq].offset;
            rook_magics[sq].table = mt_base + rook_magics[sq].offset;
        }
#endif
    }
};

inline const Tables G_TABLES{};

inline const Tables& tables() {
    return G_TABLES;
}

inline U64 bishop_attacks(int sq, U64 occ) {
    const MagicEntry& m = G_TABLES.bishop_magics[sq];
#ifdef __BMI2__
    return m.table[_pext_u64(occ, m.mask)];
#else
    return G_TABLES.magic_table[m.offset + static_cast<uint32_t>(((occ & m.mask) * m.magic) >> m.shift)];
#endif
}

inline U64 rook_attacks(int sq, U64 occ) {
    const MagicEntry& m = G_TABLES.rook_magics[sq];
#ifdef __BMI2__
    return m.table[_pext_u64(occ, m.mask)];
#else
    return G_TABLES.magic_table[m.offset + static_cast<uint32_t>(((occ & m.mask) * m.magic) >> m.shift)];
#endif
}

class Board {
public:
    U64 bb[2][6]{};
    U64 occ[2]{};
    U64 all_occ = 0;
    int8_t piece_on[64]{};
    int8_t color_on[64]{};

    int turn = WHITE;
    int castle_rights = 0;
    int ep_sq = -1;
    int halfmove_clock = 0;
    int fullmove_number = 1;
    U64 hash = 0;
    U64 pawn_hash = 0;
    U64 nonpawn_hash[2]{};
    U64 major_hash = 0;
    static constexpr int MAX_HASH_HISTORY = 1024;
    U64 hash_history[MAX_HASH_HISTORY]{};
    int hist_len = 0;

    static constexpr const char* START_FEN =
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

    Board() { set_fen(START_FEN); }
    explicit Board(const std::string& fen) { set_fen(fen); }

    void clear() {
        for (int c = 0; c < 2; ++c) {
            occ[c] = 0;
            for (int p = 0; p < 6; ++p) bb[c][p] = 0;
        }
        all_occ = 0;
        for (int s = 0; s < 64; ++s) {
            piece_on[s] = NO_PIECE;
            color_on[s] = -1;
        }
        turn = WHITE;
        castle_rights = 0;
        ep_sq = -1;
        halfmove_clock = 0;
        fullmove_number = 1;
        hash = 0;
        pawn_hash = 0;
        nonpawn_hash[0] = 0;
        nonpawn_hash[1] = 0;
        major_hash = 0;
        hist_len = 0;
    }

    void put_piece(int sq, int ptype, int color) {
        U64 bit = 1ULL << sq;
        bb[color][ptype] |= bit;
        occ[color] |= bit;
        all_occ |= bit;
        piece_on[sq] = ptype;
        color_on[sq] = color;
        hash ^= tables().zobrist_piece[color][ptype][sq];
        if (ptype == PAWN) pawn_hash ^= tables().zobrist_piece[color][PAWN][sq];
        else {
            nonpawn_hash[color] ^= tables().zobrist_piece[color][ptype][sq];
            if (ptype == ROOK || ptype == QUEEN || ptype == KING) major_hash ^= tables().zobrist_piece[color][ptype][sq];
        }
    }

    void remove_piece(int sq) {
        int ptype = piece_on[sq];
        int color = color_on[sq];
        U64 bit = 1ULL << sq;
        bb[color][ptype] ^= bit;
        occ[color] ^= bit;
        all_occ ^= bit;
        piece_on[sq] = NO_PIECE;
        color_on[sq] = -1;
        hash ^= tables().zobrist_piece[color][ptype][sq];
        if (ptype == PAWN) pawn_hash ^= tables().zobrist_piece[color][PAWN][sq];
        else {
            nonpawn_hash[color] ^= tables().zobrist_piece[color][ptype][sq];
            if (ptype == ROOK || ptype == QUEEN || ptype == KING) major_hash ^= tables().zobrist_piece[color][ptype][sq];
        }
    }

    int king_sq(int color) const {
        return bb[color][KING] ? lsb(bb[color][KING]) : -1;
    }

    bool has_non_pawn_material(int color) const {
        return (bb[color][KNIGHT] | bb[color][BISHOP] | bb[color][ROOK] | bb[color][QUEEN]) != 0;
    }

    std::string to_fen() const {
        static const char pcs[2][6] = {
            {'P', 'N', 'B', 'R', 'Q', 'K'},
            {'p', 'n', 'b', 'r', 'q', 'k'}
        };
        std::string fen;
        fen.reserve(80);
        for (int r = 7; r >= 0; --r) {
            int empty = 0;
            for (int f = 0; f < 8; ++f) {
                int sq = make_sq(f, r);
                int pt = piece_on[sq];
                if (pt == NO_PIECE) {
                    ++empty;
                } else {
                    if (empty > 0) { fen.push_back(char('0' + empty)); empty = 0; }
                    fen.push_back(pcs[color_on[sq]][pt]);
                }
            }
            if (empty > 0) fen.push_back(char('0' + empty));
            if (r > 0) fen.push_back('/');
        }
        fen += (turn == WHITE) ? " w " : " b ";
        if (castle_rights == 0) {
            fen.push_back('-');
        } else {
            if (castle_rights & CASTLE_WK) fen.push_back('K');
            if (castle_rights & CASTLE_WQ) fen.push_back('Q');
            if (castle_rights & CASTLE_BK) fen.push_back('k');
            if (castle_rights & CASTLE_BQ) fen.push_back('q');
        }
        fen.push_back(' ');
        if (ep_sq >= 0) fen += sq_to_str(ep_sq);
        else fen.push_back('-');
        fen += " " + std::to_string(halfmove_clock) + " " + std::to_string(fullmove_number);
        return fen;
    }

    bool set_fen(const std::string& fen) {
        clear();
        std::istringstream iss(fen);
        std::string placement, stm, castling, ep;
        if (!(iss >> placement >> stm >> castling >> ep)) return false;

        int r = 7, f = 0;
        for (char ch : placement) {
            if (ch == '/') {
                --r;
                f = 0;
            } else if (std::isdigit(static_cast<unsigned char>(ch))) {
                f += (ch - '0');
            } else {
                int c = std::isupper(static_cast<unsigned char>(ch)) ? WHITE : BLACK;
                char lo = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                int pt = NO_PIECE;
                if (lo == 'p') pt = PAWN;
                else if (lo == 'n') pt = KNIGHT;
                else if (lo == 'b') pt = BISHOP;
                else if (lo == 'r') pt = ROOK;
                else if (lo == 'q') pt = QUEEN;
                else if (lo == 'k') pt = KING;
                if (pt != NO_PIECE && r >= 0 && r < 8 && f >= 0 && f < 8) {
                    put_piece(make_sq(f, r), pt, c);
                }
                ++f;
            }
        }

        turn = (stm == "b") ? BLACK : WHITE;
        if (turn == BLACK) hash ^= tables().zobrist_side;

        castle_rights = 0;
        if (castling.find('K') != std::string::npos) castle_rights |= CASTLE_WK;
        if (castling.find('Q') != std::string::npos) castle_rights |= CASTLE_WQ;
        if (castling.find('k') != std::string::npos) castle_rights |= CASTLE_BK;
        if (castling.find('q') != std::string::npos) castle_rights |= CASTLE_BQ;
        hash ^= tables().zobrist_castle[castle_rights];

        if (ep != "-" && ep.size() == 2) {
            ep_sq = make_sq(ep[0] - 'a', ep[1] - '1');
            hash ^= tables().zobrist_ep[file_of(ep_sq)];
        } else {
            ep_sq = -1;
            hash ^= tables().zobrist_ep[8];
        }

        if (!(iss >> halfmove_clock)) halfmove_clock = 0;
        if (!(iss >> fullmove_number)) fullmove_number = 1;
        if (hist_len < MAX_HASH_HISTORY) hash_history[hist_len] = hash;
        ++hist_len;
        return true;
    }

    bool is_square_attacked(int sq, int by_color) const {
        const auto& T = tables();
        if (T.pawn_attacks[opp_color(by_color)][sq] & bb[by_color][PAWN]) return true;
        if (T.knight_attacks[sq] & bb[by_color][KNIGHT]) return true;
        if (T.king_attacks[sq] & bb[by_color][KING]) return true;
        U64 diag = bb[by_color][BISHOP] | bb[by_color][QUEEN];
        if (diag && (bishop_attacks(sq, all_occ) & diag)) return true;
        U64 orth = bb[by_color][ROOK] | bb[by_color][QUEEN];
        if (orth && (rook_attacks(sq, all_occ) & orth)) return true;
        return false;
    }

    bool in_check(int color) const {
        int ksq = king_sq(color);
        return ksq >= 0 && is_square_attacked(ksq, opp_color(color));
    }

    bool in_check() const {
        return in_check(turn);
    }

    bool is_repetition_or_50move(int min_reps = 2) const {
        if (halfmove_clock >= 100) return true;
        int count = 0;
        int sz = std::min(hist_len, MAX_HASH_HISTORY);
        for (int i = sz - 3; i >= 0 && i >= sz - 1 - halfmove_clock; i -= 2) {
            if (hash_history[i] == hash) {
                ++count;
                if (count >= min_reps) return true;
            }
        }
        return false;
    }

    void make_move(Move m, Undo& u, MoveDelta* delta = nullptr) {
        const auto& T = tables();
        u.castle_rights = castle_rights;
        u.ep_sq = ep_sq;
        u.halfmove_clock = halfmove_clock;
        u.hash = hash;

        int from = move_from(m);
        int to = move_to(m);
        int pt = move_piece(m);
        int promo = move_promo(m);
        int us = turn;
        int them = opp_color(us);

        if (delta) {
            delta->num_removed = 0;
            delta->num_added = 0;
            delta->wk_moved = false;
            delta->bk_moved = false;
        }

        // XOR out old castle & ep
        hash ^= T.zobrist_castle[castle_rights];
        hash ^= T.zobrist_ep[ep_sq >= 0 ? file_of(ep_sq) : 8];

        // Remove moving piece
        remove_piece(from);
        if (delta) {
            if (pt == KING) {
                if (us == WHITE) delta->wk_moved = true;
                else delta->bk_moved = true;
            } else {
                delta->removed[delta->num_removed++] = {from, pt, us};
            }
        }

        // Captures
        if (move_is_ep(m)) {
            int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
            remove_piece(cap_sq);
            if (delta) delta->removed[delta->num_removed++] = {cap_sq, PAWN, them};
        } else if (move_is_capture(m)) {
            int cap_pt = piece_on[to];
            remove_piece(to);
            if (delta && cap_pt != KING && cap_pt != NO_PIECE) {
                delta->removed[delta->num_removed++] = {to, cap_pt, them};
            }
        }

        // Place destination piece
        int placed_pt = (promo != NO_PIECE) ? promo : pt;
        put_piece(to, placed_pt, us);
        if (delta && placed_pt != KING) {
            delta->added[delta->num_added++] = {to, placed_pt, us};
        }

        // Castling rook move
        if (move_is_castle(m)) {
            int r_from = 0, r_to = 0;
            if (to == 6) { r_from = 7; r_to = 5; }
            else if (to == 2) { r_from = 0; r_to = 3; }
            else if (to == 62) { r_from = 63; r_to = 61; }
            else if (to == 58) { r_from = 56; r_to = 59; }
            remove_piece(r_from);
            put_piece(r_to, ROOK, us);
            if (delta) {
                delta->removed[delta->num_removed++] = {r_from, ROOK, us};
                delta->added[delta->num_added++] = {r_to, ROOK, us};
            }
        }

        // Update castling, ep, clocks, side
        castle_rights &= T.castle_mask[from] & T.castle_mask[to];
        ep_sq = move_is_double_push(m) ? ((us == WHITE) ? (from + 8) : (from - 8)) : -1;
        halfmove_clock = (pt == PAWN || move_is_capture(m)) ? 0 : (halfmove_clock + 1);
        if (us == BLACK) ++fullmove_number;

        turn = them;
        hash ^= T.zobrist_side;
        hash ^= T.zobrist_castle[castle_rights];
        hash ^= T.zobrist_ep[ep_sq >= 0 ? file_of(ep_sq) : 8];
        if (hist_len < MAX_HASH_HISTORY) hash_history[hist_len] = hash;
        ++hist_len;

        if (delta) {
            delta->wk_sq = king_sq(WHITE);
            delta->bk_sq = king_sq(BLACK);
        }
    }

    void unmake_move(Move m, const Undo& u) {
        if (hist_len > 0) --hist_len;
        int them = turn;
        int us = opp_color(them);
        turn = us;
        if (us == BLACK) --fullmove_number;

        int from = move_from(m);
        int to = move_to(m);
        int pt = move_piece(m);

        // Undo castling rook
        if (move_is_castle(m)) {
            int r_from = 0, r_to = 0;
            if (to == 6) { r_from = 7; r_to = 5; }
            else if (to == 2) { r_from = 0; r_to = 3; }
            else if (to == 62) { r_from = 63; r_to = 61; }
            else if (to == 58) { r_from = 56; r_to = 59; }
            remove_piece(r_to);
            put_piece(r_from, ROOK, us);
        }

        // Remove placed piece (might be promoted) and restore origin piece
        remove_piece(to);
        put_piece(from, pt, us);

        // Restore captured piece
        if (move_is_ep(m)) {
            int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
            put_piece(cap_sq, PAWN, them);
        } else if (move_is_capture(m)) {
            put_piece(to, move_captured(m), them);
        }

        castle_rights = u.castle_rights;
        ep_sq = u.ep_sq;
        halfmove_clock = u.halfmove_clock;
        hash = u.hash;
    }

    void make_null_move(Undo& u) {
        const auto& T = tables();
        u.castle_rights = castle_rights;
        u.ep_sq = ep_sq;
        u.halfmove_clock = halfmove_clock;
        u.hash = hash;

        hash ^= T.zobrist_ep[ep_sq >= 0 ? file_of(ep_sq) : 8];
        ep_sq = -1;
        hash ^= T.zobrist_ep[8];
        turn = opp_color(turn);
        hash ^= T.zobrist_side;
        if (hist_len < MAX_HASH_HISTORY) hash_history[hist_len] = hash;
        ++hist_len;
    }

    void unmake_null_move(const Undo& u) {
        if (hist_len > 0) --hist_len;
        turn = opp_color(turn);
        castle_rights = u.castle_rights;
        ep_sq = u.ep_sq;
        halfmove_clock = u.halfmove_clock;
        hash = u.hash;
    }

    void generate_legal_moves(MoveList& out, bool tactical_only = false) {
        out.clear();
        MoveList pseudo;
        generate_pseudo_moves(pseudo, tactical_only);

        int us = turn;
        Undo u;
        for (int i = 0; i < pseudo.count; ++i) {
            Move m = pseudo.moves[i];
            make_move(m, u);
            if (!in_check(us)) out.push_back(m);
            unmake_move(m, u);
        }
    }

    void generate_quiet_legal_moves(MoveList& out) {
        out.clear();
        MoveList pseudo;
        generate_pseudo_moves(pseudo, false);

        int us = turn;
        Undo u;
        for (int i = 0; i < pseudo.count; ++i) {
            Move m = pseudo.moves[i];
            if (move_is_capture(m) || move_promo(m) != NO_PIECE) continue;
            make_move(m, u);
            if (!in_check(us)) out.push_back(m);
            unmake_move(m, u);
        }
    }

    bool is_legal_move(Move m) {
        int us = turn;
        Undo u;
        make_move(m, u);
        bool ok = !in_check(us);
        unmake_move(m, u);
        return ok;
    }

    bool is_pseudo_legal(Move m) const {
        if (m == MOVE_NONE) return false;
        int from = move_from(m);
        int to = move_to(m);
        int pt = move_piece(m);
        int us = turn;
        int them = opp_color(us);

        if (from == to || pt < PAWN || pt > KING) return false;
        if (!(occ[us] & (1ULL << from)) || piece_on[from] != pt) return false;

        if (move_is_ep(m)) {
            if (pt != PAWN || to != ep_sq || ep_sq < 0) return false;
            return (tables().pawn_attacks[us][from] & (1ULL << to)) != 0;
        }
        if (move_is_castle(m)) {
            if (pt != KING || in_check(us)) return false;
            int rank = (us == WHITE) ? 0 : 7;
            if (from != rank * 8 + 4) return false;
            if (to == rank * 8 + 6) {
                int right = (us == WHITE) ? 1 : 4;
                if (!(castle_rights & right)) return false;
                if (all_occ & ((1ULL << (rank * 8 + 5)) | (1ULL << (rank * 8 + 6)))) return false;
                return !is_square_attacked(rank * 8 + 5, them);
            } else if (to == rank * 8 + 2) {
                int right = (us == WHITE) ? 2 : 8;
                if (!(castle_rights & right)) return false;
                if (all_occ & ((1ULL << (rank * 8 + 1)) | (1ULL << (rank * 8 + 2)) | (1ULL << (rank * 8 + 3)))) return false;
                return !is_square_attacked(rank * 8 + 3, them);
            }
            return false;
        }

        if (occ[us] & (1ULL << to)) return false;
        bool is_cap = move_is_capture(m);
        int cap_pt = move_captured(m);
        if (is_cap) {
            if (!(occ[them] & (1ULL << to)) || piece_on[to] != cap_pt || cap_pt == KING) return false;
        } else {
            if ((all_occ & (1ULL << to)) || cap_pt != NO_PIECE) return false;
        }

        int promo = move_promo(m);
        if (pt != PAWN && promo != NO_PIECE) return false;

        const auto& T = tables();
        if (pt == PAWN) {
            int promo_rank = (us == WHITE) ? 7 : 0;
            if ((rank_of(to) == promo_rank) != (promo != NO_PIECE)) return false;
            if (promo != NO_PIECE && (promo < KNIGHT || promo > QUEEN)) return false;
            int push_dir = (us == WHITE) ? 8 : -8;
            if (is_cap) {
                return (T.pawn_attacks[us][from] & (1ULL << to)) != 0;
            }
            if (move_is_double_push(m)) {
                int start_rank = (us == WHITE) ? 1 : 6;
                int mid = from + push_dir;
                return rank_of(from) == start_rank && to == from + 2 * push_dir &&
                       !(all_occ & (1ULL << mid)) && !(all_occ & (1ULL << to));
            }
            return to == from + push_dir && !(all_occ & (1ULL << to));
        }

        if (pt == KNIGHT) return (T.knight_attacks[from] & (1ULL << to)) != 0;
        if (pt == KING) return (T.king_attacks[from] & (1ULL << to)) != 0;

        U64 att = 0;
        if (pt == BISHOP) att = bishop_attacks(from, all_occ);
        else if (pt == ROOK) att = rook_attacks(from, all_occ);
        else if (pt == QUEEN) att = bishop_attacks(from, all_occ) | rook_attacks(from, all_occ);
        return (att & (1ULL << to)) != 0;
    }

    void generate_legal_moves(std::vector<Move>& out, bool tactical_only = false) {
        MoveList ml;
        generate_legal_moves(ml, tactical_only);
        out.assign(ml.begin(), ml.end());
    }

    Move parse_uci_move(const std::string& uci) {
        std::vector<Move> moves;
        generate_legal_moves(moves);
        for (Move m : moves) {
            if (move_to_uci(m) == uci) return m;
        }
        return MOVE_NONE;
    }

    U64 perft(int depth) {
        if (depth == 0) return 1;
        std::vector<Move> moves;
        generate_legal_moves(moves);
        if (depth == 1) return moves.size();
        U64 nodes = 0;
        Undo u;
        for (Move m : moves) {
            make_move(m, u);
            nodes += perft(depth - 1);
            unmake_move(m, u);
        }
        return nodes;
    }

private:
    void add_pawn_move(MoveList& out, int from, int to, int cap, bool is_cap, bool is_ep,
                       bool is_double, int promo_rank) const {
        if (rank_of(to) == promo_rank) {
            for (int pr : {QUEEN, ROOK, BISHOP, KNIGHT}) {
                out.push_back(encode_move(from, to, PAWN, cap, pr, is_cap, is_ep, false, false));
            }
        } else {
            out.push_back(encode_move(from, to, PAWN, cap, NO_PIECE, is_cap, is_ep, false, is_double));
        }
    }

public:
    void generate_pseudo_moves(MoveList& out, bool tactical_only) const {
        const auto& T = tables();
        int us = turn;
        int them = opp_color(us);
        U64 our_occ = occ[us];
        U64 their_occ = occ[them];

        // Pawns
        U64 pawns = bb[us][PAWN];
        int push_dir = (us == WHITE) ? 8 : -8;
        int start_rank = (us == WHITE) ? 1 : 6;
        int promo_rank = (us == WHITE) ? 7 : 0;

        while (pawns) {
            int from = pop_lsb(pawns);
            int r = rank_of(from);
            int to1 = from + push_dir;
            if (to1 >= 0 && to1 < 64 && !(all_occ & (1ULL << to1))) {
                if (!tactical_only || rank_of(to1) == promo_rank) {
                    add_pawn_move(out, from, to1, NO_PIECE, false, false, false, promo_rank);
                }
                if (!tactical_only && r == start_rank) {
                    int to2 = from + 2 * push_dir;
                    if (!(all_occ & (1ULL << to2))) {
                        out.push_back(encode_move(from, to2, PAWN, NO_PIECE, NO_PIECE, false, false, false, true));
                    }
                }
            }
            U64 caps = T.pawn_attacks[us][from] & their_occ;
            while (caps) {
                int to = pop_lsb(caps);
                add_pawn_move(out, from, to, piece_on[to], true, false, false, promo_rank);
            }
            if (ep_sq >= 0 && (T.pawn_attacks[us][from] & (1ULL << ep_sq))) {
                out.push_back(encode_move(from, ep_sq, PAWN, PAWN, NO_PIECE, true, true, false, false));
            }
        }

        // Knights
        U64 knights = bb[us][KNIGHT];
        while (knights) {
            int from = pop_lsb(knights);
            U64 att = T.knight_attacks[from] & ~our_occ;
            if (tactical_only) att &= their_occ;
            while (att) {
                int to = pop_lsb(att);
                bool cap = (their_occ & (1ULL << to)) != 0;
                out.push_back(encode_move(from, to, KNIGHT, cap ? piece_on[to] : NO_PIECE, NO_PIECE, cap));
            }
        }

        // Bishops, Rooks, Queens
        for (int pt : {BISHOP, ROOK, QUEEN}) {
            U64 pieces = bb[us][pt];
            while (pieces) {
                int from = pop_lsb(pieces);
                U64 att = 0;
                if (pt == BISHOP) att = bishop_attacks(from, all_occ);
                else if (pt == ROOK) att = rook_attacks(from, all_occ);
                else att = bishop_attacks(from, all_occ) | rook_attacks(from, all_occ);
                att &= ~our_occ;
                if (tactical_only) att &= their_occ;
                while (att) {
                    int to = pop_lsb(att);
                    bool cap = (their_occ & (1ULL << to)) != 0;
                    out.push_back(encode_move(from, to, pt, cap ? piece_on[to] : NO_PIECE, NO_PIECE, cap));
                }
            }
        }

        // King
        int ksq = king_sq(us);
        U64 katt = T.king_attacks[ksq] & ~our_occ;
        if (tactical_only) katt &= their_occ;
        while (katt) {
            int to = pop_lsb(katt);
            bool cap = (their_occ & (1ULL << to)) != 0;
            out.push_back(encode_move(ksq, to, KING, cap ? piece_on[to] : NO_PIECE, NO_PIECE, cap));
        }

        // Castling
        if (!tactical_only && !in_check(us)) {
            if (us == WHITE) {
                if ((castle_rights & CASTLE_WK) && !(all_occ & ((1ULL << 5) | (1ULL << 6)))
                    && !is_square_attacked(5, BLACK) && !is_square_attacked(6, BLACK)) {
                    out.push_back(encode_move(4, 6, KING, NO_PIECE, NO_PIECE, false, false, true));
                }
                if ((castle_rights & CASTLE_WQ) && !(all_occ & ((1ULL << 1) | (1ULL << 2) | (1ULL << 3)))
                    && !is_square_attacked(3, BLACK) && !is_square_attacked(2, BLACK)) {
                    out.push_back(encode_move(4, 2, KING, NO_PIECE, NO_PIECE, false, false, true));
                }
            } else {
                if ((castle_rights & CASTLE_BK) && !(all_occ & ((1ULL << 61) | (1ULL << 62)))
                    && !is_square_attacked(61, WHITE) && !is_square_attacked(62, WHITE)) {
                    out.push_back(encode_move(60, 62, KING, NO_PIECE, NO_PIECE, false, false, true));
                }
                if ((castle_rights & CASTLE_BQ) && !(all_occ & ((1ULL << 57) | (1ULL << 58) | (1ULL << 59)))
                    && !is_square_attacked(59, WHITE) && !is_square_attacked(58, WHITE)) {
                    out.push_back(encode_move(60, 58, KING, NO_PIECE, NO_PIECE, false, false, true));
                }
            }
        }
    }
public:
    inline U64 attackers_to(int sq, U64 occupied) const {
        const auto& T = tables();
        U64 att = 0;
        att |= T.pawn_attacks[BLACK][sq] & bb[WHITE][PAWN];
        att |= T.pawn_attacks[WHITE][sq] & bb[BLACK][PAWN];
        att |= T.knight_attacks[sq] & (bb[WHITE][KNIGHT] | bb[BLACK][KNIGHT]);
        att |= T.king_attacks[sq] & (bb[WHITE][KING] | bb[BLACK][KING]);
        att |= bishop_attacks(sq, occupied) & (bb[WHITE][BISHOP] | bb[BLACK][BISHOP] | bb[WHITE][QUEEN] | bb[BLACK][QUEEN]);
        att |= rook_attacks(sq, occupied) & (bb[WHITE][ROOK] | bb[BLACK][ROOK] | bb[WHITE][QUEEN] | bb[BLACK][QUEEN]);
        return att;
    }

    inline bool see_ge(Move m, int threshold = 0) const {
        static constexpr int SEE_VAL[6] = {100, 320, 330, 500, 900, 20000};
        auto sval = [](int pt) -> int { return (pt >= 0 && pt < 6) ? SEE_VAL[pt] : 0; };

        if (move_is_castle(m)) return 0 >= threshold;

        int from = move_from(m);
        int to = move_to(m);
        int cap = move_captured(m);
        int promo = move_promo(m);

        int swap = sval(cap) - threshold;
        if (promo != NO_PIECE) swap += sval(promo) - SEE_VAL[PAWN];
        if (swap < 0) return false;

        int next_victim = (promo != NO_PIECE) ? promo : move_piece(m);
        swap = sval(next_victim) - swap;
        if (swap <= 0) return true;

        U64 occupied = all_occ ^ (1ULL << from) ^ (1ULL << to);
        if (move_is_ep(m)) {
            int ep_cap_sq = (turn == WHITE) ? (to - 8) : (to + 8);
            occupied ^= (1ULL << ep_cap_sq);
        }

        U64 bishops = bb[WHITE][BISHOP] | bb[BLACK][BISHOP] | bb[WHITE][QUEEN] | bb[BLACK][QUEEN];
        U64 rooks   = bb[WHITE][ROOK]   | bb[BLACK][ROOK]   | bb[WHITE][QUEEN] | bb[BLACK][QUEEN];
        U64 attackers = attackers_to(to, occupied) & occupied;

        int stm = opp_color(turn);
        int res = 1;

        while (true) {
            U64 stm_att = attackers & occ[stm];
            if (!stm_att) break;

            int pt = PAWN;
            U64 subset = 0;
            for (; pt <= KING; ++pt) {
                subset = stm_att & bb[stm][pt];
                if (subset) break;
            }
            if (!subset) break;

            if (pt == KING) {
                if (attackers & occ[opp_color(stm)]) break;
                res ^= 1;
                break;
            }

            U64 lsb_bit = subset & (~subset + 1);
            occupied ^= lsb_bit;

            if (pt == PAWN || pt == BISHOP || pt == QUEEN) {
                attackers |= bishop_attacks(to, occupied) & bishops;
            }
            if (pt == ROOK || pt == QUEEN) {
                attackers |= rook_attacks(to, occupied) & rooks;
            }
            attackers &= occupied;

            res ^= 1;
            swap = SEE_VAL[pt] - swap;
            if (swap < res) break;

            stm = opp_color(stm);
        }
        return res != 0;
    }
};

} // namespace me1
