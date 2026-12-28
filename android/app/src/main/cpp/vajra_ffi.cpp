#include "board.h"
#include "nnue.h"
#include "search.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>

#if defined(_WIN32)
#define VAJRA_EXPORT __declspec(dllexport)
#else
#define VAJRA_EXPORT __attribute__((visibility("default"))) __attribute__((used))
#endif

namespace {

using namespace me1;

std::mutex g_mutex;
std::once_flag g_engine_once;
NNUE g_nnue;
std::unique_ptr<SearchEngine> g_engine;
std::string g_loaded_path;

void init_engine_once() {
    std::call_once(g_engine_once, []() {
        g_engine = std::make_unique<SearchEngine>(g_nnue);
        g_engine->num_threads = 2;
    });
}

char* alloc_cstr(const std::string& s) {
    char* buf = static_cast<char*>(std::malloc(s.size() + 1));
    if (!buf) return nullptr;
    std::memcpy(buf, s.c_str(), s.size() + 1);
    return buf;
}

std::string move_to_uci_str(Move m) {
    if (m == MOVE_NONE) return "";
    int from = move_from(m);
    int to = move_to(m);
    int promo = move_promo(m);
    std::string s;
    s += static_cast<char>('a' + (from & 7));
    s += static_cast<char>('1' + (from >> 3));
    s += static_cast<char>('a' + (to & 7));
    s += static_cast<char>('1' + (to >> 3));
    if (promo == QUEEN) s += 'q';
    else if (promo == ROOK) s += 'r';
    else if (promo == BISHOP) s += 'b';
    else if (promo == KNIGHT) s += 'n';
    return s;
}

} // namespace

extern "C" {

VAJRA_EXPORT int vajra_init(int threads) {
    init_engine_once();
    std::lock_guard<std::mutex> lock(g_mutex);
    if (threads >= 1 && threads <= 4) {
        g_engine->num_threads = threads;
    }
    return 1;
}

VAJRA_EXPORT int vajra_load_model(const char* path) {
    init_engine_once();
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!path || path[0] == '\0') return 0;
    std::string p(path);
    if (p == g_loaded_path && g_nnue.loaded) return 1;
    bool ok = g_nnue.load(p);
    if (ok) {
        g_loaded_path = p;
        g_engine->clear_tables();
        return 1;
    }
    return 0;
}

VAJRA_EXPORT int vajra_has_nnue() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_nnue.loaded ? 1 : 0;
}

VAJRA_EXPORT void vajra_new_game() {
    init_engine_once();
    std::lock_guard<std::mutex> lock(g_mutex);
    g_engine->clear_tables();
}

VAJRA_EXPORT void vajra_stop() {
    init_engine_once();
    g_engine->stop_flag.store(true, std::memory_order_relaxed);
}

VAJRA_EXPORT void vajra_free_str(char* ptr) {
    if (ptr) std::free(ptr);
}

VAJRA_EXPORT char* vajra_search_fen(const char* fen, int movetime_ms, int max_depth) {
    init_engine_once();
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_nnue.loaded) {
        return alloc_cstr("{\"move\":\"\",\"cp\":0,\"depth\":0,\"nodes\":0,\"pv\":\"\",\"nnue\":false}");
    }
    g_engine->stop_flag.store(false, std::memory_order_relaxed);

    Board b;
    if (fen && fen[0] != '\0') b.set_fen(fen);

    int depth = (max_depth > 0 && max_depth <= 32) ? max_depth : 12;
    int ms = (movetime_ms > 0) ? movetime_ms : 250;

    SearchResult sr = g_engine->search_alphabeta(b, depth, ms, false);

    std::string best = move_to_uci_str(sr.best_move);
    std::string pv_str;
    for (size_t i = 0; i < sr.pv.size() && i < 8; ++i) {
        if (i > 0) pv_str += ' ';
        pv_str += move_to_uci_str(sr.pv[i]);
    }

    int white_cp = (b.turn == WHITE) ? sr.score_cp : -sr.score_cp;

    std::ostringstream oss;
    oss << "{\"move\":\"" << best
        << "\",\"cp\":" << white_cp
        << ",\"depth\":" << sr.depth_reached
        << ",\"nodes\":" << sr.nodes
        << ",\"pv\":\"" << pv_str
        << "\",\"nnue\":" << (g_nnue.loaded ? "true" : "false")
        << "}";
    return alloc_cstr(oss.str());
}

VAJRA_EXPORT int vajra_eval_fen(const char* fen) {
    init_engine_once();
    std::lock_guard<std::mutex> lock(g_mutex);
    Board b;
    if (fen && fen[0] != '\0') b.set_fen(fen);
    int raw = g_nnue.loaded ? g_nnue.evaluate_board(b) : 0;
    return (b.turn == WHITE) ? raw : -raw;
}

} // extern "C"
