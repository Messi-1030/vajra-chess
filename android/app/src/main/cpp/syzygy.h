#pragma once
#include "board.h"
#include <string>

#ifndef TB_LOSS
#define TB_LOSS 0
#define TB_BLESSED_LOSS 1
#define TB_DRAW 2
#define TB_CURSED_WIN 3
#define TB_WIN 4
#endif

namespace me1 {

constexpr int TB_WIN_SCORE = 18500;
constexpr int TB_ROOT_WIN_SCORE = 19000;

struct SyzygyTB {
    bool initialized = false;
    unsigned max_pieces = 0;
    int probe_depth = 1;
    int probe_limit = 5;

    bool init(const std::string&) {
        initialized = false;
        max_pieces = 0;
        return false;
    }

    inline bool can_probe_wdl(const Board&) const { return false; }
    inline bool probe_wdl(const Board&, int, int&, int* = nullptr) const { return false; }
    inline bool probe_root(Board&, Move&, int&, int&, int&) const { return false; }
};

} // namespace me1
