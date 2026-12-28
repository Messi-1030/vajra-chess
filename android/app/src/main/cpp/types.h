#pragma once

#include <cstdint>
#include <string>

namespace me1 {

using U64 = uint64_t;

constexpr int WHITE = 0;
constexpr int BLACK = 1;

constexpr int PAWN = 0;
constexpr int KNIGHT = 1;
constexpr int BISHOP = 2;
constexpr int ROOK = 3;
constexpr int QUEEN = 4;
constexpr int KING = 5;
constexpr int NO_PIECE = 6;

constexpr int CASTLE_WK = 1;
constexpr int CASTLE_WQ = 2;
constexpr int CASTLE_BK = 4;
constexpr int CASTLE_BQ = 8;

constexpr int PIECE_VALUES[7] = {100, 320, 330, 500, 900, 20000, 0};

inline int file_of(int sq) { return sq & 7; }
inline int rank_of(int sq) { return sq >> 3; }
inline int make_sq(int file, int rank) { return (rank << 3) | file; }
inline int opp_color(int c) { return c ^ 1; }

// Move encoding (32-bit):
// bits  0..5 : from (0..63)
// bits  6..11: to   (0..63)
// bits 12..14: moving piece (0..5)
// bits 15..17: captured piece (0..6, 6=NO_PIECE)
// bits 18..20: promotion piece (0..6, 6=NO_PIECE)
// bit  21    : is_capture
// bit  22    : is_ep
// bit  23    : is_castle
// bit  24    : is_double_push
using Move = uint32_t;
constexpr Move MOVE_NONE = 0;

inline Move encode_move(int from, int to, int piece, int cap = NO_PIECE, int promo = NO_PIECE,
                        bool is_cap = false, bool is_ep = false, bool is_castle = false,
                        bool is_double = false) {
    return (uint32_t(from) & 63u)
         | ((uint32_t(to) & 63u) << 6)
         | ((uint32_t(piece) & 7u) << 12)
         | ((uint32_t(cap) & 7u) << 15)
         | ((uint32_t(promo) & 7u) << 18)
         | (uint32_t(is_cap ? 1u : 0u) << 21)
         | (uint32_t(is_ep ? 1u : 0u) << 22)
         | (uint32_t(is_castle ? 1u : 0u) << 23)
         | (uint32_t(is_double ? 1u : 0u) << 24);
}

inline int move_from(Move m) { return int(m & 63u); }
inline int move_to(Move m) { return int((m >> 6) & 63u); }
inline int move_piece(Move m) { return int((m >> 12) & 7u); }
inline int move_captured(Move m) { return int((m >> 15) & 7u); }
inline int move_promo(Move m) { return int((m >> 18) & 7u); }
inline bool move_is_capture(Move m) { return ((m >> 21) & 1u) != 0; }
inline bool move_is_ep(Move m) { return ((m >> 22) & 1u) != 0; }
inline bool move_is_castle(Move m) { return ((m >> 23) & 1u) != 0; }
inline bool move_is_double_push(Move m) { return ((m >> 24) & 1u) != 0; }

inline std::string sq_to_str(int sq) {
    std::string s;
    s.push_back(char('a' + file_of(sq)));
    s.push_back(char('1' + rank_of(sq)));
    return s;
}

inline std::string move_to_uci(Move m) {
    if (m == MOVE_NONE) return "0000";
    std::string s = sq_to_str(move_from(m)) + sq_to_str(move_to(m));
    int pr = move_promo(m);
    if (pr != NO_PIECE) {
        static const char promo_chars[6] = {'p', 'n', 'b', 'r', 'q', 'k'};
        s.push_back(promo_chars[pr]);
    }
    return s;
}

struct PieceChange {
    int sq;
    int ptype;
    int color;
};

struct MoveDelta {
    PieceChange removed[4];
    int num_removed = 0;
    PieceChange added[4];
    int num_added = 0;
    bool wk_moved = false;
    bool bk_moved = false;
    int wk_sq = 4;
    int bk_sq = 60;
};

struct Undo {
    int castle_rights;
    int ep_sq;
    int halfmove_clock;
    U64 hash;
};


struct MoveList {
    Move moves[256];
    int count = 0;
    inline void clear() { count = 0; }
    inline void push_back(Move m) { moves[count++] = m; }
    inline bool empty() const { return count == 0; }
    inline int size() const { return count; }
    inline Move& operator[](int i) { return moves[i]; }
    inline const Move& operator[](int i) const { return moves[i]; }
    inline Move* begin() { return moves; }
    inline Move* end() { return moves + count; }
    inline const Move* begin() const { return moves; }
    inline const Move* end() const { return moves + count; }
};

} // namespace me1
