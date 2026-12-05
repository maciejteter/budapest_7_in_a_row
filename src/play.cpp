#include "play.h"
#include "artic_point.h"
#include "logger.h"
#include "parallel.h"
#include "sides.h"

#include<sstream>
#include<fstream>
#include<string>
#include <tuple>
#include <cstring>
#include <unordered_map>


Play::Play(std::string filename, bool disproof, bool talky, Args* args_):talky(talky),tree(args_){
    player = 1;
    args = args_;

    // === Read Solution Tree ===
    Board board;
    choose_problem(board, player, args);

    read_solution(filename, tree);
    printf("Proof/disproof tree size: %zu\n", tree.states.size());
    printf("Isommap size: %zu\n", isom_map.size());
    if(!SIDE_STRAT) human_player = -1;
    else human_player = 1;
}

void deactivate_line2(Board& board, int line){
    board.white &= ~(1ULL << line);
    board.black |= (1ULL << line);
}

Board get_board(std::string board){
    std::stringstream file(board);

    Board b;
    int type;
    int trash;
    file>>b.white>>b.black>>b.score_left>>b.score_right>>type>>b.forbidden_all>>trash>>trash;
    b.node_type = (NodeType) type;
    //display(b, true);
    return b;
}

NodeType Play::choose_problem(Board& board, int& player, Args* args){
    int second = (int) args->type[2] - 48;
    std::cout<<"Initial board:\n";
    
    //display(board, true);

    return (player==1?OR:AND);
}

void Play::read_solution(std::string filename, PNS& mytree){
    Args temp_args;
    std::ifstream file(filename.c_str(), std::ifstream::in | std::ifstream::binary);
    if(file.is_open()){
        std::cout<<"\rProcessing file...: "<<filename<<"        "<<std::flush;
    }
    else{
        std::cout<<"File not found: "<<filename<<std::endl;
    }

    std::string s;
    while(file){
        //std::cout<<"www"<<std::endl;
        int pn,dn;
        Board b;
        file.read((char*) &b, sizeof(Board));
        file.read((char*) &pn, sizeof(int));
        file.read((char*) &dn, sizeof(int));
        if(mytree.get_states(b)==nullptr){

            PNSNode* node = new PNSNode(b, &temp_args);
            node->pn = pn;
            node->dn = dn;
            mytree.add_board(b, node);
        }
        else{
            //printf("Duplicated state:\n");
            //display(b, true);
        }
    }
}

int get_index(int act, Board board){
    std::vector<int> indexes(ACTION_SIZE, -1);
    int slot =0;
    board_int valids = board.get_valids_without_ondegree(PNS::heuristic.all_linesinfo);
    for(int i=0;i<ACTION_SIZE;i++){
        if(valids & (1ULL << i)){
            indexes[i]=slot;
            slot++;
        }
    }
    return indexes[act];
}

int get_action(int base_slot, Board board){
    board_int valids = board.get_valids_without_ondegree(PNS::heuristic.all_linesinfo);
    
    int slot =0;
    for(int i=0;i<ACTION_SIZE;i++){
        if(valids & (1ULL << i)){
            if(slot == base_slot) return i;
            else slot++;
        }
    }
    assert(0); // base_slot out of range
    return -1;
}

void Play::build_node2(PNSNode* base_node){
    PNS new_tree(args);
    PNSNode* node = new PNSNode(base_node->board, args);
    new_tree.extend_all(node, false);
    for(unsigned int i=0;i<node->children.size();i++){
        Node* child = node->children[i];
        if(child == nullptr) return; // Extends stops, if node is proven
        else if(child->is_inner()){
            //std::cout<<"Child extended ("<<i<<" "<<child->pn<<")\n";
            tree.extend(base_node, get_action(i,base_node->get_board()),i, false);
        }
        else{
            PNSNode* orig_child = tree.get_states(child->get_board());
            if(orig_child != nullptr){
                base_node->children[i] = orig_child;
                base_node->children[i]->pn = orig_child->pn;
                base_node->children[i]->dn = orig_child->dn;
                //display(child->get_board(), true);
            }
            else{
                //std::cout<<"Child not found ("<<i<<")\n";
            }
        }     
    }
}

