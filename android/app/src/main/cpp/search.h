#pragma once

#include "board.h"
#include "nnue.h"
#include "endgame.h"
#include "syzygy.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace me1 {

constexpr int INF_SCORE = 30000;
constexpr int MATE_SCORE = 29000;
constexpr int MAX_PLY = 128;

constexpr uint8_t TT_NONE = 0;
constexpr uint8_t TT_EXACT = 1;
constexpr uint8_t TT_LOWER = 2;
constexpr uint8_t TT_UPPER = 3;

constexpr int CORR_HIST_SIZE = 16384;
constexpr int CORR_HIST_MASK = CORR_HIST_SIZE - 1;
constexpr int CORR_GRAIN = 256;

// Lockless XOR-verified TT entry (16 bytes) safe for multi-threaded Lazy SMP
struct AtomicTTEntry {
    std::atomic<U64> key_xor{0};
    std::atomic<U64> data{0};
};

struct TTData {
    Move best_move = MOVE_NONE;
    int16_t score = 0;
    int8_t depth = -1;
    uint8_t flag = TT_NONE;
    uint8_t gen = 0;
    bool tt_pv = false;
};

inline U64 pack_tt_data(const TTData& d) {
    U64 v = static_cast<U64>(d.best_move);
    v |= (static_cast<U64>(static_cast<uint16_t>(d.score)) << 32);
    v |= (static_cast<U64>(static_cast<uint8_t>(d.depth)) << 48);
    v |= (static_cast<U64>(d.flag & 3u) << 56);
    v |= (static_cast<U64>(d.gen & 31u) << 58);
    v |= (static_cast<U64>(d.tt_pv ? 1u : 0u) << 63);
    return v;
}

inline TTData unpack_tt_data(U64 v) {
    TTData d;
    d.best_move = static_cast<Move>(v & 0xFFFFFFFFULL);
    d.score = static_cast<int16_t>((v >> 32) & 0xFFFFULL);
    d.depth = static_cast<int8_t>((v >> 48) & 0xFFULL);
    d.flag = static_cast<uint8_t>((v >> 56) & 3u);
    d.gen = static_cast<uint8_t>((v >> 58) & 31u);
    d.tt_pv = ((v >> 63) & 1u) != 0;
    return d;
}

struct SearchResult {
    Move best_move = MOVE_NONE;
    int score_cp = 0;
    int depth_reached = 0;
    uint64_t nodes = 0;
    double elapsed_ms = 0.0;
    std::vector<Move> pv;
    std::string mode = "alphabeta";
    std::string reason = "";
    double visit_share = 0.0;
};

inline const int (&lmr_table())[64][64] {
    static int tbl[64][64];
    static bool init = false;
    if (!init) {
        for (int d = 0; d < 64; ++d) {
            for (int m = 0; m < 64; ++m) {
                if (d == 0 || m == 0) tbl[d][m] = 0;
                else tbl[d][m] = static_cast<int>(1024.0 * (0.75 + std::log(double(d)) * std::log(double(m)) / 2.15));
            }
        }
        init = true;
    }
    return tbl;
}

inline void update_hist_gravity(int16_t& entry, int bonus) {
    int clamped = std::max(-16384, std::min(16384, bonus));
    int val = static_cast<int>(entry) + clamped - (static_cast<int>(entry) * std::abs(clamped)) / 16384;
    entry = static_cast<int16_t>(std::max(-16384, std::min(16384, val)));
}

class SearchEngine {
public:
    const NNUE& nnue;
    std::vector<AtomicTTEntry, AlignedAllocator<AtomicTTEntry, 64>> tt;
    size_t tt_size = 0;
    size_t tt_mask = 0;
    uint8_t tt_gen = 0;
    int num_threads = 1;

    std::atomic<bool> stop_flag{false};
    SyzygyTB* syzygy = nullptr;
    std::atomic<uint32_t> mcts_top_move{0};
    std::atomic<int> mcts_top_share{0};
    std::atomic<int> mcts_total_visits{0};
    int time_limit_ms = 0;
    std::chrono::steady_clock::time_point start_time;

    struct AccEntry {
        Accumulator acc;
        MoveDelta delta{};
        bool computed[2]{false, false};
        bool is_null = false;
    };

    struct Worker {
        Move killers[MAX_PLY][2]{};
        Move countermoves[2][64][64]{};
        int16_t history[2][64][64]{};
        // 1-ply continuation history: [prev_piece][prev_to][cur_piece][cur_to]
        int16_t cont_hist[6][64][6][64]{};
        // 2-ply follow-up history: [own_prev_piece][own_prev_to][cur_piece][cur_to]
        int16_t follow_hist[6][64][6][64]{};
        // 4-ply continuation history: [own_prev2_piece][own_prev2_to][cur_piece][cur_to]
        int16_t cont4_hist[6][64][6][64]{};
        // Capture history: [attacker_piece][to_sq][captured_piece]
        int16_t cap_hist[6][64][6]{};
        // Pawn-structure, Non-Pawn, and Continuation correction histories
        int16_t corr_hist[2][CORR_HIST_SIZE]{};
        int16_t nonpawn_corr_hist[2][2][CORR_HIST_SIZE]{};
        int16_t cont_corr_hist[2][6][64]{};
        int16_t cont2_corr_hist[2][6][64]{};
        int16_t major_corr_hist[2][CORR_HIST_SIZE]{};

        int eval_stack[MAX_PLY + 2]{};
        Move move_stack[MAX_PLY + 2]{};
        int piece_stack[MAX_PLY + 2]{};
        int double_exts[MAX_PLY + 2]{};
        AccEntry acc_stack[MAX_PLY + 2];
        FinnyTable finny;
        PawnAccCache pawn_acc_cache;
        struct EvalCacheEntry {
            U64 key = 0;
            int16_t eval = 0;
            uint16_t pad = 0;
        };
        static constexpr size_t EVAL_CACHE_SIZE = 16384;
        static constexpr size_t EVAL_CACHE_MASK = EVAL_CACHE_SIZE - 1;
        EvalCacheEntry eval_cache[EVAL_CACHE_SIZE]{};
        std::atomic<uint64_t> nodes{0};
        Move root_best_move = MOVE_NONE;
        int thread_id = 0;

        void clear_heuristics() {
            std::memset(killers, 0, sizeof(killers));
            std::memset(countermoves, 0, sizeof(countermoves));
            std::memset(history, 0, sizeof(history));
            std::memset(cont_hist, 0, sizeof(cont_hist));
            std::memset(follow_hist, 0, sizeof(follow_hist));
            std::memset(cont4_hist, 0, sizeof(cont4_hist));
            std::memset(cap_hist, 0, sizeof(cap_hist));
            std::memset(corr_hist, 0, sizeof(corr_hist));
            std::memset(nonpawn_corr_hist, 0, sizeof(nonpawn_corr_hist));
            std::memset(cont_corr_hist, 0, sizeof(cont_corr_hist));
            std::memset(cont2_corr_hist, 0, sizeof(cont2_corr_hist));
            std::memset(major_corr_hist, 0, sizeof(major_corr_hist));
            std::memset(eval_stack, 0, sizeof(eval_stack));
            std::memset(move_stack, 0, sizeof(move_stack));
            std::memset(double_exts, 0, sizeof(double_exts));
            for (int i = 0; i < MAX_PLY + 2; ++i) piece_stack[i] = NO_PIECE;
            finny.clear();
        pawn_acc_cache.clear();
            std::memset(eval_cache, 0, sizeof(eval_cache));
        }
    };

    std::unique_ptr<Worker> main_worker;
    std::vector<std::unique_ptr<Worker>> helper_workers;

    explicit SearchEngine(const NNUE& net, int threads = 1, int hash_mb = 64)
        : nnue(net), num_threads(std::max(1, threads)), main_worker(std::make_unique<Worker>()) {
        lmr_table();
        resize_tt(hash_mb);
        main_worker->clear_heuristics();
    }

    void resize_tt(int hash_mb) {
        int mb = std::max(16, std::min(512, hash_mb));
        size_t target_entries = (static_cast<size_t>(mb) * 1024ULL * 1024ULL) / sizeof(AtomicTTEntry);
        size_t pow2 = 1;
        while ((pow2 << 1) <= target_entries) pow2 <<= 1;
        tt_size = std::max<size_t>(4, pow2);
        tt_mask = tt_size - 4; // 4-slot 64-byte cache-line aligned bucket
        std::vector<AtomicTTEntry, AlignedAllocator<AtomicTTEntry, 64>> tmp(tt_size); tt.swap(tmp);
        clear_tt();
    }

    void set_threads(int threads) {
        num_threads = std::max(1, std::min(16, threads));
    }

    void clear_tt() {
        for (size_t i = 0; i < tt_size; ++i) {
            tt[i].key_xor.store(0, std::memory_order_relaxed);
            tt[i].data.store(0, std::memory_order_relaxed);
        }
    }

    void clear_tables() {
        clear_tt();
        main_worker->clear_heuristics();
        for (auto& hw : helper_workers) {
            if (hw) hw->clear_heuristics();
        }
    }

    double elapsed_ms() const {
        auto now = std::chrono::steady_clock::now();
        return std::chrono::duration<double, std::milli>(now - start_time).count();
    }

    inline void init_root_acc(Worker& w, const Board& b) const {
        nnue.refresh_perspective_finny(b, WHITE, w.acc_stack[0].acc, w.finny);
        nnue.refresh_perspective_finny(b, BLACK, w.acc_stack[0].acc, w.finny);
        w.acc_stack[0].computed[WHITE] = true;
        w.acc_stack[0].computed[BLACK] = true;
        w.acc_stack[0].is_null = false;
        w.move_stack[0] = MOVE_NONE;
        w.piece_stack[0] = NO_PIECE;
        w.double_exts[0] = 0;
        w.double_exts[1] = 0;
    }

    inline void push_lazy_acc(Worker& w, int next_ply, bool is_null, Move m = MOVE_NONE) const {
        w.acc_stack[next_ply].computed[WHITE] = false;
        w.acc_stack[next_ply].computed[BLACK] = false;
        w.acc_stack[next_ply].is_null = is_null;
        w.move_stack[next_ply] = m;
        w.piece_stack[next_ply] = (m != MOVE_NONE) ? move_piece(m) : NO_PIECE;
    }

