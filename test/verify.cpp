// Checker for solution files: is the file a complete attacker (white, OR) strategy from the
// empty board?
//
// Nothing of the game is re-implemented here: the board, the lines, the simplification, the
// move generator and the search are the solver's own. A file is a sequence of 48-byte
// records as written by Logger::log_solution_min (the Board, then pn and dn). It is accepted
// when, starting from the empty board, every position reached is one of
//   - an attacker win on the board (Board::white_win);
//   - an inner record: a record with proof number 0 that has
//       at an attacker (OR) node: at least one move whose child is accepted,
//       at a defender (AND) node: every move's child accepted;
//   - a leaf record: a record with proof number 0 and the leaf mark that the solver's own PN
//     search proves, started on that position alone with an empty table and stopped after a
//     budget of states (-budget, 400,000 by default). A file is cut at its leaf records:
//     what is below them is left to the search, which keeps files small.
// Children are built exactly as PNS::extend builds them: Board(parent, action, player), then
// PNS::simplify_board. The moves are Board::get_valids_without_ondegree, as in
// PNS::extend_all. Records are never trusted: a record that is in the file but has neither
// the children it needs nor a proof by search is passed over, and the file fails if no
// strategy is left without it.
//
// The leaf mark is byte 25 of a record set to 1. That byte is padding of Board (after
// node_type), so the solver itself reads marked files like any other. A file without marks,
// such as one written by --log with a large LOG_CUT_DEPTH, is checked without any search.
//
// The board size and the 2-line configuration are compile-time settings (COL in
// include/common.h, DIFFERENT_CORNER in src/heuristic.cpp) and must match the file.
//
// Usage: VERIFY [-budget <states>] <solution file> [more files...]     exit code 0 = accepted
#include "common.h"
#include "board.h"
#include "PNS.h"
#include "logger.h"
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>

Args::Args(int, char**) {}
Heuristic PNS::heuristic(ROW, COL);
Logger* PNS::logger;
Licit PNS::licit;
board_int Board::base_forbidden = PNS::heuristic.forbidden_all;

static const int RECORD_SIZE = sizeof(Board) + 2 * sizeof(int);
static const int LEAF_MARK_BYTE = 25;

enum { UNKNOWN = 0, OK = 1, BAD = 2 };
struct Rec { bool proven; bool leaf; unsigned char state; };
static std::unordered_map<Board, Rec, Board_Hash> recs;
static std::unordered_map<Board, unsigned char, Board_Hash> terminal_seen;
static Args args;
static long budget = 400000;
static unsigned long long n_or = 0, n_and = 0, n_term = 0, n_missing = 0, n_unproven = 0,
                          n_or_fail = 0, n_and_fail = 0, edges = 0,
                          n_leaf = 0, n_leaf_fail = 0, leaf_states = 0, leaf_states_max = 0;
static int first_fail_printed = 0;

// The first few failures, printed only if the file is rejected: a file may hold records that
// lead nowhere (they are tried and passed over) and still be a complete strategy.
static std::string fail_text;
static void show(const Board& b, const char* why) {
    if (first_fail_printed >= 5) return;
    first_fail_printed++;
    fail_text += std::string("FAIL: ") + why + " (" + (b.node_type == OR ? "attacker" : "defender")
               + " to move) white=" + std::to_string(b.white) + " black=" + std::to_string(b.black) + "\n";
    for (unsigned r = 0; r < ROW; r++) {
        for (unsigned c = 0; c < COL; c++) {
            board_int bit = 1ULL << (c * ROW + r);
            fail_text += ((b.white & bit) ? 'o' : (b.black & bit) ? 'x' : '.');
        }
        fail_text += "\n";
    }
}

// The solver's PN search on b alone: a new tree, at most `budget` states.
static bool proven_by_search(const Board& b) {
    PNS tree(&args);
    PNSNode* node = new PNSNode(b, &args);   // owned by the tree from here on
    tree.init_PN_search(node);
    while (node->pn * node->dn != 0 && tree.total_state_size < budget) tree.PN_search(node, false);
    unsigned long long states = tree.total_state_size;
    leaf_states += states;
    if (states > leaf_states_max) leaf_states_max = states;
    return node->pn == 0;
}