void print_diff(board_int act_board, board_int last_board){
    for(int i=0;i<ACTION_SIZE;i++){
        board_int field = 1ULL << i;
        if((act_board & field ) && !(last_board & field)){
            std::cout<<i<<" ";
        }
    }
    std::cout<<std::endl;
}

void print_board(board_int board){
    for(int i=0;i<ACTION_SIZE;i++){
        if(board & (1ULL << i)) std::cout<<i<<" ";
    }
    std::cout<<std::endl;
}

void info_to_plot(const Board& board){
    std::cout<<"[DIFF] "<<board.white<<" "<<board.black<<std::endl;
    print_board(board.white);
    print_board(board.black);
}

void Play::play_with_solution_split(){
    int row,col;
    Board base_board, board;
    choose_problem(base_board, player, args); // TODO

    // === Play with solution file 4xCOL.txt ===
    PNSNode* node = new PNSNode(base_board, args);
    std::tie(board,row,col) = play_with_solution(base_board, -1, -1);
    
    // === Play with descendent file ===
    delete node;
    node = new PNSNode(board, args);
    player = get_player(node->type);

    std::cout<<"[END]\n\n\n";
    std::string filename = "data/board_sol/"+board.to_string()+".sol";
    Play::read_solution(filename, tree);        
    std::tie(board,row,col) = play_with_solution(board, row, col);

    // === Play with not saved part ===
    delete node;
    node = new PNSNode(board, args);
    player = get_player(node->type);
    tree.evaluate_node_with_PNS(node, true, false);
    play_with_solution(board, row, col);

    // TODO: save proved node...
    
}

std::tuple<Board,int,int> Play::play_with_solution(Board base_board, int row0, int col0){
    bool init = true;

    Node* act_node = new PNSNode(base_board, tree.args);
    if(talky) display(base_board, true);
    else info_to_plot(base_board);
    
    int act = -1;
    while(act_node->is_inner() || !tree.game_ended(act_node->get_board())){
        std::vector<int> color;
        act = -1;
        if(!act_node->is_inner()) build_node2((PNSNode*)act_node);
        // === Human player can choose ===
        if(player == human_player ){
            int row, col;
            std::cout<<"[RES]\n";
            if(act_node->is_inner()){
                printf("Your choices\n");
                std::vector<Board> boards;
                for(auto ch: act_node->children) boards.push_back(ch->get_board());

                display(boards, true);
                std::cin>>act;
                act_node = act_node->children[act];
            }
            else{
                if(init && row0!=-1){
                    init=false;
                    row = row0;
                    col = col0;
                }
                else std::cin>>row>>col;

                act = col*ROW+row;
                Board last_board(act_node->get_board());
                act_node = act_node->children[get_index(act, act_node->get_board())];
                if(act_node == nullptr){
                    std::cout<<"Problem...\n";
                    return std::make_tuple(last_board, row, col);
                }
            }
        }
        else{
            // === Find the next child in Solution Tree ===
            if(act_node->type == OR) act = tree.get_min_children_index(act_node, PN);
            else act = tree.get_min_children_index(act_node, DN);

            if(act == ACTION_SIZE or act == -1){
                printf("Not found next step %d\n", act);
                return std::make_tuple(act_node->get_board(), -1,-1);

                std::string filename = "data/board_sol/"+act_node->get_board().to_string()+".sol";
                tree.stats(act_node, true);
                Play::read_solution(filename, tree);
                tree.stats(act_node, true);
            }
            else{
                int true_act = act_node->is_inner() ? act : get_action(act, act_node->get_board());
                act_node = act_node->children[act];
                act = true_act;
            }
        }
        color.push_back(act);

        if(act_node->is_inner()){
            //std::cout<<"Inner node\n";
            player = get_player(act_node->type);
        }
        else{
            Board board(act_node->get_board());
            player = get_player(board.node_type);
            if(talky){
                printf("Action: %d pn: %d\n", act, (int)tree.get_states(board)->pn);
                display(board, true, color);
            }
            else info_to_plot(board);
        }
    }
    std::cout<<"[END]\n";
    
    return std::make_tuple(act_node->get_board(), -1, -1);
}