    inline void ensure_perspective(Worker& w, const Board& b, int ply, int persp) const {
        if (w.acc_stack[ply].computed[persp]) return;

        int k = ply - 1;
        while (k > 0 && !w.acc_stack[k].computed[persp]) {
            --k;
        }

        bool need_refresh = (ply - k > 6);
        if (!need_refresh) {
            for (int p = k + 1; p <= ply; ++p) {
                if (!w.acc_stack[p].is_null) {
                    bool km = (persp == WHITE) ? w.acc_stack[p].delta.wk_moved
                                               : w.acc_stack[p].delta.bk_moved;
                    if (km) {
                        need_refresh = true;
                        break;
                    }
                }
            }
        }

        if (need_refresh) {
            nnue.refresh_perspective_finny(b, persp, w.acc_stack[ply].acc, w.finny);
            w.acc_stack[ply].computed[persp] = true;
            return;
        }

        for (int p = k + 1; p <= ply; ++p) {
            if (w.acc_stack[p].is_null) {
                std::memcpy(w.acc_stack[p].acc.v[persp],
                            w.acc_stack[p - 1].acc.v[persp],
                            static_cast<size_t>(nnue.acc_size) * sizeof(int16_t));
                if (nnue.has_psqt) {
                    std::memcpy(w.acc_stack[p].acc.psqt[persp],
                                w.acc_stack[p - 1].acc.psqt[persp],
                                sizeof(w.acc_stack[p].acc.psqt[persp]));
                }
            } else {
                nnue.apply_perspective_delta(
                    persp,
                    w.acc_stack[p].delta,
                    w.acc_stack[p - 1].acc,
                    w.acc_stack[p].acc);
            }
            w.acc_stack[p].computed[persp] = true;
        }
    }

    inline int raw_eval_ply(Worker& w, const Board& b, int ply) const {
        int ev = 0;
        bool hit = false;
        if (b.hash != 0) {
            const auto& ce = w.eval_cache[b.hash & Worker::EVAL_CACHE_MASK];
            if (ce.key == b.hash) {
                ev = static_cast<int>(ce.eval);
                hit = true;
            }
        }
        if (!hit) {
            int total_p = popcount(b.all_occ);
            if (total_p <= 5 && endgame::evaluate_exact(b, ev)) {
                if (b.hash != 0) {
                    auto& ce = w.eval_cache[b.hash & Worker::EVAL_CACHE_MASK];
                    ce.key = b.hash;
                    ce.eval = static_cast<int16_t>(ev);
                }
                return ev;
            }
            ensure_perspective(w, b, ply, WHITE);
            ensure_perspective(w, b, ply, BLACK);
            ev = nnue.is_v6
                ? nnue.evaluate_v6(b, w.acc_stack[ply].acc, w.pawn_acc_cache, total_p)
                : nnue.evaluate(w.acc_stack[ply].acc, b.turn, total_p);
            ev = endgame::scale_nnue(b, ev);
            if (b.hash != 0) {
                auto& ce = w.eval_cache[b.hash & Worker::EVAL_CACHE_MASK];
                ce.key = b.hash;
                ce.eval = static_cast<int16_t>(ev);
            }
        }
        if (b.halfmove_clock > 20) {
            ev = ev * (200 - std::min(100, b.halfmove_clock)) / 200;
        }
        return ev;
    }

    inline int adjust_eval_with_corr(const Worker& w, const Board& b, int raw_eval, int ply = 0) const {
        int pc = static_cast<int>(w.corr_hist[b.turn][b.pawn_hash & CORR_HIST_MASK]);
        int npc_w = static_cast<int>(w.nonpawn_corr_hist[b.turn][WHITE][b.nonpawn_hash[WHITE] & CORR_HIST_MASK]);
        int npc_b = static_cast<int>(w.nonpawn_corr_hist[b.turn][BLACK][b.nonpawn_hash[BLACK] & CORR_HIST_MASK]);
        int mc = static_cast<int>(w.major_corr_hist[b.turn][b.major_hash & CORR_HIST_MASK]);
        int cc = 0;
        if (ply >= 1 && w.piece_stack[ply] != NO_PIECE && w.move_stack[ply] != MOVE_NONE) {
            cc = static_cast<int>(w.cont_corr_hist[b.turn][w.piece_stack[ply]][move_to(w.move_stack[ply])]);
        }
        int cc2 = 0;
        if (ply >= 2 && w.piece_stack[ply - 1] != NO_PIECE && w.move_stack[ply - 1] != MOVE_NONE) {
            cc2 = static_cast<int>(w.cont2_corr_hist[b.turn][w.piece_stack[ply - 1]][move_to(w.move_stack[ply - 1])]);
        }
        int corr = (pc * 3 + npc_w + npc_b + mc * 2 + cc + cc2) / (5 * CORR_GRAIN);
        corr = std::max(-280, std::min(280, corr));
        int ev = raw_eval + corr;
        return std::max(-MATE_SCORE + 500, std::min(MATE_SCORE - 500, ev));
    }

    inline void update_corr_hist(Worker& w, const Board& b, int depth, int diff, int ply = 0) const {
        int weight = std::min(16, depth + 1);
        int scaled_diff = std::max(-256 * CORR_GRAIN, std::min(256 * CORR_GRAIN, diff * CORR_GRAIN));
        auto upd = [&](int16_t& entry, int wt) {
            int next = (static_cast<int>(entry) * (256 - wt) + scaled_diff * wt) / 256;
            entry = static_cast<int16_t>(std::max(-30000, std::min(30000, next)));
        };
        upd(w.corr_hist[b.turn][b.pawn_hash & CORR_HIST_MASK], weight);
        int np_w = std::max(1, weight * 2 / 3);
        upd(w.nonpawn_corr_hist[b.turn][WHITE][b.nonpawn_hash[WHITE] & CORR_HIST_MASK], np_w);
        upd(w.nonpawn_corr_hist[b.turn][BLACK][b.nonpawn_hash[BLACK] & CORR_HIST_MASK], np_w);
        upd(w.major_corr_hist[b.turn][b.major_hash & CORR_HIST_MASK], np_w);
        if (ply >= 1 && w.piece_stack[ply] != NO_PIECE && w.move_stack[ply] != MOVE_NONE) {
            upd(w.cont_corr_hist[b.turn][w.piece_stack[ply]][move_to(w.move_stack[ply])], std::max(1, weight / 2));
        }
        if (ply >= 2 && w.piece_stack[ply - 1] != NO_PIECE && w.move_stack[ply - 1] != MOVE_NONE) {
            upd(w.cont2_corr_hist[b.turn][w.piece_stack[ply - 1]][move_to(w.move_stack[ply - 1])], std::max(1, weight / 2));
        }
    }

    inline int eval_ply(Worker& w, const Board& b, int ply) const {
        if (popcount(b.all_occ) <= 5) {
            int eg_cp = 0;
            if (endgame::evaluate_exact(b, eg_cp)) return eg_cp;
        }
        return adjust_eval_with_corr(w, b, raw_eval_ply(w, b, ply), ply);
    }

    inline bool probe_tt(U64 key, TTData& out) const {
        size_t base = key & tt_mask;
        for (size_t i = 0; i < 4; ++i) {
            const AtomicTTEntry& slot = tt[base + i];
            U64 d = slot.data.load(std::memory_order_relaxed);
            U64 kx = slot.key_xor.load(std::memory_order_relaxed);
            if ((kx ^ d) == key) {
                out = unpack_tt_data(d);
                return out.flag != TT_NONE;
            }
        }
        return false;
    }

    inline void store_tt(U64 key, TTData d) {
        d.gen = tt_gen;
        size_t base = key & tt_mask;
        size_t replace_idx = base;
        int lowest_val = 1000000;

        for (size_t i = 0; i < 4; ++i) {
            AtomicTTEntry& slot = tt[base + i];
            U64 old_d = slot.data.load(std::memory_order_relaxed);
            U64 old_kx = slot.key_xor.load(std::memory_order_relaxed);
            if (old_d == 0) {
                replace_idx = base + i;
                break;
            }
            TTData existing = unpack_tt_data(old_d);
            if ((old_kx ^ old_d) == key) {
                if (d.best_move == MOVE_NONE && existing.best_move != MOVE_NONE) {
                    d.best_move = existing.best_move;
                }
                if (existing.flag != TT_NONE && existing.gen == tt_gen && d.depth < existing.depth - 1 && d.flag != TT_EXACT) {
                    return;
                }
                replace_idx = base + i;
                break;
            }
            int age = static_cast<int>((tt_gen - existing.gen) & 31u);
            int val = static_cast<int>(existing.depth) - 8 * age + (existing.flag == TT_EXACT ? 2 : 0);
            if (val < lowest_val) {
                lowest_val = val;
                replace_idx = base + i;
            }
        }

        U64 packed = pack_tt_data(d);
        tt[replace_idx].data.store(packed, std::memory_order_relaxed);
        tt[replace_idx].key_xor.store(key ^ packed, std::memory_order_relaxed);
    }

    inline void check_time(Worker& w) {
        if (w.thread_id == 0 && time_limit_ms > 0 && (w.nodes.load(std::memory_order_relaxed) & 2047ULL) == 0) {
            if (elapsed_ms() >= static_cast<double>(time_limit_ms)) {
                stop_flag.store(true, std::memory_order_relaxed);
            }
        }
    }

    inline int quiet_history_score(const Worker& w, Move m, int ply, int us) const {
        int pt = move_piece(m);
        int to = move_to(m);
        int s = static_cast<int>(w.history[us][move_from(m)][to]);
        if (ply >= 1 && w.piece_stack[ply] != NO_PIECE && w.move_stack[ply] != MOVE_NONE) {
            s += static_cast<int>(w.cont_hist[w.piece_stack[ply]][move_to(w.move_stack[ply])][pt][to]);
        }
        if (ply >= 2 && w.piece_stack[ply - 1] != NO_PIECE && w.move_stack[ply - 1] != MOVE_NONE) {
            s += static_cast<int>(w.follow_hist[w.piece_stack[ply - 1]][move_to(w.move_stack[ply - 1])][pt][to]);
        }
        if (ply >= 4 && w.piece_stack[ply - 3] != NO_PIECE && w.move_stack[ply - 3] != MOVE_NONE) {
            s += static_cast<int>(w.cont4_hist[w.piece_stack[ply - 3]][move_to(w.move_stack[ply - 3])][pt][to]) / 2;
        }
        return s;
    }

    inline int quiet_history_score_fast(const Worker& w, Move m, int us,
                                        const int16_t (*ch1)[64],
                                        const int16_t (*ch2)[64],
                                        const int16_t (*ch4)[64]) const {
        int pt = move_piece(m);
        int to = move_to(m);
        int s = static_cast<int>(w.history[us][move_from(m)][to]);
        if (ch1) s += static_cast<int>(ch1[pt][to]);
        if (ch2) s += static_cast<int>(ch2[pt][to]);
        if (ch4) s += static_cast<int>(ch4[pt][to]) / 2;
        return s;
    }

    inline int capture_history_score(const Worker& w, Move m) const {
        int cap = move_captured(m);
        if (cap < 0 || cap >= 6) return 0;
        return static_cast<int>(w.cap_hist[move_piece(m)][move_to(m)][cap]);
    }

