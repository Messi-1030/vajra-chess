#pragma once

#include "board.h"
#include "types.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace me1 {
namespace endgame {

// ---------------------------------------------------------------------------
// Mathematically 100% Exact KPK (King + Pawn vs King) Retrograde Bitbase
// Canonical state: White pawn on files a..d (0..3), ranks 2..7 (1..6) => 24 pawn squares
// Total states: 2 * 24 * 64 * 64 = 196,608 states (~192 KB, built in ~10ms at startup)
// ---------------------------------------------------------------------------
class KPKBitbase {
public:
    static constexpr uint8_t INVALID = 0;
    static constexpr uint8_t UNKNOWN = 1;
    static constexpr uint8_t DRAW    = 2;
    static constexpr uint8_t WIN     = 4;

    static constexpr int TOTAL_STATES = 2 * 24 * 64 * 64;
    uint8_t table[TOTAL_STATES]{};

    static inline int index(int us, int wksq, int bksq, int psq) {
        int pf = file_of(psq);       // 0..3
        int pr = rank_of(psq) - 1;   // 0..5
        int pidx = pr * 4 + pf;      // 0..23
        return (((us * 24 + pidx) * 64 + wksq) * 64 + bksq);
    }

    static inline int sq_dist(int s1, int s2) {
        return std::max(std::abs(file_of(s1) - file_of(s2)), std::abs(rank_of(s1) - rank_of(s2)));
    }

    static inline U64 pawn_attacks_w(int psq) {
        int f = file_of(psq), r = rank_of(psq);
        U64 a = 0;
        if (r + 1 < 8) {
            if (f > 0) a |= 1ULL << make_sq(f - 1, r + 1);
            if (f < 7) a |= 1ULL << make_sq(f + 1, r + 1);
        }
        return a;
    }