// ============================================
//       PLAY A SOLUTION FILE TO THE END
// ============================================
// --test <file>: the solver plays the attacker from the solution file, the user plays the
// defender. Unlike play_with_solution_split this needs no other file and does not stop
// where the file stops: from there on the attacker's moves come from a PN search.
//
// A file may be cut on purpose. A record with the leaf mark (byte 25 set to 1, which is
// padding of Board) is not continued in the file: the solver's search proves it. See
// test/verify.cpp, which checks a whole file; here only the positions of one game are used.
namespace{
    // How a record is covered
    enum {NOT_KNOWN = -1, NOT_COVERED = 0, BY_LEAF_MARK = 1, BY_FILE_OR_SEARCH = 2};
    struct SolutionRecord{
        bool leaf;
        int covered;
    };
    typedef std::unordered_map<Board, SolutionRecord, Board_Hash> Solution;

    // Does the file hold an attacker strategy from b, leaf marks taken for granted?
    bool covered(const Board& b, Solution& sol){
        const std::vector<Line_info>& lines = PNS::heuristic.all_linesinfo;
        if(b.white_win(lines)) return true;
        auto it = sol.find(b);
        if(it == sol.end()) return false;
        if(it->second.covered != NOT_KNOWN) return it->second.covered != NOT_COVERED;

        bool leaf = it->second.leaf;
        bool ok = false;
        board_int valids = b.get_valids_without_ondegree(lines);
        if(b.node_type == OR){
            for(int i=0;i<ACTION_SIZE && !ok;i++){
                if(!(valids & (1ULL << i))) continue;
                Board child(b, i, 1);
                PNS::simplify_board(child);
                ok = covered(child, sol);
            }
        }
        else{
            ok = !b.heuristic_stop(lines) && valids != 0;
            for(int i=0;i<ACTION_SIZE && ok;i++){
                if(!(valids & (1ULL << i))) continue;
                Board child(b, i, -1);
                PNS::simplify_board(child);
                ok = covered(child, sol);
            }
        }
        sol.find(b)->second.covered = ok ? BY_FILE_OR_SEARCH : (leaf ? BY_LEAF_MARK : NOT_COVERED);
        return ok || leaf;
    }

    // The attacker's move in b: a win on the board if there is one, else a covered child
    int covered_move(const Board& b, Solution& sol){
        const std::vector<Line_info>& lines = PNS::heuristic.all_linesinfo;
        board_int valids = b.get_valids_without_ondegree(lines);
        int found = -1;
        for(int i=0;i<ACTION_SIZE;i++){
            if(!(valids & (1ULL << i))) continue;
            Board child(b, i, 1);
            PNS::simplify_board(child);
            if(child.white_win(lines)) return i;
            if(found == -1 && covered(child, sol)) found = i;
        }
        return found;
    }
}