    inline int score_move(const Worker& w, const Board& b, Move m, Move tt_move, Move countermove, int ply, int us,
                          const int16_t (*ch1)[64], const int16_t (*ch2)[64], const int16_t (*ch4)[64]) const {
        if (m == tt_move) return 1000000;
        if (move_is_capture(m) || move_promo(m) != NO_PIECE) {
            int cap = move_captured(m);
            int pt = move_piece(m);
            int pr = move_promo(m);
            int mvv = 10 * PIECE_VALUES[cap] - PIECE_VALUES[pt] + (pr != NO_PIECE ? PIECE_VALUES[pr] : 0)
                      + capture_history_score(w, m) / 8;
            return 100000 + mvv;
        }
        if (ply < MAX_PLY) {
            if (m == w.killers[ply][0]) return 90000;
            if (m == w.killers[ply][1]) return 80000;
        }
        if (m == countermove) return 75000;
        int qh = quiet_history_score_fast(w, m, us, ch1, ch2, ch4);
        if (move_piece(m) == PAWN) {
            int r = rank_of(move_to(m));
            if ((us == WHITE && r == 6) || (us == BLACK && r == 1)) {
                qh += 14000;
            } else if (((us == WHITE && r == 5) || (us == BLACK && r == 2))
                       && endgame::is_passed_pawn(b, us, move_to(m))) {
                qh += 6000;
            }
        }
        return qh;
    }