static bool check(const Board& b) {
    const std::vector<Line_info>& lines = PNS::heuristic.all_linesinfo;
    if (b.white_win(lines)) {
        if (terminal_seen.emplace(b, 1).second) n_term++;
        return true;
    }
    auto it = recs.find(b);
    if (it == recs.end()) { n_missing++; show(b, "position not in the file"); return false; }
    if (it->second.state != UNKNOWN) return it->second.state == OK;
    if (!it->second.proven) { n_unproven++; show(b, "record without proof number 0");
                              it->second.state = BAD; return false; }
    if (it->second.leaf) {
        n_leaf++;
        if (n_leaf % 2000 == 0)
            std::cerr << "... " << n_leaf << " leaf records searched, " << leaf_states << " states" << std::endl;
        if (proven_by_search(b)) { recs.find(b)->second.state = OK; return true; }
        n_leaf_fail++;
        show(b, "leaf record that the search does not prove within the budget");
        // Not final: the file may still continue this position with records (below).
    }
    bool ok;
    board_int valids = b.get_valids_without_ondegree(lines);
    if (b.node_type == AND) {
        n_and++;
        ok = !b.heuristic_stop(lines) && valids != 0;
        for (unsigned a = 0; ok && a < ACTION_SIZE; a++) {
            if (!(valids & (1ULL << a))) continue;
            Board child(b, a, -1);
            PNS::simplify_board(child);
            edges++;
            if (!check(child)) ok = false;
        }
        if (!ok) { n_and_fail++; show(b, "defender node with a reply that is not covered"); }
    } else {
        n_or++;
        ok = false;
        for (unsigned a = 0; !ok && a < ACTION_SIZE; a++) {
            if (!(valids & (1ULL << a))) continue;
            Board child(b, a, 1);
            PNS::simplify_board(child);
            // Only children that are wins on the board or proven records are candidates.
            if (!child.white_win(lines)) {
                auto c = recs.find(child);
                if (c == recs.end() || !c->second.proven) continue;
            }
            edges++;
            if (check(child)) ok = true;
        }
        if (!ok) { n_or_fail++; show(b, "attacker node without a covered move"); }
    }
    recs.find(b)->second.state = ok ? OK : BAD;
    return ok;
}

int main(int argc, char* argv[]) {
    int first_file = 1;
    if (argc >= 3 && std::string(argv[1]) == "-budget") { budget = std::stol(argv[2]); first_file = 3; }
    if (argc <= first_file) {
        std::cout << "usage: VERIFY [-budget <states>] <solution file>...\n";
        return 2;
    }
    static_assert(sizeof(Board) == 40, "record layout");
    args.talky = false;
    PNS::logger = new Logger();
    unsigned long long read = 0, leaves = 0;
    for (int i = first_file; i < argc; i++) {
        std::ifstream f(argv[i], std::ifstream::in | std::ifstream::binary);
        if (!f.is_open()) { std::cout << "cannot open " << argv[i] << "\n"; return 2; }
        char buf[RECORD_SIZE];
        while (f.read(buf, sizeof(buf))) {
            Board b; int pn;
            std::memcpy((void*)&b, buf, sizeof(Board));
            std::memcpy(&pn, buf + sizeof(Board), sizeof(int));
            bool leaf = buf[LEAF_MARK_BYTE] == 1;
            read++;
            auto it = recs.find(b);
            if (it == recs.end()) { recs.emplace(b, Rec{pn == 0, leaf, UNKNOWN}); leaves += leaf; }
            else {
                if (pn == 0) it->second.proven = true;
                if (leaf && !it->second.leaf) { it->second.leaf = true; leaves++; }
            }
        }
    }
    std::cout << "board " << ROW << " x " << COL << ", lines " << PNS::heuristic.all_linesinfo.size()
              << ", records read " << read << ", distinct " << recs.size()
              << ", leaf records " << leaves << std::endl;
    Board root;
    bool ok = check(root);
    unsigned long long used = 0;
    for (auto& p : recs) if (p.second.state == OK) used++;
    std::cout << "attacker nodes " << n_or << ", defender nodes " << n_and << ", wins on the board "
              << n_term << ", moves followed " << edges << ", records used " << used
              << " of " << recs.size() << "\n";
    std::cout << "leaf records proven by the solver's search: " << n_leaf - n_leaf_fail << ", states searched "
              << leaf_states << ", largest search " << leaf_states_max << " (budget " << budget << ")\n";
    if (ok) {
        std::cout << "records tried and passed over (not part of the strategy): "
                  << n_or_fail + n_and_fail + n_unproven << "\n";
    } else {
        std::cout << fail_text;
        std::cout << "missing positions " << n_missing << ", unproven records " << n_unproven
                  << ", leaf records not proven by the search " << n_leaf_fail
                  << ", failed nodes with the attacker to move " << n_or_fail << ", with the defender to move "
                  << n_and_fail << "\n";
    }
    std::cout << (ok ? "RESULT: ACCEPTED (complete attacker strategy from the empty board)"
                     : "RESULT: REJECTED") << std::endl;
    return ok ? 0 : 1;
}