void Play::play_solution_file(std::string filename, Args* args){
    const std::vector<Line_info>& lines = PNS::heuristic.all_linesinfo;
    const int leaf_limit = 400000;    // states of the search of a leaf record, as in VERIFY
    const int search_limit = 5000000; // states of a search anywhere else

    // === Read the records ===
    Solution sol;
    std::ifstream file(filename.c_str(), std::ifstream::in | std::ifstream::binary);
    if(!file.is_open()){
        std::cout<<"File not found: "<<filename<<std::endl;
        return;
    }
    char buf[sizeof(Board)+2*sizeof(int)];
    while(file.read(buf, sizeof(buf))){
        Board b;
        int pn;
        memcpy((void*) &b, buf, sizeof(Board));
        memcpy(&pn, buf+sizeof(Board), sizeof(int));
        if(pn != 0) continue;
        bool leaf = (buf[25] == 1);
        auto it = sol.find(b);
        if(it == sol.end()) sol[b] = {leaf, NOT_KNOWN};
        else if(leaf) it->second.leaf = true;
    }
    printf("Solution file %s: %zu records\n", filename.c_str(), sol.size());

    Board board;
    if(!covered(board, sol)){
        printf("The file holds no strategy from the empty board. Was it made for this board (%dx%d) and this 2-line configuration?\n", ROW, COL);
        return;
    }
    std::cout<<"You are the defender (x), the solver plays the attacker (o) from the file.\n";
    std::cout<<"Enter a move as: row col. The board shown is the solver's simplified board:\n";
    std::cout<<"forced replies are played at once, and cells that can no longer be part of a\n";
    std::cout<<"line are shown as x, stones on them included.\n";
    display(board, true);

    // The solver's PN search on b alone; the positions of a proof are kept as covered
    auto prove = [&sol, args](const Board& b, int limit){
        std::cout<<"The file stops here, searching... "<<std::flush;
        PNS search(args);
        PNSNode* node = new PNSNode(b, args);
        search.init_PN_search(node);
        while(node->pn*node->dn != 0 && search.total_state_size < limit){
            search.PN_search(node, false);
        }
        printf("%d states\n", search.total_state_size);
        if(node->pn != 0) return false;
        for(auto& state: search.states){
            if(state.second->pn == 0) sol[state.second->get_board()] = {true, BY_FILE_OR_SEARCH};
        }
        return true;
    };

    // === Play ===
    while(!PNS::game_ended(board)){
        int act = -1;
        if(board.node_type == OR){
            // A leaf record is proven before the attacker steps onto it. One that the search
            // does not prove is dropped and the next covered move is tried: a file made for
            // another version of the solver can hold such records.
            while((act = covered_move(board, sol)) != -1){
                Board child(board, act, 1);
                PNS::simplify_board(child);
                auto it = sol.find(child);
                if(it == sol.end() || it->second.covered != BY_LEAF_MARK) break;
                if(prove(child, leaf_limit)) break;
                sol.find(child)->second.covered = NOT_COVERED;
            }
            if(act == -1){
                // Not covered by the file (any more): the last resort is a search from here
                if(prove(board, search_limit)) act = covered_move(board, sol);
                if(act == -1){
                    std::cout<<"The search did not prove this position.\n";
                    return;
                }
            }
            printf("Attacker: %d %d\n", act%ROW, act/ROW);
        }
        else{
            board_int valids = board.get_valids_without_ondegree(lines);
            while(act == -1){
                std::cout<<"Your move (row col, q to quit): "<<std::flush;
                std::string line;
                if(!std::getline(std::cin, line) || line.find('q') != std::string::npos) return;
                std::stringstream input(line);
                int row, col;
                if(!(input>>row>>col) || row < 0 || row >= (int)ROW || col < 0 || col >= (int)COL){
                    printf("Two numbers please: row (0-%d) and column (0-%d).\n", ROW-1, COL-1);
                }
                else if(!(valids & (1ULL << (col*ROW+row)))){
                    std::cout<<"Not a move here: the cell is taken, or no line through it is still open.\n";
                }
                else act = col*ROW+row;
            }
            printf("Defender: %d %d\n", act%ROW, act/ROW);
        }

        Board next(board, act, get_player(board.node_type));
        PNS::simplify_board(next);
        display(next, true, {act});
        board = next;
    }
    if(board.white_win(lines)) std::cout<<"[END] The attacker has completed a line.\n";
    else std::cout<<"[END]\n";
}