    KPKBitbase() {
        const Tables& T = tables();

        // Step 1: Initialize immediate terminal states
        for (int us = 0; us < 2; ++us) {
            for (int pr = 1; pr <= 6; ++pr) {
                for (int pf = 0; pf <= 3; ++pf) {
                    int psq = make_sq(pf, pr);
                    U64 patt = pawn_attacks_w(psq);
                    for (int wk = 0; wk < 64; ++wk) {
                        for (int bk = 0; bk < 64; ++bk) {
                            int idx = index(us, wk, bk, psq);
                            // Overlapping pieces or adjacent kings => illegal
                            if (wk == bk || wk == psq || bk == psq || sq_dist(wk, bk) <= 1) {
                                table[idx] = INVALID;
                                continue;
                            }
                            // White to move with Black king in check from pawn => illegal
                            if (us == WHITE && (patt & (1ULL << bk))) {
                                table[idx] = INVALID;
                                continue;
                            }

                            if (us == WHITE) {
                                // Immediate winning promotion on rank 7 (pr == 6)
                                int promo_sq = psq + 8;
                                if (pr == 6 && wk != promo_sq && bk != promo_sq
                                    && (sq_dist(bk, promo_sq) > 1 || sq_dist(wk, promo_sq) == 1)) {
                                    table[idx] = WIN;
                                } else {
                                    table[idx] = UNKNOWN;
                                }
                            } else {
                                // Black to move: can Black capture the undefended pawn?
                                if (sq_dist(bk, psq) == 1 && sq_dist(wk, psq) > 1) {
                                    table[idx] = DRAW;
                                } else {
                                    // Check if Black is stalemated (no legal king move)
                                    U64 bmoves = T.king_attacks[bk] & ~T.king_attacks[wk] & ~patt;
                                    if (bmoves == 0) {
                                        table[idx] = DRAW; // Stalemate (cannot be checkmate with only K+P)
                                    } else {
                                        table[idx] = UNKNOWN;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Step 2: Retrograde fixed-point propagation
        bool changed = true;
        while (changed) {
            changed = false;
            for (int us = 0; us < 2; ++us) {
                for (int pr = 1; pr <= 6; ++pr) {
                    for (int pf = 0; pf <= 3; ++pf) {
                        int psq = make_sq(pf, pr);
                        U64 patt = pawn_attacks_w(psq);
                        for (int wk = 0; wk < 64; ++wk) {
                            for (int bk = 0; bk < 64; ++bk) {
                                int idx = index(us, wk, bk, psq);
                                if (table[idx] != UNKNOWN) continue;

                                if (us == WHITE) {
                                    uint8_t res = INVALID;
                                    // Try White king moves
                                    U64 km = T.king_attacks[wk] & ~T.king_attacks[bk] & ~(1ULL << psq);
                                    while (km) {
                                        int nwk = pop_lsb(km);
                                        res |= table[index(BLACK, nwk, bk, psq)];
                                        if (res & WIN) break;
                                    }
                                    // Try pawn single push (and double push from rank 2)
                                    if (!(res & WIN) && pr < 6) {
                                        int p1 = psq + 8;
                                        if (p1 != wk && p1 != bk) {
                                            res |= table[index(BLACK, wk, bk, p1)];
                                            if (!(res & WIN) && pr == 1) {
                                                int p2 = psq + 16;
                                                if (p2 != wk && p2 != bk) {
                                                    res |= table[index(BLACK, wk, bk, p2)];
                                                }
                                            }
                                        }
                                    }
                                    if (res & WIN) {
                                        table[idx] = WIN;
                                        changed = true;
                                    } else if (!(res & UNKNOWN)) {
                                        table[idx] = DRAW;
                                        changed = true;
                                    }
                                } else {
                                    uint8_t res = INVALID;
                                    U64 km = T.king_attacks[bk] & ~T.king_attacks[wk] & ~patt;
                                    while (km) {
                                        int nbk = pop_lsb(km);
                                        if (nbk == psq) {
                                            res |= DRAW;
                                            break;
                                        }
                                        res |= table[index(WHITE, wk, nbk, psq)];
                                        if (res & DRAW) break;
                                    }
                                    if (res & DRAW) {
                                        table[idx] = DRAW;
                                        changed = true;
                                    } else if (!(res & UNKNOWN)) {
                                        table[idx] = WIN;
                                        changed = true;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Any remaining UNKNOWN cycles are draws
        for (int i = 0; i < TOTAL_STATES; ++i) {
            if (table[i] == UNKNOWN) table[i] = DRAW;
        }
    }

    // Returns true if strong side (with the pawn) wins, false if draw.
    inline bool probe(int strong_side, int stm, int strong_ksq, int weak_ksq, int psq) const {
        int wk = strong_ksq;
        int bk = weak_ksq;
        int p = psq;
        int us = (stm == strong_side) ? WHITE : BLACK;

        // Flip vertically if Black has the pawn
        if (strong_side == BLACK) {
            wk ^= 56;
            bk ^= 56;
            p ^= 56;
        }
        // Flip horizontally if pawn is on files e..h (4..7)
        if (file_of(p) >= 4) {
            wk ^= 7;
            bk ^= 7;
            p ^= 7;
        }
        return table[index(us, wk, bk, p)] == WIN;
    }
};

inline const KPKBitbase& kpk_bitbase() {
    static const KPKBitbase bb;
    return bb;
}

inline int center_manhattan(int sq) {
    int f = file_of(sq), r = rank_of(sq);
    int fd = std::max(3 - f, f - 4);
    int rd = std::max(3 - r, r - 4);
    return fd + rd;
}

inline int manhattan_dist(int s1, int s2) {
    return std::abs(file_of(s1) - file_of(s2)) + std::abs(rank_of(s1) - rank_of(s2));
}

inline bool is_light_sq(int sq) {
    return ((file_of(sq) + rank_of(sq)) & 1) != 0;
}

// Returns true if an exact endgame evaluation applies, setting out_cp (from STM perspective).
inline bool evaluate_exact(const Board& b, int& out_cp) {
    int total_pieces = popcount(b.all_occ);
    if (total_pieces > 5) return false;

    int wp = popcount(b.bb[WHITE][PAWN]);
    int bp = popcount(b.bb[BLACK][PAWN]);
    int wn = popcount(b.bb[WHITE][KNIGHT]);
    int bn = popcount(b.bb[BLACK][KNIGHT]);
    int wb = popcount(b.bb[WHITE][BISHOP]);
    int bb_cnt = popcount(b.bb[BLACK][BISHOP]);
    int wr = popcount(b.bb[WHITE][ROOK]);
    int br = popcount(b.bb[BLACK][ROOK]);
    int wq = popcount(b.bb[WHITE][QUEEN]);
    int bq = popcount(b.bb[BLACK][QUEEN]);

    int w_nonking = wp + wn + wb + wr + wq;
    int b_nonking = bp + bn + bb_cnt + br + bq;

    // 1. KvK, KNvK, KBvK, KNNvK -> exact insufficient material draw
    if (wp == 0 && bp == 0 && wr == 0 && br == 0 && wq == 0 && bq == 0) {
        if ((w_nonking <= 1 && b_nonking == 0) || (b_nonking <= 1 && w_nonking == 0)) {
            out_cp = 0;
            return true;
        }
        if ((wn == 2 && wb == 0 && b_nonking == 0) || (bn == 2 && bb_cnt == 0 && w_nonking == 0)) {
            out_cp = 0;
            return true;
        }
        // KBvKB with same-colored bishops -> dead draw
        if (wb == 1 && bb_cnt == 1 && wn == 0 && bn == 0) {
            if (is_light_sq(lsb(b.bb[WHITE][BISHOP])) == is_light_sq(lsb(b.bb[BLACK][BISHOP]))) {
                out_cp = 0;
                return true;
            }
        }
    }

    int wk = lsb(b.bb[WHITE][KING]);
    int bk = lsb(b.bb[BLACK][KING]);

    // 2. Exact KPK Bitbase (3-piece K+P vs K)
    if (total_pieces == 3 && (wp == 1 || bp == 1)) {
        int strong = (wp == 1) ? WHITE : BLACK;
        int sk = (strong == WHITE) ? wk : bk;
        int lk = (strong == WHITE) ? bk : wk;
        int psq = lsb(b.bb[strong][PAWN]);
        bool wins = kpk_bitbase().probe(strong, b.turn, sk, lk, psq);
        if (!wins) {
            out_cp = 0;
            return true;
        }
        int rel_rank = (strong == WHITE) ? rank_of(psq) : (7 - rank_of(psq));
        int score = 500 + rel_rank * 60 + (14 - manhattan_dist(sk, psq)) * 8 + (14 - manhattan_dist(sk, lk)) * 4;
        out_cp = (b.turn == strong) ? score : -score;
        return true;
    }

    // 3. Wrong-colored Bishop + Rook Pawn (KBPvK) fortress draw
    if (b_nonking == 0 && wb == 1 && wp >= 1 && wn == 0 && wr == 0 && wq == 0) {
        U64 pawns = b.bb[WHITE][PAWN];
        bool all_a = (pawns & ~0x0101010101010101ULL) == 0;
        bool all_h = (pawns & ~0x8080808080808080ULL) == 0;
        if (all_a || all_h) {
            int promo_sq = all_a ? 56 : 63; // a8 or h8
            int bsq = lsb(b.bb[WHITE][BISHOP]);
            if (is_light_sq(bsq) != is_light_sq(promo_sq) && KPKBitbase::sq_dist(bk, promo_sq) <= 1) {
                out_cp = 0;
                return true;
            }
        }
    } else if (w_nonking == 0 && bb_cnt == 1 && bp >= 1 && bn == 0 && br == 0 && bq == 0) {
        U64 pawns = b.bb[BLACK][PAWN];
        bool all_a = (pawns & ~0x0101010101010101ULL) == 0;
        bool all_h = (pawns & ~0x8080808080808080ULL) == 0;
        if (all_a || all_h) {
            int promo_sq = all_a ? 0 : 7; // a1 or h1
            int bsq = lsb(b.bb[BLACK][BISHOP]);
            if (is_light_sq(bsq) != is_light_sq(promo_sq) && KPKBitbase::sq_dist(wk, promo_sq) <= 1) {
                out_cp = 0;
                return true;
            }
        }
    }

    // 4. Exact Mop-Up for KQvK, KRvK, KBBvK, KBNvK (lone defending king)
    if (b_nonking == 0 || w_nonking == 0) {
        int strong = (b_nonking == 0) ? WHITE : BLACK;
        int sk = (strong == WHITE) ? wk : bk;
        int lk = (strong == WHITE) ? bk : wk;
        int sq_q = (strong == WHITE) ? wq : bq;
        int sq_r = (strong == WHITE) ? wr : br;
        int sq_b = (strong == WHITE) ? wb : bb_cnt;
        int sq_n = (strong == WHITE) ? wn : bn;
        int sq_p = (strong == WHITE) ? wp : bp;

        if (sq_p == 0) {
            // KBNvK: drive lone king to the corner matching the bishop's color!
            if (sq_b == 1 && sq_n == 1 && sq_r == 0 && sq_q == 0) {
                int bsq = lsb(b.bb[strong][BISHOP]);
                bool light = is_light_sq(bsq);
                // Light corners: a8 (56), h1 (7). Dark corners: a1 (0), h8 (63).
                int c1 = light ? 56 : 0;
                int c2 = light ? 7 : 63;
                int corner_dist = std::min(manhattan_dist(lk, c1), manhattan_dist(lk, c2));
                int score = 600 + (14 - corner_dist) * 35 + (14 - manhattan_dist(sk, lk)) * 12;
                out_cp = (b.turn == strong) ? score : -score;
                return true;
            }
            // KQvK, KRvK, KBBvK, etc.
            if (sq_q >= 1 || sq_r >= 1 || sq_b >= 2) {
                int mat = sq_q * 900 + sq_r * 500 + sq_b * 330 + sq_n * 320;
                int score = mat + center_manhattan(lk) * 20 + (14 - manhattan_dist(sk, lk)) * 10;
                out_cp = (b.turn == strong) ? score : -score;
                return true;
            }
        }
    }

    return false;
}


// ---------------------------------------------------------------------------
// Phase 5: Fast Bitboard Passed-Pawn Primitives & Rule-of-the-Square Detector
// ---------------------------------------------------------------------------
struct PassedMasks {
    U64 passed_span[2][64]{};
    U64 forward_span[2][64]{};

    PassedMasks() {
        for (int sq = 0; sq < 64; ++sq) {
            int f = file_of(sq);
            int r = rank_of(sq);
            U64 wf = 0, bf = 0;
            for (int rr = r + 1; rr < 8; ++rr) wf |= (1ULL << make_sq(f, rr));
            for (int rr = r - 1; rr >= 0; --rr) bf |= (1ULL << make_sq(f, rr));
            forward_span[WHITE][sq] = wf;
            forward_span[BLACK][sq] = bf;

            U64 wp = wf, bp = bf;
            if (f > 0) {
                for (int rr = r + 1; rr < 8; ++rr) wp |= (1ULL << make_sq(f - 1, rr));
                for (int rr = r - 1; rr >= 0; --rr) bp |= (1ULL << make_sq(f - 1, rr));
            }
            if (f < 7) {
                for (int rr = r + 1; rr < 8; ++rr) wp |= (1ULL << make_sq(f + 1, rr));
                for (int rr = r - 1; rr >= 0; --rr) bp |= (1ULL << make_sq(f + 1, rr));
            }
            passed_span[WHITE][sq] = wp;
            passed_span[BLACK][sq] = bp;
        }
    }
};

inline const PassedMasks& passed_masks() {
    static const PassedMasks pm;
    return pm;
}

inline bool is_passed_pawn(const Board& b, int color, int sq) {
    return (b.bb[opp_color(color)][PAWN] & passed_masks().passed_span[color][sq]) == 0ULL;
}

inline U64 advanced_passers_bb(const Board& b, int color) {
    static constexpr U64 RANK_67[2] = {
        0x00FFFF0000000000ULL, // White ranks 6-7 (indices 5, 6)
        0x0000000000FFFF00ULL  // Black ranks 3-2 (indices 2, 1)
    };
    U64 cand = b.bb[color][PAWN] & RANK_67[color];
    if (!cand) return 0ULL;
    const U64 opp_pawns = b.bb[opp_color(color)][PAWN];
    const auto& pm = passed_masks();
    U64 out = 0ULL;
    while (cand) {
        int sq = pop_lsb(cand);
        if ((opp_pawns & pm.passed_span[color][sq]) == 0ULL) {
            out |= (1ULL << sq);
        }
    }
    return out;
}

inline U64 advanced_passer_stop_squares(const Board& b, int color) {
    U64 adv = advanced_passers_bb(b, color);
    if (!adv) return 0ULL;
    const auto& pm = passed_masks();
    U64 out = adv;
    while (adv) {
        int sq = pop_lsb(adv);
        out |= pm.forward_span[color][sq];
    }
    return out;
}

// Drawish endgame scaling + Pure K+P Rule-of-the-Square unstoppable passer adjustment

inline int scale_nnue(const Board& b, int cp) {
    if (cp == 0) return 0;
    // Fast-path: none of the 6 endgame scaling rules can trigger when both sides have queens + pawns and >12 pieces
    if (b.bb[WHITE][QUEEN] && b.bb[BLACK][QUEEN] && b.bb[WHITE][PAWN] && b.bb[BLACK][PAWN] && popcount(b.all_occ) > 12) {
        return cp;
    }

    int wq = popcount(b.bb[WHITE][QUEEN]), bq = popcount(b.bb[BLACK][QUEEN]);
    int wr = popcount(b.bb[WHITE][ROOK]),  br = popcount(b.bb[BLACK][ROOK]);
    int wb = popcount(b.bb[WHITE][BISHOP]), bb_c = popcount(b.bb[BLACK][BISHOP]);
    int wn = popcount(b.bb[WHITE][KNIGHT]), bn = popcount(b.bb[BLACK][KNIGHT]);
    int wp = popcount(b.bb[WHITE][PAWN]),   bp = popcount(b.bb[BLACK][PAWN]);

    // 1. Opposite-colored bishops (pure OCB or OCB + 1 pair of rooks)
    if (wq == 0 && bq == 0 && wn == 0 && bn == 0 && wb == 1 && bb_c == 1) {
        if (is_light_sq(lsb(b.bb[WHITE][BISHOP])) != is_light_sq(lsb(b.bb[BLACK][BISHOP]))) {
            int pdiff = std::abs(wp - bp);
            if (wr == 0 && br == 0 && pdiff <= 2) {
                return (cp * 52) / 100;
            }
            if (wr == 1 && br == 1 && pdiff <= 1) {
                return (cp * 78) / 100;
            }
        }
    }

    // 2. Strong side has 0 pawns and only a minor/exchange advantage (drawish fortresses like KRNvKR, KRBvKR, KBNvKB)
    int strong = (cp > 0) ? b.turn : opp_color(b.turn);
    int weak = opp_color(strong);
    int sp = (strong == WHITE) ? wp : bp;
    if (sp == 0) {
        int s_mat = popcount(b.bb[strong][QUEEN]) * 9 + popcount(b.bb[strong][ROOK]) * 5
                  + popcount(b.bb[strong][BISHOP]) * 3 + popcount(b.bb[strong][KNIGHT]) * 3;
        int w_mat = popcount(b.bb[weak][QUEEN]) * 9 + popcount(b.bb[weak][ROOK]) * 5
                  + popcount(b.bb[weak][BISHOP]) * 3 + popcount(b.bb[weak][KNIGHT]) * 3;
        if (s_mat - w_mat <= 3 && w_mat >= 3) {
            return (cp * 40) / 100;
        }
    }

    // 3. Pure King + Pawn Endgame: Rule of the Square unstoppable passer race
    if (wq == 0 && bq == 0 && wr == 0 && br == 0 && wb == 0 && bb_c == 0 && wn == 0 && bn == 0 && (wp > 0 || bp > 0)) {
        const auto& pm = passed_masks();
        int wk = lsb(b.bb[WHITE][KING]);
        int bk = lsb(b.bb[BLACK][KING]);
        int best_steps[2] = {99, 99};

        for (int c = 0; c < 2; ++c) {
            U64 pawns = b.bb[c][PAWN];
            U64 opp_p = b.bb[opp_color(c)][PAWN];
            int opp_k = (c == WHITE) ? bk : wk;
            int tempo = (b.turn == opp_color(c)) ? 1 : 0;
            while (pawns) {
                int sq = pop_lsb(pawns);
                if ((opp_p & pm.passed_span[c][sq]) != 0ULL) continue;
                if ((b.all_occ & pm.forward_span[c][sq]) != 0ULL) continue;
                int f = file_of(sq);
                int r = rank_of(sq);
                int promo_sq = (c == WHITE) ? make_sq(f, 7) : make_sq(f, 0);
                int steps = (c == WHITE) ? (7 - r) : r;
                if ((c == WHITE && r == 1) || (c == BLACK && r == 6)) --steps;
                int king_dist = KPKBitbase::sq_dist(opp_k, promo_sq) - tempo;
                if (steps < king_dist) {
                    if (steps < best_steps[c]) best_steps[c] = steps;
                }
            }
        }
        int w_eff = best_steps[WHITE] + (b.turn == BLACK ? 1 : 0);
        int b_eff = best_steps[BLACK] + (b.turn == WHITE ? 1 : 0);
        if (best_steps[WHITE] < 99 && (best_steps[BLACK] == 99 || w_eff < b_eff)) {
            int bonus = 420 + (6 - std::min(6, best_steps[WHITE])) * 30;
            int stm_bonus = (b.turn == WHITE) ? bonus : -bonus;
            cp = std::max(-20000, std::min(20000, cp + stm_bonus));
        } else if (best_steps[BLACK] < 99 && (best_steps[WHITE] == 99 || b_eff < w_eff)) {
            int bonus = 420 + (6 - std::min(6, best_steps[BLACK])) * 30;
            int stm_bonus = (b.turn == BLACK) ? bonus : -bonus;
            cp = std::max(-20000, std::min(20000, cp + stm_bonus));
        }
    }

    // 4. Queenless Endgame Passed-Pawn, Connected/Protected Passer & Rook-Behind-Passer Refinement (Phase 5D)
    if (wq == 0 && bq == 0 && (wp > 0 || bp > 0)) {
        const auto& pm = passed_masks();
        int wk = lsb(b.bb[WHITE][KING]);
        int bk = lsb(b.bb[BLACK][KING]);
        int passer_bonus_w = 0;

        for (int c = 0; c < 2; ++c) {
            U64 pawns = b.bb[c][PAWN];
            U64 own_p = pawns;
            U64 opp_p = b.bb[opp_color(c)][PAWN];
            U64 own_r = b.bb[c][ROOK];
            U64 opp_r = b.bb[opp_color(c)][ROOK];
            int own_k = (c == WHITE) ? wk : bk;
            int opp_k = (c == WHITE) ? bk : wk;
            int sign = (c == WHITE) ? 1 : -1;

            int adv_passer_cnt = 0;
            int passer_files_mask = 0;
            int total_p_eg = popcount(b.all_occ);
            while (pawns) {
                int sq = pop_lsb(pawns);
                if ((opp_p & pm.passed_span[c][sq]) != 0ULL) continue;
                int f = file_of(sq);
                int r = rank_of(sq);
                int rel_r_pre = (c == WHITE) ? r : (7 - r);
                passer_files_mask |= (1 << f);
                if (rel_r_pre >= 4) ++adv_passer_cnt;
                int rel_r = (c == WHITE) ? r : (7 - r); // 1..6
                if (rel_r < 3) continue; // 4th, 5th, 6th, 7th rank passers
                int stop_sq = (c == WHITE) ? (sq + 8) : (sq - 8);
                bool blocked = ((b.all_occ & (1ULL << stop_sq)) != 0ULL);
                int b_val = 0;
                if (rel_r == 3) b_val = blocked ? 3 : 8;
                else if (rel_r == 4) b_val = blocked ? 7 : 18;
                else if (rel_r == 5) b_val = blocked ? 16 : 38;
                else if (rel_r == 6) b_val = blocked ? 30 : 72;

                // Protected / Connected passed pawn (friendly pawn on adjacent file at same rank or 1 rank behind)
                U64 phalanx_mask = 0ULL;
                U64 support_mask = 0ULL;
                if (f > 0) {
                    phalanx_mask |= (1ULL << make_sq(f - 1, r));
                    int sr = (c == WHITE) ? (r - 1) : (r + 1);
                    if (sr >= 0 && sr < 8) support_mask |= (1ULL << make_sq(f - 1, sr));
                }
                if (f < 7) {
                    phalanx_mask |= (1ULL << make_sq(f + 1, r));
                    int sr = (c == WHITE) ? (r - 1) : (r + 1);
                    if (sr >= 0 && sr < 8) support_mask |= (1ULL << make_sq(f + 1, sr));
                }
                if (own_p & support_mask) b_val += (rel_r - 2) * 8;
                else if (own_p & phalanx_mask) b_val += (rel_r - 2) * 6;

                // King proximity to stop square for 5th/6th/7th-rank passers
                if (rel_r >= 4) {
                    int kd_opp = KPKBitbase::sq_dist(opp_k, stop_sq);
                    int kd_own = KPKBitbase::sq_dist(own_k, stop_sq);
                    int scale_k = (rel_r >= 5) ? 5 : 3;
                    b_val += std::max(-20, std::min(28, (kd_opp - kd_own) * scale_k));
                }

                // Phase 7: Clear unobstructed forward runway bonus (no pieces anywhere ahead on promotion file)
                if (!blocked && rel_r >= 4 && (b.all_occ & pm.forward_span[c][sq]) == 0ULL) {
                    b_val += (rel_r == 6) ? 28 : ((rel_r == 5) ? 16 : 8);
                }

                // Rook behind passed pawn on the same file
                U64 behind = pm.forward_span[opp_color(c)][sq];
                if (own_r & behind) b_val += (rel_r >= 5) ? 18 : 12;
                if (opp_r & behind) b_val -= (rel_r >= 5) ? 18 : 12;

                // Phase 8: Outside passed pawn bonus in low-piece queenless endgames
                if (total_p_eg <= 10 && rel_r >= 3 && opp_p != 0ULL) {
                    int min_opp_dist = 8;
                    U64 op_tmp = opp_p;
                    while (op_tmp) {
                        int osq = pop_lsb(op_tmp);
                        int df = std::abs(f - file_of(osq));
                        if (df < min_opp_dist) min_opp_dist = df;
                    }
                    if (min_opp_dist >= 3) {
                        b_val += (rel_r >= 5) ? 24 : 14;
                    }
                }

                passer_bonus_w += sign * b_val;
            }
            // Phase 8: Dual / Connected advanced passed-pawn synergy
            if (adv_passer_cnt >= 2) {
                bool connected = ((passer_files_mask & (passer_files_mask << 1)) != 0);
                passer_bonus_w += sign * (connected ? 38 : 22);
            }
        }
        // Phase 7: Rook on the 7th Rank in queenless endgames (enemy king on 8th or enemy pawns on 7th)
        constexpr U64 RANK_7_W = 0x00FF000000000000ULL;
        constexpr U64 RANK_8_W = 0xFF00000000000000ULL;
        constexpr U64 RANK_2_B = 0x000000000000FF00ULL;
        constexpr U64 RANK_1_B = 0x00000000000000FFULL;
        if ((b.bb[WHITE][ROOK] & RANK_7_W) && ((b.bb[BLACK][KING] & RANK_8_W) || (b.bb[BLACK][PAWN] & RANK_7_W))) {
            passer_bonus_w += 15;
        }
        if ((b.bb[BLACK][ROOK] & RANK_2_B) && ((b.bb[WHITE][KING] & RANK_1_B) || (b.bb[WHITE][PAWN] & RANK_2_B))) {
            passer_bonus_w -= 15;
        }

        int stm_adj = (b.turn == WHITE) ? passer_bonus_w : -passer_bonus_w;
        cp = std::max(-20000, std::min(20000, cp + stm_adj));
    }

    // 5. Phase 6: Queen-Endgame 6th/7th-Rank Passed-Pawn Awareness (when both sides have queens, <=12 pieces)
    if (wq == 1 && bq == 1 && (wp > 0 || bp > 0) && popcount(b.all_occ) <= 12) {
        const auto& pm = passed_masks();
        int q_passer_w = 0;
        for (int c = 0; c < 2; ++c) {
            U64 pawns = b.bb[c][PAWN];
            U64 opp_p = b.bb[opp_color(c)][PAWN];
            int sign = (c == WHITE) ? 1 : -1;
            while (pawns) {
                int sq = pop_lsb(pawns);
                if ((opp_p & pm.passed_span[c][sq]) != 0ULL) continue;
                int r = rank_of(sq);
                int rel_r = (c == WHITE) ? r : (7 - r);
                if (rel_r < 5) continue;
                int stop_sq = (c == WHITE) ? (sq + 8) : (sq - 8);
                bool blocked = ((b.all_occ & (1ULL << stop_sq)) != 0ULL);
                int val = (rel_r == 6) ? (blocked ? 18 : 42) : (blocked ? 8 : 20);
                q_passer_w += sign * val;
            }
        }
        int stm_adj = (b.turn == WHITE) ? q_passer_w : -q_passer_w;
        cp = std::max(-20000, std::min(20000, cp + stm_adj));
    }

    // 6. Phase 8: Pure Rook-Endgame Drawishness Scaling (only when no 6th/7th passer AND no unobstructed 5th-rank passer)
    if (wq == 0 && bq == 0 && wn == 0 && bn == 0 && wb == 0 && bb_c == 0 && wr == 1 && br == 1) {
        if (std::abs(wp - bp) <= 1 && advanced_passers_bb(b, WHITE) == 0ULL && advanced_passers_bb(b, BLACK) == 0ULL) {
            bool has_5th_clear = false;
            const auto& pm = passed_masks();
            for (int c = 0; c < 2 && !has_5th_clear; ++c) {
                U64 r5 = b.bb[c][PAWN] & ((c == WHITE) ? 0x000000FF00000000ULL : 0x00000000FF000000ULL);
                while (r5) {
                    int sq = pop_lsb(r5);
                    if ((b.bb[opp_color(c)][PAWN] & pm.passed_span[c][sq]) == 0ULL
                        && (b.all_occ & pm.forward_span[c][sq]) == 0ULL) {
                        has_5th_clear = true;
                        break;
                    }
                }
            }
            if (!has_5th_clear) {
                cp = (cp * 84) / 100;
            }
        }
    }

    return cp;
}

} // namespace endgame
} // namespace me1