    int qsearch(Worker& w, Board& b, int alpha, int beta, int ply) {
        w.nodes.store(w.nodes.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        check_time(w);
        if (stop_flag.load(std::memory_order_relaxed)) return 0;

        if (!b.bb[WHITE][KING] || !b.bb[BLACK][KING]) return b.bb[b.turn][KING] ? (MATE_SCORE - ply) : (-MATE_SCORE + ply);
        if (ply > 0 && b.is_repetition_or_50move(1)) return static_cast<int>(w.nodes.load(std::memory_order_relaxed) & 2ULL) - 1;
        if (ply > 0 && syzygy && syzygy->initialized && popcount(b.all_occ) <= 5) {
            int tb_score = 0, tb_wdl = 0;
            if (syzygy->probe_wdl(b, ply, tb_score, &tb_wdl)) {
                if (tb_wdl == TB_WIN && tb_score >= beta) return tb_score;
                if (tb_wdl == TB_LOSS && tb_score <= alpha) return tb_score;
                if (tb_wdl == TB_DRAW || tb_wdl == TB_CURSED_WIN || tb_wdl == TB_BLESSED_LOSS) return tb_score;
            }
        }
        if (ply >= MAX_PLY - 1) {
            return eval_ply(w, b, ply);
        }

        bool is_pv = (beta - alpha) > 1;
        int alpha_orig = alpha;
        TTData ttd;
        Move tt_move = MOVE_NONE;
        bool tt_hit = probe_tt(b.hash, ttd);
        int tt_score_adj = -INF_SCORE;
        if (tt_hit) {
            tt_move = ttd.best_move;
            tt_score_adj = ttd.score;
            if (tt_score_adj > MATE_SCORE - 500) tt_score_adj -= ply;
            else if (tt_score_adj < -MATE_SCORE + 500) tt_score_adj += ply;
            if (!is_pv) {
                if (ttd.flag == TT_EXACT) return tt_score_adj;
                if (ttd.flag == TT_LOWER && tt_score_adj >= beta) return tt_score_adj;
                if (ttd.flag == TT_UPPER && tt_score_adj <= alpha) return tt_score_adj;
            }
        }

        bool in_chk = b.in_check();
        int stand_pat = -INF_SCORE;
        int best_score = -INF_SCORE;
        Move best_move = MOVE_NONE;
        if (!in_chk) {
            stand_pat = eval_ply(w, b, ply);
            best_score = stand_pat;
            if (tt_hit && std::abs(tt_score_adj) < MATE_SCORE - 500) {
                if (ttd.flag == TT_EXACT ||
                    (ttd.flag == TT_LOWER && tt_score_adj > best_score) ||
                    (ttd.flag == TT_UPPER && tt_score_adj < best_score)) {
                    best_score = tt_score_adj;
                }
            }
            if (best_score >= beta) return best_score;
            if (best_score > alpha) alpha = best_score;
        }

        MoveList moves;
        b.generate_pseudo_moves(moves, !in_chk);
        if (moves.empty()) {
            return in_chk ? (-MATE_SCORE + ply) : best_score;
        }

        int us = b.turn;
        int scores[256];
        for (int i = 0; i < moves.count; ++i) {
            Move m = moves[i];
            if (m == tt_move) {
                scores[i] = 1000000;
            } else if (move_is_capture(m) || move_promo(m) != NO_PIECE) {
                int cap = move_captured(m);
                int pt = move_piece(m);
                int pr = move_promo(m);
                scores[i] = 100000 + 10 * PIECE_VALUES[cap] - PIECE_VALUES[pt]
                            + (pr != NO_PIECE ? PIECE_VALUES[pr] : 0)
                            + capture_history_score(w, m) / 8;
            } else {
                scores[i] = quiet_history_score(w, m, ply, us);
            }
        }

        Undo u;
        int legal_cnt = 0;
        for (int i = 0; i < moves.count; ++i) {
            int best_idx = i;
            for (int j = i + 1; j < moves.count; ++j) {
                if (scores[j] > scores[best_idx]) best_idx = j;
            }
            if (best_idx != i) {
                std::swap(moves[i], moves[best_idx]);
                std::swap(scores[i], scores[best_idx]);
            }
            Move m = moves[i];

            if (!in_chk && move_promo(m) == NO_PIECE) {
                int cap = move_captured(m);
                if (stand_pat + PIECE_VALUES[cap] + 200 < alpha) continue;
                if (!b.see_ge(m, 0)) continue;
            }

            b.make_move(m, u, &w.acc_stack[ply + 1].delta);
            if (b.in_check(us)) {
                b.unmake_move(m, u);
                continue;
            }
            ++legal_cnt;
#if defined(__GNUC__) || defined(__clang__)
            __builtin_prefetch(&tt[b.hash & tt_mask], 0, 1);
#endif
            push_lazy_acc(w, ply + 1, false, m);
            int score = -qsearch(w, b, -beta, -alpha, ply + 1);
            b.unmake_move(m, u);

            if (stop_flag.load(std::memory_order_relaxed)) return 0;
            if (score > best_score) {
                best_score = score;
                best_move = m;
                if (score > alpha) {
                    alpha = score;
                    if (score >= beta) break;
                }
            }
        }
        if (in_chk && legal_cnt == 0) return -MATE_SCORE + ply;

        int store_score = best_score;
        if (store_score > MATE_SCORE - 500) store_score += ply;
        else if (store_score < -MATE_SCORE + 500) store_score -= ply;

        TTData out;
        out.best_move = best_move;
        out.score = static_cast<int16_t>(store_score);
        out.depth = 0;
        out.tt_pv = is_pv || (tt_hit && ttd.tt_pv);
        if (best_score <= alpha_orig) out.flag = TT_UPPER;
        else if (best_score >= beta) out.flag = TT_LOWER;
        else out.flag = TT_EXACT;
        store_tt(b.hash, out);

        return best_score;
    }

    int negamax(Worker& w, Board& b, int depth, int alpha, int beta, int ply,
                bool allow_null, bool cutnode = false, Move excluded = MOVE_NONE) {
        w.nodes.store(w.nodes.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        check_time(w);
        if (stop_flag.load(std::memory_order_relaxed)) return 0;

        if (!b.bb[WHITE][KING] || !b.bb[BLACK][KING]) {
            return b.bb[b.turn][KING] ? (MATE_SCORE - ply) : (-MATE_SCORE + ply);
        }
        if (ply > 0 && b.is_repetition_or_50move(1)) {
            return static_cast<int>(w.nodes.load(std::memory_order_relaxed) & 2ULL) - 1;
        }
        if (ply >= MAX_PLY - 1) {
            return eval_ply(w, b, ply);
        }
        if (ply > 0) {
            alpha = std::max(alpha, -MATE_SCORE + ply);
            beta = std::min(beta, MATE_SCORE - ply - 1);
            if (alpha >= beta) return alpha;
        }

        bool is_pv = (beta - alpha) > 1;
        bool in_chk = b.in_check();
        if (in_chk && ply < MAX_PLY - 2) {
            ++depth;
        }
        if (depth <= 0) {
            return qsearch(w, b, alpha, beta, ply);
        }

        int alpha_orig = alpha;
        Move tt_move = MOVE_NONE;
        TTData ttd;
        bool tt_hit = false;
        bool tt_pv = is_pv;
        int tt_score_adj = -INF_SCORE;

        if (excluded == MOVE_NONE && probe_tt(b.hash, ttd)) {
            tt_hit = true;
            tt_pv = is_pv || ttd.tt_pv;
            tt_move = ttd.best_move;
            tt_score_adj = ttd.score;
            if (tt_score_adj > MATE_SCORE - 500) tt_score_adj -= ply;
            else if (tt_score_adj < -MATE_SCORE + 500) tt_score_adj += ply;

            if (ply > 0 && !is_pv && ttd.depth >= depth) {
                if (ttd.flag == TT_EXACT) return tt_score_adj;
                if (ttd.flag == TT_LOWER && tt_score_adj > alpha) alpha = tt_score_adj;
                else if (ttd.flag == TT_UPPER && tt_score_adj < beta) beta = tt_score_adj;
                if (alpha >= beta) return tt_score_adj;
            }
        }

        // Phase 8: Syzygy WDL Tablebase probe inside search (exact bounds + ply-normalized TT storage)
        if (ply > 0 && excluded == MOVE_NONE && syzygy && syzygy->initialized && depth >= syzygy->probe_depth) {
            int tb_score = 0, tb_wdl = 0;
            if (syzygy->probe_wdl(b, ply, tb_score, &tb_wdl)) {
                uint8_t tb_flag = TT_EXACT;
                if (tb_wdl == TB_WIN) tb_flag = TT_LOWER;
                else if (tb_wdl == TB_LOSS) tb_flag = TT_UPPER;
                if (tb_flag == TT_EXACT
                    || (tb_flag == TT_LOWER && tb_score >= beta)
                    || (tb_flag == TT_UPPER && tb_score <= alpha)) {
                    int store_tb = tb_score;
                    if (store_tb > MATE_SCORE - 500) store_tb += ply;
                    else if (store_tb < -MATE_SCORE + 500) store_tb -= ply;
                    TTData tbd{};
                    tbd.best_move = MOVE_NONE;
                    tbd.score = static_cast<int16_t>(store_tb);
                    tbd.depth = static_cast<int8_t>(std::min(120, depth + 6));
                    tbd.flag = tb_flag;
                    tbd.tt_pv = tt_pv;
                    store_tt(b.hash, tbd);
                    return tb_score;
                }
            }
        }

        // Static eval (with Pawn-Hash Correction History) & improving heuristic
        int raw_eval = -INF_SCORE;
        int static_eval = -INF_SCORE;
        int eval = -INF_SCORE;
        bool improving = false;
        if (!in_chk) {
            raw_eval = raw_eval_ply(w, b, ply);
            static_eval = adjust_eval_with_corr(w, b, raw_eval, ply);
            eval = static_eval;
            if (tt_hit && std::abs(tt_score_adj) < MATE_SCORE - 500) {
                if (ttd.flag == TT_EXACT ||
                    (ttd.flag == TT_LOWER && tt_score_adj > eval) ||
                    (ttd.flag == TT_UPPER && tt_score_adj < eval)) {
                    eval = tt_score_adj;
                }
            }
            w.eval_stack[ply] = static_eval;
            if (ply >= 2 && w.eval_stack[ply - 2] != -INF_SCORE) {
                improving = (static_eval > w.eval_stack[ply - 2]);
            } else if (ply >= 4 && w.eval_stack[ply - 4] != -INF_SCORE) {
                improving = (static_eval > w.eval_stack[ply - 4]);
            }
        } else {
            w.eval_stack[ply] = -INF_SCORE;
        }

        bool mate_threat = false;
        // Pre-move pruning heuristics (non-PV, not in check, not singular verification)
        if (!in_chk && !is_pv && ply > 0 && excluded == MOVE_NONE) {
            const U64 opp_7th = (b.turn == WHITE)
                ? (b.bb[BLACK][PAWN] & 0x000000000000FF00ULL)
                : (b.bb[WHITE][PAWN] & 0x00FF000000000000ULL);
            const U64 us_7th = (b.turn == WHITE)
                ? (b.bb[WHITE][PAWN] & 0x00FF000000000000ULL)
                : (b.bb[BLACK][PAWN] & 0x000000000000FF00ULL);

            // 1. Reverse Futility Pruning (guarded against opponent 7th-rank promotion threats!)
            int rfp_margin = (improving ? 65 : 95) * depth + (tt_pv ? 15 * depth : 0);
            if (depth <= 7 && !opp_7th && eval - rfp_margin >= beta && eval < MATE_SCORE - 500) {
                return eval;
            }

            // 2. Razoring (up to depth 3; guarded against 7th-rank promotion races)
            if (depth <= 3 && !us_7th && !opp_7th && eval + 240 * depth + 120 < alpha) {
                int q = qsearch(w, b, alpha, beta, ply);
                if (q < alpha) return q;
            }

            // 3. Null-Move Pruning (+ 7th-Rank Guard + True Low-Material Zugzwang Guard)
            bool low_mat_zug = (popcount(b.all_occ) <= 6
                && popcount(b.occ[b.turn] ^ b.bb[b.turn][KING] ^ b.bb[b.turn][PAWN]) <= 1);
            if (allow_null && !opp_7th && depth >= (low_mat_zug ? 5 : 3) && eval >= beta && b.has_non_pawn_material(b.turn)) {
                Undo nu;
                b.make_null_move(nu);
                push_lazy_acc(w, ply + 1, true, MOVE_NONE);
                w.double_exts[ply + 1] = w.double_exts[ply];
#if defined(__GNUC__) || defined(__clang__)
                __builtin_prefetch(&tt[b.hash & tt_mask]);
#endif
                int R = 3 + depth / 3 + std::min(3, std::max(0, (eval - beta) / 180));
                int score = -negamax(w, b, depth - 1 - R, -beta, -beta + 1, ply + 1, false, !cutnode);
                b.unmake_null_move(nu);
                if (stop_flag.load(std::memory_order_relaxed)) return 0;
                if (score <= -MATE_SCORE + 500) {
                    mate_threat = true;
                } else if (score >= beta && score < MATE_SCORE - 500) {
                    if (depth < 12) {
                        return beta;
                    }
                    int v = negamax(w, b, depth - 1 - R, beta - 1, beta, ply, false, false);
                    if (stop_flag.load(std::memory_order_relaxed)) return 0;
                    if (v >= beta) return beta;
                }
            }

            // 4. Fast, Sorted, TT-Guarded ProbCut (guarded against enemy 7th-rank promotion threats)
            int pc_beta = beta + 185 - 45 * improving;
            if (depth >= 5 && !opp_7th && std::abs(beta) < MATE_SCORE - 500
                && !(tt_hit && ttd.depth >= depth - 3
                     && (ttd.flag == TT_UPPER || ttd.flag == TT_EXACT)
                     && tt_score_adj < pc_beta)) {
                int pc_see_thresh = std::max(0, pc_beta - static_eval);
                MoveList pc_moves;
                b.generate_pseudo_moves(pc_moves, true);
                int pc_scores[256];
                for (int i = 0; i < pc_moves.count; ++i) {
                    Move pm = pc_moves[i];
                    int cap = move_captured(pm);
                    int pt = move_piece(pm);
                    int pr = move_promo(pm);
                    pc_scores[i] = 10 * PIECE_VALUES[cap] - PIECE_VALUES[pt]
                                   + (pr != NO_PIECE ? PIECE_VALUES[pr] : 0)
                                   + capture_history_score(w, pm) / 8;
                }
                int pc_us = b.turn;
                Undo pcu;
                for (int i = 0; i < pc_moves.count; ++i) {
                    int bi = i;
                    for (int j = i + 1; j < pc_moves.count; ++j) {
                        if (pc_scores[j] > pc_scores[bi]) bi = j;
                    }
                    if (bi != i) {
                        std::swap(pc_moves[i], pc_moves[bi]);
                        std::swap(pc_scores[i], pc_scores[bi]);
                    }
                    Move pm = pc_moves[i];
                    if (!b.see_ge(pm, pc_see_thresh)) continue;
                    b.make_move(pm, pcu, &w.acc_stack[ply + 1].delta);
                    if (b.in_check(pc_us)) {
                        b.unmake_move(pm, pcu);
                        continue;
                    }
                    push_lazy_acc(w, ply + 1, false, pm);
                    w.double_exts[ply + 1] = w.double_exts[ply];
                    int pscore = -qsearch(w, b, -pc_beta, -pc_beta + 1, ply + 1);
                    if (pscore >= pc_beta) {
                        pscore = -negamax(w, b, depth - 4, -pc_beta, -pc_beta + 1, ply + 1, true, !cutnode);
                    }
                    b.unmake_move(pm, pcu);
                    if (stop_flag.load(std::memory_order_relaxed)) return 0;
                    if (pscore >= pc_beta) {
                        TTData pcd{};
                        pcd.best_move = pm;
                        pcd.score = static_cast<int16_t>(pscore);
                        pcd.depth = static_cast<int8_t>(depth - 3);
                        pcd.flag = TT_LOWER;
                        pcd.tt_pv = tt_pv;
                        store_tt(b.hash, pcd);
                        return pscore;
                    }
                }
            }
        }

        // 5. Internal Iterative Reductions (IIR — also on stale/shallow TT hits)
        if (depth >= 4 && excluded == MOVE_NONE && (tt_move == MOVE_NONE || ttd.depth + 4 < depth)) {
            --depth;
        }

        int us = b.turn;
        Move best_move = MOVE_NONE;
        int best_score = -INF_SCORE;
        const auto& LMR = lmr_table();
        Undo u;

        Move quiets_tried[64];
        int num_quiets_tried = 0;
        Move caps_tried[32];
        int num_caps_tried = 0;
        int searched_count = 0;

        Move tried_tt_move = MOVE_NONE;
        bool cutoff = false;

        // Stage 0: Try TT move first WITHOUT generating/scoring all legal moves!
        if (ply > 0 && tt_move != MOVE_NONE && tt_move != excluded && b.is_pseudo_legal(tt_move)) {
            int extension = 0;
            bool tt_is_legal = true;
            bool tt_is_pawn_7th = (move_piece(tt_move) == PAWN)
                && ((us == WHITE && rank_of(move_to(tt_move)) == 6) || (us == BLACK && rank_of(move_to(tt_move)) == 1));
            if (depth >= 7 && excluded == MOVE_NONE && tt_hit && ttd.flag != TT_UPPER
                && ttd.depth >= depth - 3 && std::abs(tt_score_adj) < MATE_SCORE - 500) {
                if (!b.is_legal_move(tt_move)) {
                    tt_is_legal = false;
                } else {
                    int s_beta = std::max(-MATE_SCORE + 500, tt_score_adj - 2 * depth);
                    int s_depth = (depth - 1) / 2;
                    int s_score = negamax(w, b, s_depth, s_beta - 1, s_beta, ply, false, cutnode, tt_move);
                    if (stop_flag.load(std::memory_order_relaxed)) return 0;
                    if (s_score < s_beta) {
                        extension = 1;
                        if (!is_pv && s_score < s_beta - 25 && w.double_exts[ply] < 6) {
                            extension = 2;
                        }
                    } else if (s_beta >= beta) {
                        return s_beta;
                    } else if ((tt_score_adj >= beta || cutnode) && !tt_is_pawn_7th) {
                        extension = -1;
                    }
                }
            }
            if (tt_is_legal && extension == 0 && tt_is_pawn_7th
                && popcount(b.all_occ) <= 14 && (is_pv || depth >= 4) && ply < MAX_PLY - 4) {
                extension = 1;
            }
            if (tt_is_legal) {
                b.make_move(tt_move, u, &w.acc_stack[ply + 1].delta);
                if (b.in_check(us)) {
                    b.unmake_move(tt_move, u);
                } else {
                    tried_tt_move = tt_move;
#if defined(__GNUC__) || defined(__clang__)
                    __builtin_prefetch(&tt[b.hash & tt_mask], 0, 1);
#endif
                    push_lazy_acc(w, ply + 1, false, tt_move);
                    w.double_exts[ply + 1] = w.double_exts[ply] + (extension == 2 ? 1 : 0);
                    int score = -negamax(w, b, depth - 1 + extension, -beta, -alpha, ply + 1, true, is_pv ? false : !cutnode);
                    b.unmake_move(tt_move, u);
                    if (stop_flag.load(std::memory_order_relaxed)) return 0;

                    ++searched_count;
                    best_score = score;
                    best_move = tt_move;
                    if (score > alpha) alpha = score;
                    bool is_quiet = !move_is_capture(tt_move) && move_promo(tt_move) == NO_PIECE;
                    if (alpha >= beta) {
                        int bonus = std::min(14 * depth * depth + 180 * depth, 2100);
                        if (is_quiet && ply < MAX_PLY) {
                            if (w.killers[ply][0] != tt_move) {
                                w.killers[ply][1] = w.killers[ply][0];
                                w.killers[ply][0] = tt_move;
                            }
                            if (w.move_stack[ply] != MOVE_NONE) {
                                Move pm = w.move_stack[ply];
                                w.countermoves[opp_color(us)][move_from(pm)][move_to(pm)] = tt_move;
                            }
                            bool has_p1 = (w.piece_stack[ply] != NO_PIECE && w.move_stack[ply] != MOVE_NONE);
                            bool has_p2 = (ply >= 2 && w.piece_stack[ply - 1] != NO_PIECE && w.move_stack[ply - 1] != MOVE_NONE);
                            bool has_p4 = (ply >= 4 && w.piece_stack[ply - 3] != NO_PIECE && w.move_stack[ply - 3] != MOVE_NONE);
                            update_hist_gravity(w.history[us][move_from(tt_move)][move_to(tt_move)], bonus);
                            if (has_p1) update_hist_gravity(w.cont_hist[w.piece_stack[ply]][move_to(w.move_stack[ply])][move_piece(tt_move)][move_to(tt_move)], bonus);
                            if (has_p2) update_hist_gravity(w.follow_hist[w.piece_stack[ply - 1]][move_to(w.move_stack[ply - 1])][move_piece(tt_move)][move_to(tt_move)], bonus);
                            if (has_p4) update_hist_gravity(w.cont4_hist[w.piece_stack[ply - 3]][move_to(w.move_stack[ply - 3])][move_piece(tt_move)][move_to(tt_move)], bonus);
                        } else if (move_is_capture(tt_move)) {
                            int cap = move_captured(tt_move);
                            if (cap >= 0 && cap < 6) update_hist_gravity(w.cap_hist[move_piece(tt_move)][move_to(tt_move)][cap], bonus);
                        }
                        cutoff = true;
                    } else {
                        if (is_quiet) quiets_tried[num_quiets_tried++] = tt_move;
                        else if (move_is_capture(tt_move)) caps_tried[num_caps_tried++] = tt_move;
                    }
                }
            }
        }

        // Stage 1: Lazy Pseudo-Legal Move Generation for remaining moves
        if (!cutoff) {
            MoveList moves;
            if (ply == 0) b.generate_legal_moves(moves, false);
            else b.generate_pseudo_moves(moves, false);

            Move countermove = MOVE_NONE;
            if (ply > 0 && w.move_stack[ply] != MOVE_NONE) {
                Move pm = w.move_stack[ply];
                countermove = w.countermoves[opp_color(us)][move_from(pm)][move_to(pm)];
            }

            int scores[256];
            bool see_checked[256]{};
            Move mcts_root_hint = MOVE_NONE;
            if (ply == 0 && mcts_total_visits.load(std::memory_order_relaxed) >= 64
                && mcts_top_share.load(std::memory_order_relaxed) >= 250) {
                mcts_root_hint = static_cast<Move>(mcts_top_move.load(std::memory_order_relaxed));
            }
            const int16_t (*ch1)[64] = (ply >= 1 && w.piece_stack[ply] != NO_PIECE && w.move_stack[ply] != MOVE_NONE)
                ? w.cont_hist[w.piece_stack[ply]][move_to(w.move_stack[ply])] : nullptr;
            const int16_t (*ch2)[64] = (ply >= 2 && w.piece_stack[ply - 1] != NO_PIECE && w.move_stack[ply - 1] != MOVE_NONE)
                ? w.follow_hist[w.piece_stack[ply - 1]][move_to(w.move_stack[ply - 1])] : nullptr;
            const int16_t (*ch4)[64] = (ply >= 4 && w.piece_stack[ply - 3] != NO_PIECE && w.move_stack[ply - 3] != MOVE_NONE)
                ? w.cont4_hist[w.piece_stack[ply - 3]][move_to(w.move_stack[ply - 3])] : nullptr;
            for (int i = 0; i < moves.count; ++i) {
                scores[i] = score_move(w, b, moves[i], tt_move, countermove, ply, us, ch1, ch2, ch4);
                if (ply == 0 && mcts_root_hint != MOVE_NONE && moves[i] == mcts_root_hint && moves[i] != tt_move) {
                    scores[i] = std::max(scores[i], 1800000);
                }
            }

            const int total_pieces_node = popcount(b.all_occ);
            const U64 opp_7th_pawns = (us == WHITE)
                ? (b.bb[BLACK][PAWN] & 0x000000000000FF00ULL)
                : (b.bb[WHITE][PAWN] & 0x00FF000000000000ULL);
            const U64 opp_7th_stop = (opp_7th_pawns != 0ULL)
                ? (opp_7th_pawns | (us == WHITE ? (opp_7th_pawns >> 8) : (opp_7th_pawns << 8)))
                : 0ULL;
            bool skip_quiets = false;
            for (int i = 0; i < moves.count; ++i) {
                int best_idx = i;
                if (skip_quiets) {
                    best_idx = -1;
                    for (int j = i; j < moves.count; ++j) {
                        Move mj = moves[j];
                        bool qj = !move_is_capture(mj) && move_promo(mj) == NO_PIECE;
                        if (qj) {
                            bool p7 = (move_piece(mj) == PAWN) && ((us == WHITE && rank_of(move_to(mj)) == 6) || (us == BLACK && rank_of(move_to(mj)) == 1));
                            bool p6 = (total_pieces_node <= 14) && (move_piece(mj) == PAWN)
                                && ((us == WHITE && rank_of(move_to(mj)) == 5) || (us == BLACK && rank_of(move_to(mj)) == 2))
                                && endgame::is_passed_pawn(b, us, move_to(mj));
                            bool d7 = (opp_7th_stop != 0ULL) && (((1ULL << move_to(mj)) & opp_7th_stop) != 0ULL);
                            if (!p7 && !p6 && !d7) continue;
                        }
                        if (best_idx == -1 || scores[j] > scores[best_idx]) best_idx = j;
                    }
                    if (best_idx == -1) break;
                } else {
                    for (int j = i + 1; j < moves.count; ++j) {
                        if (scores[j] > scores[best_idx]) best_idx = j;
                    }
                }
                if (best_idx != i) {
                    std::swap(moves[i], moves[best_idx]);
                    std::swap(scores[i], scores[best_idx]);
                    std::swap(see_checked[i], see_checked[best_idx]);
                }
                Move m = moves[i];
                if (m == excluded || m == tried_tt_move) continue;

                bool is_quiet = !move_is_capture(m) && move_promo(m) == NO_PIECE;

                bool is_def_7th = (opp_7th_stop != 0ULL) && (((1ULL << move_to(m)) & opp_7th_stop) != 0ULL);

                // Lazy SEE demotion: never demote sacrifices eliminating/blockading an enemy 7th-rank pawn!
                if (!is_quiet && !see_checked[i] && m != tt_move && m != mcts_root_hint
                    && !is_def_7th && move_promo(m) == NO_PIECE && scores[i] >= 100000) {
                    see_checked[i] = true;
                    if (!b.see_ge(m, 0)) {
                        scores[i] = -100000 + (scores[i] - 100000);
                        --i;
                        continue;
                    }
                }

                bool is_pawn_7th = (move_piece(m) == PAWN) &&
                    ((us == WHITE && rank_of(move_to(m)) == 6) || (us == BLACK && rank_of(move_to(m)) == 1));
                bool is_passer_6th = (total_pieces_node <= 14) && (move_piece(m) == PAWN) &&
                    ((us == WHITE && rank_of(move_to(m)) == 5) || (us == BLACK && rank_of(move_to(m)) == 2)) &&
                    endgame::is_passed_pawn(b, us, move_to(m));
                bool is_passer_push = is_pawn_7th || is_passer_6th;

                // 6. Futility, Late Move Pruning (LMP), History Pruning, and SEE Pruning
                int cur_qhist = is_quiet ? quiet_history_score_fast(w, m, us, ch1, ch2, ch4) : 0;
                if (!is_pv && !in_chk && !mate_threat && !is_passer_push && !is_def_7th && move_promo(m) == NO_PIECE && searched_count > 0 && best_score > -MATE_SCORE + 500) {
                    if (is_quiet) {
                        int lmp_limit = (3 + depth * depth) / (improving ? 1 : 2);
                        if (depth <= 6 && searched_count >= lmp_limit) { skip_quiets = true; continue; }
                        if (depth <= 4 && cur_qhist < -2200 * depth) continue;
                        if (depth <= 7 && eval != -INF_SCORE && eval + 115 * depth + 90 + cur_qhist / 128 <= alpha) continue;
                        if (depth <= 7 && !b.see_ge(m, -22 * depth * depth)) continue;
                    } else {
                        int ch = capture_history_score(w, m);
                        if (depth <= 6 && !b.see_ge(m, -85 * depth - ch / 128)) continue;
                    }
                }

                // 7. Singular Extensions (+ Double/Negative Extensions + Multi-Cut + Endgame 7th-Rank Pawn Extension)
                int extension = 0;
                if (ply > 0 && depth >= 7 && m == tt_move && excluded == MOVE_NONE
                    && tt_hit && ttd.flag != TT_UPPER && ttd.depth >= depth - 3
                    && std::abs(tt_score_adj) < MATE_SCORE - 500) {
                    if (!b.is_legal_move(m)) continue;
                    int s_beta = std::max(-MATE_SCORE + 500, tt_score_adj - 2 * depth);
                    int s_depth = (depth - 1) / 2;
                    int s_score = negamax(w, b, s_depth, s_beta - 1, s_beta, ply, false, cutnode, tt_move);
                    if (stop_flag.load(std::memory_order_relaxed)) return 0;
                    if (s_score < s_beta) {
                        extension = 1;
                        if (!is_pv && s_score < s_beta - 25 && w.double_exts[ply] < 6) {
                            extension = 2;
                        }
                    } else if (s_beta >= beta) {
                        return s_beta;
                    } else if ((tt_score_adj >= beta || cutnode) && !is_pawn_7th) {
                        extension = -1;
                    }
                } else if (is_pawn_7th && total_pieces_node <= 14 && (is_pv || depth >= 4) && ply < MAX_PLY - 4) {
                    extension = 1;
                }

                b.make_move(m, u, &w.acc_stack[ply + 1].delta);
                if (ply > 0 && b.in_check(us)) {
                    b.unmake_move(m, u);
                    continue;
                }
#if defined(__GNUC__) || defined(__clang__)
                __builtin_prefetch(&tt[b.hash & tt_mask], 0, 1);
#endif
                push_lazy_acc(w, ply + 1, false, m);
                w.double_exts[ply + 1] = w.double_exts[ply] + (extension == 2 ? 1 : 0);

                int new_depth = depth - 1 + extension;
                int score = 0;
                bool gives_chk = b.in_check();
                if (searched_count == 0) {
                    score = -negamax(w, b, new_depth, -beta, -alpha, ply + 1, true, is_pv ? false : !cutnode);
                } else {
                    int reduction = 0;
                    if (depth >= 3 && searched_count >= (is_pv ? 2 : 1) && !in_chk && !gives_chk && !is_passer_push && !is_def_7th) {
                        if (is_quiet) {
                            int r = LMR[std::min(depth, 63)][std::min(searched_count, 63)];
                            if (tt_pv) r -= 1024;
                            if (is_pv) r -= 512;
                            if (!improving) r += 1024;
                            if (!is_pv && cutnode) r += 1536;
                            if (mate_threat) r -= 1024;
                            if (tt_move != MOVE_NONE && move_is_capture(tt_move)) r += 768;
                            if ((ply < MAX_PLY && (m == w.killers[ply][0] || m == w.killers[ply][1])) || m == countermove) {
                                r -= 1024;
                            }
                            r -= std::max(-2048, std::min(2048, cur_qhist / 5));
                            reduction = std::max(0, std::min(r >> 10, new_depth - 1));
                        } else if (!is_pv && searched_count >= 2 && move_promo(m) == NO_PIECE) {
                            int ch = capture_history_score(w, m);
                            int r = LMR[std::min(depth, 63)][std::min(searched_count, 63)] / 2;
                            if (tt_pv) r -= 768;
                            if (cutnode) r += 1024;
                            r -= std::max(-1024, std::min(1024, ch / 4));
                            reduction = std::max(0, std::min(r >> 10, new_depth - 1));
                        }
                    }
                    score = -negamax(w, b, new_depth - reduction, -alpha - 1, -alpha, ply + 1, true, true);
                    if (!stop_flag.load(std::memory_order_relaxed) && score > alpha && reduction > 0) {
                        bool do_deeper = (score > best_score + 55 + 2 * new_depth);
                        bool do_shallower = (score < best_score + new_depth);
                        int research_depth = new_depth + (do_deeper ? 1 : 0) - (do_shallower ? 1 : 0);
                        score = -negamax(w, b, research_depth, -alpha - 1, -alpha, ply + 1, true, !cutnode);
                    }
                    if (!stop_flag.load(std::memory_order_relaxed) && score > alpha && score < beta) {
                        score = -negamax(w, b, new_depth, -beta, -alpha, ply + 1, true, false);
                    }
                }

                b.unmake_move(m, u);
                if (stop_flag.load(std::memory_order_relaxed)) return 0;

                ++searched_count;
                if (score > best_score) {
                    best_score = score;
                    best_move = m;
                    if (ply == 0 && excluded == MOVE_NONE) {
                        w.root_best_move = m;
                    }
                }
                if (score > alpha) {
                    alpha = score;
                }
                if (alpha >= beta) {
                    int bonus = std::min(14 * depth * depth + 180 * depth, 2100);
                    if (eval != -INF_SCORE && eval <= alpha_orig) {
                        bonus = std::min(2400, bonus + bonus / 4);
                    }
                    bool has_p1 = (ply >= 1 && w.piece_stack[ply] != NO_PIECE && w.move_stack[ply] != MOVE_NONE);
                    int p1_pt = has_p1 ? w.piece_stack[ply] : 0;
                    int p1_to = has_p1 ? move_to(w.move_stack[ply]) : 0;
                    bool has_p2 = (ply >= 2 && w.piece_stack[ply - 1] != NO_PIECE && w.move_stack[ply - 1] != MOVE_NONE);
                    int p2_pt = has_p2 ? w.piece_stack[ply - 1] : 0;
                    int p2_to = has_p2 ? move_to(w.move_stack[ply - 1]) : 0;
                    bool has_p4 = (ply >= 4 && w.piece_stack[ply - 3] != NO_PIECE && w.move_stack[ply - 3] != MOVE_NONE);
                    int p4_pt = has_p4 ? w.piece_stack[ply - 3] : 0;
                    int p4_to = has_p4 ? move_to(w.move_stack[ply - 3]) : 0;

                    if (is_quiet && ply < MAX_PLY) {
                        if (w.killers[ply][0] != m) {
                            w.killers[ply][1] = w.killers[ply][0];
                            w.killers[ply][0] = m;
                        }
                        if (ply > 0 && w.move_stack[ply] != MOVE_NONE) {
                            Move pm = w.move_stack[ply];
                            w.countermoves[opp_color(us)][move_from(pm)][move_to(pm)] = m;
                        }
                        update_hist_gravity(w.history[us][move_from(m)][move_to(m)], bonus);
                        if (has_p1) update_hist_gravity(w.cont_hist[p1_pt][p1_to][move_piece(m)][move_to(m)], bonus);
                        if (has_p2) update_hist_gravity(w.follow_hist[p2_pt][p2_to][move_piece(m)][move_to(m)], bonus);
                        if (has_p4) update_hist_gravity(w.cont4_hist[p4_pt][p4_to][move_piece(m)][move_to(m)], bonus);

                        for (int q = 0; q < num_quiets_tried; ++q) {
                            Move qm = quiets_tried[q];
                            update_hist_gravity(w.history[us][move_from(qm)][move_to(qm)], -bonus);
                            if (has_p1) update_hist_gravity(w.cont_hist[p1_pt][p1_to][move_piece(qm)][move_to(qm)], -bonus);
                            if (has_p2) update_hist_gravity(w.follow_hist[p2_pt][p2_to][move_piece(qm)][move_to(qm)], -bonus);
                            if (has_p4) update_hist_gravity(w.cont4_hist[p4_pt][p4_to][move_piece(qm)][move_to(qm)], -bonus);
                        }
                    } else if (move_is_capture(m)) {
                        int cap = move_captured(m);
                        if (cap >= 0 && cap < 6) {
                            update_hist_gravity(w.cap_hist[move_piece(m)][move_to(m)][cap], bonus);
                        }
                        for (int c = 0; c < num_caps_tried; ++c) {
                            Move cm = caps_tried[c];
                            int ccap = move_captured(cm);
                            if (ccap >= 0 && ccap < 6) {
                                update_hist_gravity(w.cap_hist[move_piece(cm)][move_to(cm)][ccap], -bonus);
                            }
                        }
                        if (num_quiets_tried > 0) {
                            int qmalus = -bonus / 2;
                            for (int q = 0; q < num_quiets_tried; ++q) {
                                Move qm = quiets_tried[q];
                                update_hist_gravity(w.history[us][move_from(qm)][move_to(qm)], qmalus);
                                if (has_p1) update_hist_gravity(w.cont_hist[p1_pt][p1_to][move_piece(qm)][move_to(qm)], qmalus);
                                if (has_p2) update_hist_gravity(w.follow_hist[p2_pt][p2_to][move_piece(qm)][move_to(qm)], qmalus);
                            }
                        }
                    }
                    break;
                }

                if (is_quiet && num_quiets_tried < 64) {
                    quiets_tried[num_quiets_tried++] = m;
                } else if (move_is_capture(m) && num_caps_tried < 32) {
                    caps_tried[num_caps_tried++] = m;
                }
            }
        }

        if (searched_count == 0) {
            return excluded != MOVE_NONE ? alpha_orig : (in_chk ? (-MATE_SCORE + ply) : 0);
        }

        // Update TT & Pawn-Hash Correction History
        if (excluded == MOVE_NONE) {
            int store_score = best_score;
            if (store_score > MATE_SCORE - 500) store_score += ply;
            else if (store_score < -MATE_SCORE + 500) store_score -= ply;

            TTData out;
            out.best_move = best_move;
            out.score = static_cast<int16_t>(store_score);
            out.depth = static_cast<int8_t>(depth);
            out.tt_pv = tt_pv;
            if (best_score <= alpha_orig) out.flag = TT_UPPER;
            else if (best_score >= beta) out.flag = TT_LOWER;
            else out.flag = TT_EXACT;
            store_tt(b.hash, out);

            // Update Correction Histories (Pawn, Non-Pawn, Continuation) on quiet/non-tactical nodes
            bool best_is_quiet = !move_is_capture(best_move) && move_promo(best_move) == NO_PIECE;
            if (!in_chk && best_is_quiet && raw_eval != -INF_SCORE && std::abs(best_score) < MATE_SCORE - 500) {
                bool valid_bound =
                    (out.flag == TT_EXACT) ||
                    (out.flag == TT_LOWER && best_score > static_eval) ||
                    (out.flag == TT_UPPER && best_score < static_eval);
                if (valid_bound) {
                    update_corr_hist(w, b, depth, best_score - raw_eval, ply);
                }
            }
        }

        return best_score;
    }

    std::vector<Move> extract_pv(Board b, int max_len) {
        std::vector<Move> pv;
        std::vector<U64> seen;
        Undo u;
        for (int i = 0; i < max_len; ++i) {
            TTData e;
            if (!probe_tt(b.hash, e) || e.best_move == MOVE_NONE) break;
            if (std::find(seen.begin(), seen.end(), b.hash) != seen.end()) break;
            seen.push_back(b.hash);

            MoveList legal;
            b.generate_legal_moves(legal, false);
            bool ok = false;
            for (int k = 0; k < legal.count; ++k) {
                if (legal[k] == e.best_move) { ok = true; break; }
            }
            if (!ok) break;

            pv.push_back(e.best_move);
            b.make_move(e.best_move, u);
        }
        return pv;
    }

    SearchResult search_alphabeta(Board& b, int max_depth, int movetime_ms, bool emit_uci = true, int opt_time_ms = 0, SearchResult* parallel_mcts_out = nullptr, int parallel_mcts_sims = 300) {
        SearchResult res;
        res.mode = "alphabeta";
        tt_gen = static_cast<uint8_t>((tt_gen + 1) & 31u);
        main_worker->nodes.store(0, std::memory_order_relaxed);
        main_worker->root_best_move = MOVE_NONE;
        main_worker->thread_id = 0;
        stop_flag.store(false, std::memory_order_relaxed);
        mcts_top_move.store(0, std::memory_order_relaxed);
        mcts_top_share.store(0, std::memory_order_relaxed);
        mcts_total_visits.store(0, std::memory_order_relaxed);
        time_limit_ms = movetime_ms;
        start_time = std::chrono::steady_clock::now();

        MoveList root_moves;
        b.generate_legal_moves(root_moves, false);
        if (root_moves.empty()) {
            res.elapsed_ms = elapsed_ms();
            return res;
        }
        res.best_move = root_moves[0];
        if (root_moves.size() == 1 && movetime_ms > 0) {
            res.depth_reached = 1;
            res.nodes = 1;
            res.pv.push_back(root_moves[0]);
            res.elapsed_ms = elapsed_ms();
            if (emit_uci) {
                std::cout << "info depth 1 score cp 0 nodes 1 time 1 pv " << move_to_uci(root_moves[0]) << std::endl;
            }
            return res;
        }

        if (syzygy && syzygy->initialized) {
            Move tb_move = MOVE_NONE;
            int tb_score = 0, tb_wdl = 0, tb_dtz = 0;
            if (syzygy->probe_root(b, tb_move, tb_score, tb_wdl, tb_dtz)) {
                res.best_move = tb_move;
                res.score_cp = tb_score;
                res.depth_reached = 1;
                res.nodes = 1;
                res.pv.push_back(tb_move);
                res.elapsed_ms = elapsed_ms();
                res.reason = "syzygy_root_hit";
                if (emit_uci) {
                    std::cout << "info depth 1 score cp " << tb_score
                              << " nodes 1 time 1 pv " << move_to_uci(tb_move) << std::endl;
                    std::cout << "info string syzygy root hit wdl=" << tb_wdl
                              << " dtz=" << tb_dtz << " move=" << move_to_uci(tb_move) << std::endl;
                }
                return res;
            }
        }

        std::vector<Worker*> active_helpers;
        std::vector<std::thread> threads;
        bool spawn_mcts = (parallel_mcts_out != nullptr && num_threads >= 2);
        int helper_count = std::max(0, num_threads - 1 - (spawn_mcts ? 1 : 0));
        while (static_cast<int>(helper_workers.size()) < helper_count) {
            auto hw = std::make_unique<Worker>();
            hw->clear_heuristics();
            helper_workers.push_back(std::move(hw));
        }
        std::unique_ptr<Worker> mcts_worker;
        if (spawn_mcts) {
            mcts_worker = std::make_unique<Worker>();
            mcts_worker->clear_heuristics();
            mcts_worker->thread_id = num_threads;
            Worker* mwptr = mcts_worker.get();
            Board b_mcts = b;
            threads.emplace_back([this, mwptr, b_mcts, parallel_mcts_sims, movetime_ms, parallel_mcts_out]() mutable {
                *parallel_mcts_out = run_mcts_worker(*mwptr, b_mcts, parallel_mcts_sims, movetime_ms, false, MOVE_NONE, true);
            });
        }
        for (int t = 1; t <= helper_count; ++t) {
            Worker* wptr = helper_workers[t - 1].get();
            wptr->nodes.store(0, std::memory_order_relaxed);
            wptr->root_best_move = MOVE_NONE;
            wptr->thread_id = t;
            active_helpers.push_back(wptr);
            Board b_copy = b;
            threads.emplace_back([this, wptr, b_copy, max_depth, t]() mutable {
                init_root_acc(*wptr, b_copy);
                int h_prev = 0;
                for (int d = 1 + (t % 2); d <= max_depth; d += 1) {
                    if (stop_flag.load(std::memory_order_relaxed)) break;
                    if (d <= 3) {
                        h_prev = negamax(*wptr, b_copy, d, -INF_SCORE, INF_SCORE, 0, true);
                    } else {
                        int delta = 24;
                        int a = std::max(-INF_SCORE, h_prev - delta);
                        int bt = std::min(INF_SCORE, h_prev + delta);
                        int sc = h_prev;
                        while (!stop_flag.load(std::memory_order_relaxed)) {
                            sc = negamax(*wptr, b_copy, d, a, bt, 0, true);
                            if (stop_flag.load(std::memory_order_relaxed)) break;
                            if (sc <= a) {
                                bt = (a + bt) / 2;
                                a = std::max(-INF_SCORE, sc - delta);
                                delta = delta * 3 / 2 + 12;
                            } else if (sc >= bt) {
                                bt = std::min(INF_SCORE, sc + delta);
                                delta = delta * 3 / 2 + 12;
                            } else {
                                break;
                            }
                            if (delta > 1000) { a = -INF_SCORE; bt = INF_SCORE; }
                        }
                        if (!stop_flag.load(std::memory_order_relaxed)) h_prev = sc;
                    }
                }
            });
        }

        init_root_acc(*main_worker, b);
        for (int c = 0; c < 2; ++c)
            for (int f = 0; f < 64; ++f)
                for (int t = 0; t < 64; ++t)
                    main_worker->history[c][f][t] = static_cast<int16_t>((main_worker->history[c][f][t] * 3) / 4);
        int prev_score = 0;
        Move prev_best = MOVE_NONE;
        int stable_iters = 0;
        // On explicit fixed movetime (opt_time_ms == 0), use the full movetime budget instead of stopping at 72%!
        double base_opt_ms = (opt_time_ms > 0) ? static_cast<double>(opt_time_ms) : 0.0;

        for (int d = 1; d <= max_depth; ++d) {
            int score = 0;
            if (d <= 3) {
                score = negamax(*main_worker, b, d, -INF_SCORE, INF_SCORE, 0, true);
            } else {
                int delta = 18;
                int alpha = std::max(-INF_SCORE, prev_score - delta);
                int beta = std::min(INF_SCORE, prev_score + delta);
                int fail_high_cnt = 0;
                while (true) {
                    int asp_d = (d >= 5) ? std::max(1, d - std::min(2, fail_high_cnt)) : d;
                    score = negamax(*main_worker, b, asp_d, alpha, beta, 0, true);
                    if (stop_flag.load(std::memory_order_relaxed)) break;
                    if (score <= alpha) {
                        beta = (alpha + beta) / 2;
                        alpha = std::max(-INF_SCORE, score - delta);
                        fail_high_cnt = 0;
                        delta = delta * 3 / 2 + 10;
                    } else if (score >= beta) {
                        beta = std::min(INF_SCORE, score + delta);
                        ++fail_high_cnt;
                        delta = delta * 3 / 2 + 10;
                    } else {
                        break;
                    }
                    if (delta > 1000) {
                        alpha = -INF_SCORE;
                        beta = INF_SCORE;
                        fail_high_cnt = 0;
                    }
                }
            }

            if (stop_flag.load(std::memory_order_relaxed) && d > 1) break;
            int eval_drop = (d > 1) ? (prev_score - score) : 0;
            prev_score = score;

            if (main_worker->root_best_move != MOVE_NONE) {
                res.best_move = main_worker->root_best_move;
            } else {
                TTData e;
                if (probe_tt(b.hash, e) && e.best_move != MOVE_NONE) {
                    res.best_move = e.best_move;
                }
            }
            if (res.best_move == prev_best && prev_best != MOVE_NONE) {
                ++stable_iters;
            } else {
                stable_iters = 0;
                prev_best = res.best_move;
            }
            res.score_cp = score;
            res.depth_reached = d;

            uint64_t total_nodes = main_worker->nodes.load(std::memory_order_relaxed);
            for (const Worker* hw : active_helpers) total_nodes += hw->nodes.load(std::memory_order_relaxed);
            res.nodes = total_nodes;
            res.elapsed_ms = elapsed_ms();
            res.pv = extract_pv(b, std::max(d, 10));
            if (res.pv.empty() && res.best_move != MOVE_NONE) {
                res.pv.push_back(res.best_move);
            }

            if (emit_uci) {
                uint64_t t_ms = std::max<uint64_t>(1, static_cast<uint64_t>(res.elapsed_ms));
                uint64_t nps = (total_nodes * 1000ULL) / t_ms;
                std::cout << "info depth " << d;
                if (std::abs(score) >= MATE_SCORE - 500) {
                    int mate_plies = MATE_SCORE - std::abs(score);
                    int mate_moves = (mate_plies + 1) / 2;
                    if (score < 0) mate_moves = -mate_moves;
                    std::cout << " score mate " << mate_moves;
                } else {
                    std::cout << " score cp " << score;
                }
                std::cout << " nodes " << total_nodes << " nps " << nps << " time " << t_ms << " pv";
                for (Move pm : res.pv) std::cout << " " << move_to_uci(pm);
                std::cout << std::endl;
            }

            if (std::abs(score) >= MATE_SCORE - 500) break;
            if (base_opt_ms > 0.0) {
                double eff_opt = base_opt_ms;
                if (opt_time_ms > 0 && d >= 6) {
                    if (eval_drop > 35 || stable_iters == 0) {
                        eff_opt = std::min<double>(time_limit_ms * 0.90, base_opt_ms * 1.45);
                    } else if (stable_iters >= 4 && std::abs(eval_drop) < 20) {
                        eff_opt = base_opt_ms * 0.70;
                    }
                }
                if (spawn_mcts && d >= 6 && mcts_total_visits.load(std::memory_order_relaxed) >= 64) {
                    int m_share = mcts_top_share.load(std::memory_order_relaxed);
                    Move m_move = static_cast<Move>(mcts_top_move.load(std::memory_order_relaxed));
                    if (m_share >= 350 && m_move != MOVE_NONE) {
                        if (m_move != res.best_move) {
                            eff_opt = std::min<double>(time_limit_ms * 0.92, std::max(eff_opt, base_opt_ms * 1.35));
                        } else if (stable_iters >= 2 && eval_drop <= 15) {
                            eff_opt = std::min(eff_opt, base_opt_ms * 0.85);
                        }
                    }
                }
                if (res.elapsed_ms >= eff_opt) break;
            }
        }

        stop_flag.store(true, std::memory_order_relaxed);
        for (auto& th : threads) {
            if (th.joinable()) th.join();
        }

        uint64_t total_nodes = main_worker->nodes.load(std::memory_order_relaxed);
        for (const Worker* hw : active_helpers) total_nodes += hw->nodes.load(std::memory_order_relaxed);
        res.nodes = total_nodes;
        res.elapsed_ms = elapsed_ms();
        return res;
    }

    int evaluate_root_move_ab(Board& b, Move m, int depth, int max_ms = 0) {
        init_root_acc(*main_worker, b);
        Undo u;
        b.make_move(m, u, &main_worker->acc_stack[1].delta);
        push_lazy_acc(*main_worker, 1, false, m);
        stop_flag.store(false, std::memory_order_relaxed);
        start_time = std::chrono::steady_clock::now();
        time_limit_ms = max_ms;
        int score = -negamax(*main_worker, b, std::max(0, std::min(8, depth - 1)), -INF_SCORE, INF_SCORE, 1, true);
        b.unmake_move(m, u);
        if (stop_flag.load(std::memory_order_relaxed)) return -INF_SCORE;
        return score;
    }

    // ---- PUCT MCTS ----
    struct MCTSNode {
        Move move = MOVE_NONE;
        int parent = -1;
        int first_child = -1;
        int num_children = 0;
        int visits = 0;
        double value_sum = 0.0;
        double prior = 0.0;
        bool expanded = false;
    };

    static double cp_to_value(int cp) {
        return std::tanh(static_cast<double>(cp) / 400.0);
    }

    static int value_to_cp(double v) {
        double clamped = std::max(-0.999, std::min(0.999, v));
        return static_cast<int>(400.0 * std::atanh(clamped));
    }

    SearchResult run_mcts_worker(Worker& mw, Board& root_board, int simulations, int movetime_ms, bool emit_uci = false, Move ab_hint = MOVE_NONE, bool obey_stop_flag = false) {
        SearchResult res;
        res.mode = "mcts";
        auto mcts_t0 = std::chrono::steady_clock::now();
        auto mcts_elapsed = [&]() -> double {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - mcts_t0).count();
        };
        uint64_t mc_nodes = 0;

        MoveList root_moves;
        root_board.generate_legal_moves(root_moves, false);
        if (root_moves.empty()) {
            res.elapsed_ms = mcts_elapsed();
            return res;
        }

        std::vector<MCTSNode> tree;
        tree.reserve(std::max(1024, simulations * 4));
        tree.push_back(MCTSNode{});

        auto expand_node = [&](int node_idx, Board& b) -> double {
            MoveList moves;
            b.generate_legal_moves(moves, false);
            if (moves.empty()) {
                tree[node_idx].expanded = true;
                return b.in_check() ? -1.0 : 0.0;
            }
            if (b.is_repetition_or_50move()) {
                tree[node_idx].expanded = true;
                return 0.0;
            }

            // Shared-TT Alpha-Beta guidance: reuse AB's deep best move & score whenever available!
            TTData ttd;
            bool has_tt = probe_tt(b.hash, ttd);
            Move tt_best = (has_tt && ttd.best_move != MOVE_NONE) ? ttd.best_move : MOVE_NONE;

            double logits[256];
            double max_l = -1e9;
            for (int i = 0; i < moves.count; ++i) {
                Move m = moves[i];
                double l = 0.0;
                if (move_is_capture(m)) {
                    l += 1.4 + 0.002 * PIECE_VALUES[move_captured(m)] - 0.0005 * PIECE_VALUES[move_piece(m)];
                }
                if (move_promo(m) != NO_PIECE) l += 2.0;
                if (move_is_castle(m)) l += 0.5;
                if (m == tt_best) l += 2.2;
                if (node_idx == 0 && ab_hint != MOVE_NONE && m == ab_hint) l += 1.8;
                logits[i] = l;
                if (l > max_l) max_l = l;
            }
            double sum_exp = 0.0;
            for (int i = 0; i < moves.count; ++i) {
                logits[i] = std::exp(logits[i] - max_l);
                sum_exp += logits[i];
            }

            int first = static_cast<int>(tree.size());
            tree[node_idx].first_child = first;
            tree[node_idx].num_children = moves.count;
            tree[node_idx].expanded = true;
            for (int i = 0; i < moves.count; ++i) {
                MCTSNode child;
                child.move = moves[i];
                child.parent = node_idx;
                child.prior = logits[i] / sum_exp;
                tree.push_back(child);
            }

            ++mc_nodes;
            if (has_tt && ttd.flag == TT_EXACT && ttd.depth >= 2) {
                return cp_to_value(ttd.score);
            }
            // QSearch-backed MCTS leaf on worker's private accumulator (100% thread-safe)
            init_root_acc(mw, b);
            int q_cp = qsearch(mw, b, -INF_SCORE, INF_SCORE, 0);
            if (obey_stop_flag && stop_flag.load(std::memory_order_relaxed)) {
                return cp_to_value(nnue.evaluate_board(b));
            }
            return cp_to_value(q_cp);
        };

        expand_node(0, root_board);

        const double c_puct = 1.4;
        for (int sim = 0; sim < simulations; ++sim) {
            if (obey_stop_flag && stop_flag.load(std::memory_order_relaxed)) break;
            if (movetime_ms > 0 && (sim & 7) == 0 && mcts_elapsed() >= movetime_ms) break;

            Board b = root_board;
            int cur = 0;
            int path[128];
            int path_len = 0;
            path[path_len++] = 0;
            Undo u;

            while (tree[cur].expanded && tree[cur].num_children > 0 && path_len < 127) {
                double sqrt_n = std::sqrt(static_cast<double>(tree[cur].visits + 1));
                int best_child = tree[cur].first_child;
                double best_score = -1e18;
                for (int i = 0; i < tree[cur].num_children; ++i) {
                    int idx = tree[cur].first_child + i;
                    const MCTSNode& ch = tree[idx];
                    double q = (ch.visits > 0) ? (ch.value_sum / ch.visits) : 0.0;
                    double u_val = c_puct * ch.prior * sqrt_n / (1.0 + ch.visits);
                    double sc = q + u_val;
                    if (sc > best_score) {
                        best_score = sc;
                        best_child = idx;
                    }
                }
                cur = best_child;
                b.make_move(tree[cur].move, u);
                path[path_len++] = cur;
            }

            double leaf_val = 0.0;
            if (!tree[cur].expanded) {
                leaf_val = expand_node(cur, b);
                if (obey_stop_flag && stop_flag.load(std::memory_order_relaxed)) break;
            } else {
                MoveList tmp;
                b.generate_legal_moves(tmp, false);
                if (tmp.empty()) leaf_val = b.in_check() ? -1.0 : 0.0;
            }

            double v = -leaf_val;
            for (int k = path_len - 1; k >= 0; --k) {
                int idx = path[k];
                tree[idx].visits += 1;
                tree[idx].value_sum += v;
                v = -v;
            }

            if (obey_stop_flag && ((sim + 1) & 31) == 0 && tree[0].num_children > 0) {
                int b_idx = tree[0].first_child;
                int b_vis = -1;
                int tot_vis = 0;
                for (int i = 0; i < tree[0].num_children; ++i) {
                    int cidx = tree[0].first_child + i;
                    tot_vis += tree[cidx].visits;
                    if (tree[cidx].visits > b_vis) {
                        b_vis = tree[cidx].visits;
                        b_idx = cidx;
                    }
                }
                if (tot_vis > 0) {
                    mcts_top_move.store(static_cast<uint32_t>(tree[b_idx].move), std::memory_order_relaxed);
                    mcts_top_share.store((b_vis * 1000) / tot_vis, std::memory_order_relaxed);
                    mcts_total_visits.store(tot_vis, std::memory_order_relaxed);
                }
            }
        }

        int best_idx = tree[0].first_child;
        int best_visits = -1;
        int total_visits = 0;
        for (int i = 0; i < tree[0].num_children; ++i) {
            int idx = tree[0].first_child + i;
            total_visits += tree[idx].visits;
            if (tree[idx].visits > best_visits) {
                best_visits = tree[idx].visits;
                best_idx = idx;
            }
        }

        res.best_move = tree[best_idx].move;
        double q = (tree[best_idx].visits > 0) ? (tree[best_idx].value_sum / tree[best_idx].visits) : 0.0;
        res.score_cp = value_to_cp(q);
        res.depth_reached = 1;
        res.nodes = mc_nodes;
        res.visit_share = (total_visits > 0) ? (static_cast<double>(best_visits) / total_visits) : 0.0;
        res.elapsed_ms = mcts_elapsed();
        res.pv = {res.best_move};

        if (emit_uci) {
            uint64_t t_ms = std::max<uint64_t>(1, static_cast<uint64_t>(res.elapsed_ms));
            std::cout << "info depth 1 score cp " << res.score_cp
                      << " nodes " << mc_nodes << " time " << t_ms
                      << " pv " << move_to_uci(res.best_move) << std::endl;
        }
        return res;
    }

    SearchResult search_mcts(Board& root_board, int simulations, int movetime_ms, bool emit_uci = true, Move ab_hint = MOVE_NONE) {
        stop_flag.store(false, std::memory_order_relaxed);
        time_limit_ms = 0;
        return run_mcts_worker(*main_worker, root_board, simulations, movetime_ms, emit_uci, ab_hint, false);
    }

    SearchResult search_consensus(Board& b, int ab_depth, int mcts_sims, int movetime_ms, bool emit_uci = true, int opt_time_ms = 0) {
        auto t0 = std::chrono::steady_clock::now();
        SearchResult ab;
        SearchResult mc;

        if (num_threads >= 2) {
            // TRUE PARALLEL CONSENSUS: Alpha-Beta gets 100% of the clock while a dedicated
            // AB-Guided Shared-TT MCTS thread explores strategic plans concurrently!
            ab = search_alphabeta(b, ab_depth, movetime_ms, emit_uci, opt_time_ms, &mc, std::max(mcts_sims, 600));
        } else {
            // Single-thread fallback: Adaptive 88% AB / 12% MCTS on quiet strategic positions
            int ab_time = (movetime_ms > 0) ? static_cast<int>(movetime_ms * 0.88) : 0;
            int mcts_time = (movetime_ms > 0) ? std::max(20, static_cast<int>(movetime_ms * 0.12)) : 0;
            int ab_opt = (opt_time_ms > 0) ? static_cast<int>(opt_time_ms * 0.90) : 0;
            ab = search_alphabeta(b, ab_depth, ab_time, emit_uci, ab_opt);
            if (ab.best_move != MOVE_NONE && ab.nodes > 1
                && std::abs(ab.score_cp) < MATE_SCORE - 500
                && !move_is_capture(ab.best_move)
                && move_promo(ab.best_move) == NO_PIECE
                && (movetime_ms == 0 || movetime_ms >= 80)) {
                mc = search_mcts(b, std::min(mcts_sims, 180), mcts_time, false, ab.best_move);
            }
        }

        SearchResult res = ab;
        res.mode = "consensus";
        res.nodes = ab.nodes + mc.nodes;
        if (ab.best_move == MOVE_NONE) return res;

        if (ab.nodes <= 1) {
            res.reason = "forced_single_move";
            return res;
        }
        if (std::abs(ab.score_cp) >= MATE_SCORE - 500
            || move_is_capture(ab.best_move)
            || move_promo(ab.best_move) != NO_PIECE) {
            res.reason = "parallel_tactical_guard";
            return res;
        }

        if (mc.best_move == MOVE_NONE || ab.best_move == mc.best_move) {
            res.reason = "parallel_consensus_agreement";
        } else if (mc.nodes < 40 || mc.visit_share < 0.45) {
            res.reason = "ab_preferred_low_mcts_conf";
        } else {
            int verify_ms = (movetime_ms > 0) ? std::max(20, movetime_ms / 10) : 0;
            int mcts_ab_cp = evaluate_root_move_ab(b, mc.best_move, std::max(2, ab.depth_reached - 1), verify_ms);
            if (mcts_ab_cp == -INF_SCORE || ab.score_cp - mcts_ab_cp > 20) {
                res.reason = "tactical_safety_guard";
            } else {
                double ab_blend = cp_to_value(ab.score_cp);
                double mc_blend = 0.65 * cp_to_value(mcts_ab_cp) + 0.35 * cp_to_value(mc.score_cp);
                if (mc_blend > ab_blend + 0.03) {
                    res.best_move = mc.best_move;
                    res.score_cp = mcts_ab_cp;
                    res.pv = {mc.best_move};
                    res.reason = "parallel_mcts_strategic_override";
                } else {
                    res.reason = "ab_preferred_blend";
                }
            }
        }

        res.elapsed_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - t0).count();
        if (emit_uci) {
            std::cout << "info string consensus reason=" << res.reason
                      << " ab=" << move_to_uci(ab.best_move) << "(" << ab.score_cp << "cp)"
                      << " mcts=" << move_to_uci(mc.best_move) << "(" << mc.score_cp << "cp)"
                      << std::endl;
        }
        return res;
    }
};

} // namespace me1
