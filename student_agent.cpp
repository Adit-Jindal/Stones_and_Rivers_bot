// student_agent.cpp
// Modular C++ implementation in a single file, with pybind11 bindings at the end.

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <string>
#include <vector>
#include <map>
#include <random>
#include <optional>
#include <algorithm>
#include <queue>
#include <unordered_set>

namespace py = pybind11;

// ----------------------------- Types -----------------------------
using Cell = std::map<std::string, std::string>;
using Board = std::vector<std::vector<Cell>>;

struct Move {
    std::string action;           // "move" | "push" | "flip" | "rotate"
    std::vector<int> from;        // [x,y]
    std::vector<int> to;          // [x,y] (for move & push target)
    std::vector<int> pushed_to;   // [x,y] (only for push)
    std::string orientation;      // "horizontal"|"vertical" (flip stone->river)
};

// ----------------------------- Utils -----------------------------
namespace util {

inline bool in_bounds(int x, int y, int rows, int cols) {
    return (0 <= x && x < cols && 0 <= y && y < rows);
}

inline std::string get_or(const Cell& c, const std::string& k, const std::string& def="") {
    auto it = c.find(k);
    return (it == c.end() ? def : it->second);
}

inline bool is_empty(const Cell& c) { return c.empty(); }

inline int top_score_row() { return 2; }
inline int bottom_score_row(int rows) { return rows - 3; }

inline std::vector<int> score_cols_for(int cols) {
    int w = 4;
    int start = std::max(0, (cols - w) / 2);
    std::vector<int> v;
    for (int i=0;i<w;i++) v.push_back(start+i);
    return v;
}

inline std::string opponent_of(const std::string& p) {
    return (p=="circle" ? "square" : "circle");
}

inline bool is_opponent_score_cell(int x,int y,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
    if (player=="circle") {
        return (y==bottom_score_row(rows)) && (std::find(score_cols.begin(), score_cols.end(), x)!=score_cols.end());
    } else {
        return (y==top_score_row()) && (std::find(score_cols.begin(), score_cols.end(), x)!=score_cols.end());
    }
}

inline bool is_own_score_cell(int x,int y,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
    if (player=="circle") {
        return (y==top_score_row()) && (std::find(score_cols.begin(), score_cols.end(), x)!=score_cols.end());
    } else {
        return (y==bottom_score_row(rows)) && (std::find(score_cols.begin(), score_cols.end(), x)!=score_cols.end());
    }
}

} // namespace util

// ----------------------------- River Flow -----------------------------
namespace flow {

// BFS-ish river flow following Python’s river_path_destinations().
inline std::vector<std::pair<int,int>> river_path_destinations(
    const Board& board, int rx, int ry, int sx, int sy,
    const std::string& player, int rows, int cols, const std::vector<int>& score_cols)
{
    std::vector<std::pair<int,int>> destinations;
    if (!util::in_bounds(rx,ry,rows,cols) || !util::in_bounds(sx,sy,rows,cols)) return destinations;

    const Cell& river_piece = board[ry][rx];
    const Cell& stone_piece = board[sy][sx];

    if (util::is_empty(river_piece) || util::is_empty(stone_piece)) return destinations;
    if (util::get_or(river_piece,"side")=="river" && util::get_or(stone_piece,"side")=="river") return destinations;

    std::queue<std::tuple<int,int,int,int>> q; // x,y,flow_dx,flow_dy
    int init_dx = rx - sx, init_dy = ry - sy;
    q.emplace(rx,ry,init_dx,init_dy);

    struct Key { int x,y,dx,dy; };
    struct KeyHash { size_t operator()(Key const& k) const {
        return (k.x*73856093) ^ (k.y*19349663) ^ ((k.dx+2)*83492791) ^ ((k.dy+2)*2654435761);
    }};
    struct KeyEq { bool operator()(Key const& a, Key const& b) const {
        return a.x==b.x && a.y==b.y && a.dx==b.dx && a.dy==b.dy;
    }};
    std::unordered_set<Key,KeyHash,KeyEq> visited;

    auto add_unique = [&](int x,int y){
        if (std::find(destinations.begin(), destinations.end(), std::make_pair(x,y))==destinations.end()){
            destinations.emplace_back(x,y);
        }
    };

    while(!q.empty()){
        auto [x,y,fdx,fdy] = q.front(); q.pop();
        if (!util::in_bounds(x,y,rows,cols)) continue;

        Key key{x,y,fdx,fdy};
        if (visited.count(key)) continue;
        visited.insert(key);

        const Cell& cell = board[y][x];
        if (util::get_or(cell,"side")!="river") continue;

        std::vector<std::pair<int,int>> allowed;
        if (util::get_or(cell,"orientation")=="horizontal") allowed = {{1,0},{-1,0}};
        else allowed = {{0,1},{0,-1}};

        std::vector<std::pair<int,int>> dirs_to_follow;
        if (std::find(allowed.begin(), allowed.end(), std::make_pair(fdx,fdy))!=allowed.end()) {
            dirs_to_follow = {{fdx,fdy}};
        } else {
            dirs_to_follow = allowed; // turn
        }

        for (auto [dx,dy] : dirs_to_follow) {
            int nx = x+dx, ny = y+dy;
            while (util::in_bounds(nx,ny,rows,cols)) {
                if (util::is_opponent_score_cell(nx,ny,player,rows,cols,score_cols)) break;

                const Cell& nxt = board[ny][nx];

                if (util::is_empty(nxt)) {
                    add_unique(nx,ny);
                    nx += dx; ny += dy;
                    continue;
                }

                if (nx==sx && ny==sy) { // can pass over start
                    nx += dx; ny += dy;
                    continue;
                }

                if (util::get_or(nxt,"side")=="river") {
                    q.emplace(nx,ny,dx,dy);
                    break; // continue from that river
                }
                // stone blocks
                break;
            }
        }
    }
    return destinations;
}

} // namespace flow

// ----------------------------- Move Generation -----------------------------
namespace gen {

inline std::vector<Move> get_step_moves(const Board& board,int x,int y,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
    std::vector<Move> moves;
    const Cell& piece = board[y][x];
    if (util::is_empty(piece) || util::get_or(piece,"owner")!=player) return moves;

    const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};
    for (auto [dx,dy] : dirs){
        int nx = x+dx, ny = y+dy;
        if (!util::in_bounds(nx,ny,rows,cols)) continue;
        if (util::is_opponent_score_cell(nx,ny,player,rows,cols,score_cols)) continue;
        if (util::is_empty(board[ny][nx])) {
            moves.push_back({"move",{x,y},{nx,ny},{}, ""});
        }
    }
    return moves;
}

inline std::vector<Move> get_river_flow_moves(const Board& board,int x,int y,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
    std::vector<Move> moves;
    const Cell& piece = board[y][x];
    if (util::is_empty(piece) || util::get_or(piece,"owner")!=player) return moves;

    const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};
    if (util::get_or(piece,"side")=="stone"){
        for (auto [dx,dy] : dirs){
            int rx=x+dx, ry=y+dy;
            if (!util::in_bounds(rx,ry,rows,cols)) continue;
            const Cell& n = board[ry][rx];
            if (!util::is_empty(n) && util::get_or(n,"side")=="river"){
                auto cells = flow::river_path_destinations(board,rx,ry,x,y,player,rows,cols,score_cols);
                for (auto [tx,ty] : cells){
                    moves.push_back({"move",{x,y},{tx,ty},{}, ""});
                }
            }
        }
    } else { // river piece flowing via adjacent rivers
        for (auto [dx,dy] : dirs){
            int rx=x+dx, ry=y+dy;
            if (!util::in_bounds(rx,ry,rows,cols)) continue;
            const Cell& n = board[ry][rx];
            if (!util::is_empty(n) && util::get_or(n,"side")=="river"){
                auto cells = flow::river_path_destinations(board,rx,ry,x,y,player,rows,cols,score_cols);
                for (auto [tx,ty] : cells){
                    moves.push_back({"move",{x,y},{tx,ty},{}, ""});
                }
            }
        }
    }
    return moves;
}

inline std::vector<Move> get_stone_push_moves(const Board& board,int x,int y,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
    std::vector<Move> moves;
    const Cell& piece = board[y][x];
    if (util::is_empty(piece) || util::get_or(piece,"owner")!=player || util::get_or(piece,"side")!="stone") return moves;

    const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};
    for (auto [dx,dy] : dirs){
        int nx=x+dx, ny=y+dy;
        if (!util::in_bounds(nx,ny,rows,cols)) continue;
        const Cell& target = board[ny][nx];
        if (util::is_empty(target)) continue;

        int px=nx+dx, py=ny+dy;
        if (!util::in_bounds(px,py,rows,cols)) continue;

        if (util::is_empty(board[py][px])) {
            // opp piece push: ensure not pushing into own scoring
            if (util::get_or(target,"owner")!=player && !util::is_own_score_cell(px,py,player,rows,cols,score_cols)) {
                moves.push_back({"push",{x,y},{nx,ny},{px,py}, ""});
            }
            // own piece push (allowed here) not into opponent score
            if (util::get_or(target,"owner")==player && !util::is_opponent_score_cell(px,py,player,rows,cols,score_cols)){
                moves.push_back({"push",{x,y},{nx,ny},{px,py}, ""});
            }
        }
    }
    return moves;
}

inline std::vector<Move> get_river_push_moves(const Board& board,int x,int y,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
    std::vector<Move> moves;
    const Cell& piece = board[y][x];
    if (util::is_empty(piece) || util::get_or(piece,"owner")!=player || util::get_or(piece,"side")!="river") return moves;

    const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};
    for (auto [dx,dy] : dirs){
        int nx=x+dx, ny=y+dy;
        if (!util::in_bounds(nx,ny,rows,cols)) continue;
        // Use river path destinations starting from that neighbor river entry
        auto cells = flow::river_path_destinations(board,nx,ny,x,y,player,rows,cols,score_cols);
        for (auto [tx,ty] : cells){
            moves.push_back({"push",{x,y},{nx,ny},{tx,ty}, ""});
        }
    }
    return moves;
}

inline std::vector<Move> get_stone_flip_moves(const Board& board,int x,int y,const std::string& player){
    std::vector<Move> moves;
    const Cell& piece = board[y][x];
    if (util::is_empty(piece) || util::get_or(piece,"owner")!=player || util::get_or(piece,"side")!="stone") return moves;
    moves.push_back({"flip",{x,y},{},{}, "vertical"});
    moves.push_back({"flip",{x,y},{},{}, "horizontal"});
    return moves;
}

inline std::vector<Move> get_river_transform_moves(const Board& board,int x,int y,const std::string& player){
    std::vector<Move> moves;
    const Cell& piece = board[y][x];
    if (util::is_empty(piece) || util::get_or(piece,"owner")!=player || util::get_or(piece,"side")!="river") return moves;
    moves.push_back({"flip",{x,y},{},{}, ""}); // river -> stone
    moves.push_back({"rotate",{x,y},{},{}, ""});
    return moves;
}

inline std::vector<Move> get_valid_moves_for_piece(const Board& board,int x,int y,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
    std::vector<Move> moves;
    const Cell& piece = board[y][x];
    if (util::is_empty(piece) || util::get_or(piece,"owner")!=player) return moves;

    // Modular aggregation
    auto a = get_step_moves(board,x,y,player,rows,cols,score_cols);
    moves.insert(moves.end(), a.begin(), a.end());

    auto b = get_river_flow_moves(board,x,y,player,rows,cols,score_cols);
    moves.insert(moves.end(), b.begin(), b.end());

    auto c = get_stone_push_moves(board,x,y,player,rows,cols,score_cols);
    moves.insert(moves.end(), c.begin(), c.end());

    auto d = get_river_push_moves(board,x,y,player,rows,cols,score_cols);
    moves.insert(moves.end(), d.begin(), d.end());

    auto e = get_stone_flip_moves(board,x,y,player);
    moves.insert(moves.end(), e.begin(), e.end());

    auto f = get_river_transform_moves(board,x,y,player);
    moves.insert(moves.end(), f.begin(), f.end());

    return moves;
}

inline std::vector<Move> generate_all_moves(const Board& board,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
    std::vector<Move> all;
    for (int y=0;y<rows;y++){
        for (int x=0;x<cols;x++){
            const Cell& piece = board[y][x];
            if (!util::is_empty(piece) && util::get_or(piece,"owner")==player){
                auto v = get_valid_moves_for_piece(board,x,y,player,rows,cols,score_cols);
                all.insert(all.end(), v.begin(), v.end());
            }
        }
    }
    return all;
}

} // namespace gen

// ----------------------------- Simulation -----------------------------
namespace sim {

// Apply a move onto a board copy. Return success + new board.
inline std::pair<bool, Board> apply_move(const Board& board, const Move& mv, const std::string& player, int rows, int cols, const std::vector<int>& score_cols){
    Board B = board;

    auto get = [&](int x,int y)->Cell& { return B[y][x]; };

    auto safe_get = [&](int x,int y)->const Cell& { return board[y][x]; };

    if (mv.action=="move"){
        int fx=mv.from[0], fy=mv.from[1];
        int tx=mv.to[0], ty=mv.to[1];
        if (!util::in_bounds(fx,fy,rows,cols) || !util::in_bounds(tx,ty,rows,cols)) return {false,board};
        const Cell& c = safe_get(fx,fy);
        if (util::is_empty(c)) return {false,board};
        // basic legality assumed from generator
        get(tx,ty) = c;
        get(fx,fy).clear();
        return {true, B};
    }

    if (mv.action=="push"){
        int fx=mv.from[0], fy=mv.from[1];
        int tx=mv.to[0], ty=mv.to[1];
        int px=mv.pushed_to[0], py=mv.pushed_to[1];
        if (!util::in_bounds(fx,fy,rows,cols) || !util::in_bounds(tx,ty,rows,cols) || !util::in_bounds(px,py,rows,cols)) return {false,board};
        const Cell& pusher = safe_get(fx,fy);
        const Cell& target = safe_get(tx,ty);
        if (util::is_empty(pusher) || util::is_empty(target)) return {false,board};
        if (!util::is_empty(safe_get(px,py))) return {false,board};
        // move target
        get(px,py) = target;
        // move pusher into target cell
        get(tx,ty) = pusher;
        // clear from
        get(fx,fy).clear();
        return {true,B};
    }

    if (mv.action=="flip"){
        int fx=mv.from[0], fy=mv.from[1];
        if (!util::in_bounds(fx,fy,rows,cols)) return {false,board};
        Cell& c = get(fx,fy);
        if (util::is_empty(c)) return {false,board};
        std::string side = util::get_or(c,"side");
        if (side=="stone"){
            // stone -> river with provided orientation
            std::string ori = mv.orientation.empty() ? "horizontal" : mv.orientation;
            c["side"] = "river";
            c["orientation"] = ori;
        } else {
            // river -> stone
            c["side"] = "stone";
            c["orientation"] = "";
        }
        return {true,B};
    }

    if (mv.action=="rotate"){
        int fx=mv.from[0], fy=mv.from[1];
        if (!util::in_bounds(fx,fy,rows,cols)) return {false,board};
        Cell& c = get(fx,fy);
        if (util::is_empty(c) || util::get_or(c,"side")!="river") return {false,board};
        std::string ori = util::get_or(c,"orientation","horizontal");
        c["orientation"] = (ori=="horizontal" ? "vertical" : "horizontal");
        return {true,B};
    }

    return {false,board};
}

} // namespace sim

// ----------------------------- Evaluation -----------------------------
namespace eval {

inline int count_stones_in_scoring_area(const Board& board,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
    int score_row = (player=="circle" ? util::top_score_row() : util::bottom_score_row(rows));
    int count = 0;
    for (int x : score_cols){
        if (!util::in_bounds(x,score_row,rows,cols)) continue;
        const Cell& c = board[score_row][x];
        if (!util::is_empty(c) && util::get_or(c,"owner")==player && util::get_or(c,"side")=="stone") count++;
    }
    return count;
}

inline bool river_near_scoring(int rx,int ry, const std::vector<std::pair<int,int>>& scoring_cells){
    for (auto [sx,sy] : scoring_cells){
        int man = std::abs(rx - sx) + std::abs(ry - sy);
        if (man<=3) return true;
    }
    return false;
}

inline int count_one_move_stones(const Board& board,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
    int score_row = (player=="circle" ? util::top_score_row() : util::bottom_score_row(rows));
    std::vector<std::pair<int,int>> scoring_cells;
    for (int x : score_cols) if (util::in_bounds(x,score_row,rows,cols)) scoring_cells.emplace_back(x,score_row);

    int count=0;
    const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};

    for (int y=0;y<rows;y++){
        for (int x=0;x<cols;x++){
            const Cell& p = board[y][x];
            if (util::is_empty(p) || util::get_or(p,"owner")!=player) continue;

            if (util::get_or(p,"side")=="river"){
                // river in or near scoring & adjacent friendly stone
                bool adj_friendly_stone=false;
                for (auto [dx,dy] : dirs){
                    int sx=x-dx, sy=y-dy;
                    if (util::in_bounds(sx,sy,rows,cols)){
                        const Cell& s = board[sy][sx];
                        if (!util::is_empty(s) && util::get_or(s,"owner")==player && util::get_or(s,"side")=="stone"){
                            adj_friendly_stone=true; break;
                        }
                    }
                }
                if (adj_friendly_stone){
                    if (std::find(scoring_cells.begin(), scoring_cells.end(), std::make_pair(x,score_row))!=scoring_cells.end()){
                        count++;
                    } else if (river_near_scoring(x,y,scoring_cells)) count++;
                }
                continue;
            }

            // stone
            bool counted=false;
            for (auto [dx,dy] : dirs){
                int nx=x+dx, ny=y+dy;
                if (util::in_bounds(nx,ny,rows,cols) &&
                    util::is_empty(board[ny][nx]) &&
                    std::find(scoring_cells.begin(), scoring_cells.end(), std::make_pair(nx,ny))!=scoring_cells.end()){
                    count++; counted=true; break;
                }
            }
            if (counted) continue;

            // simple neighbor river heuristic
            for (auto [dx,dy] : dirs){
                int nx=x+dx, ny=y+dy;
                if (!util::in_bounds(nx,ny,rows,cols)) continue;
                const Cell& n = board[ny][nx];
                if (!util::is_empty(n) && util::get_or(n,"side")=="river"){
                    if (river_near_scoring(nx,ny,scoring_cells)){ count++; break; }
                }
            }
        }
    }
    return count;
}

inline int rivers_near_scoring(const Board& board,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
    int score_row = (player=="circle" ? util::top_score_row() : util::bottom_score_row(rows));
    std::vector<std::pair<int,int>> scoring_cells;
    for (int x : score_cols) if (util::in_bounds(x,score_row,rows,cols)) scoring_cells.emplace_back(x,score_row);

    int count=0;
    for (int y=0;y<rows;y++){
        for (int x=0;x<cols;x++){
            const Cell& c = board[y][x];
            if (!util::is_empty(c) && util::get_or(c,"owner")==player && util::get_or(c,"side")=="river"){
                if (std::find(scoring_cells.begin(), scoring_cells.end(), std::make_pair(x,score_row))!=scoring_cells.end()){
                    count++;
                } else if (river_near_scoring(x,y,scoring_cells)){
                    count++;
                }
            }
        }
    }
    return count;
}

inline double positional(const Board& board,const std::string& player,int rows,int cols,const std::vector<int>& /*score_cols*/){
    double sc=0.0;
    int opp_row = (player=="square" ? util::top_score_row() : util::bottom_score_row(rows));
    const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};
    for (int y=0;y<rows;y++){
        for (int x=0;x<cols;x++){
            const Cell& c = board[y][x];
            if (!util::is_empty(c) && util::get_or(c,"owner")==player && util::get_or(c,"side")=="stone"){
                int dist = std::abs(opp_row - y);
                sc += (rows - dist) * 0.1;
                for (auto [dx,dy] : dirs){
                    int nx=x+dx, ny=y+dy;
                    if (util::in_bounds(nx,ny,rows,cols) && util::is_empty(board[ny][nx])){
                        if (std::abs(opp_row - ny) < dist) { sc += 1.0; break; }
                    }
                }
            }
        }
    }
    return sc;
}

// Mobility = number of legal moves (cheap surrogate).
inline int mobility(const Board& board,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
    return (int)gen::generate_all_moves(board, player, rows, cols, score_cols).size();
}

inline std::string hash_board_simple(const Board& board, const std::string& me){
    // lightweight hash: only my pieces; encode side and orientation initial
    std::string s; s.reserve(board.size()*board[0].size());
    for (const auto& row : board){
        for (const auto& cell : row){
            if (util::is_empty(cell) || util::get_or(cell,"owner")!=me) { s.push_back('.'); }
            else{
                char ch = (util::get_or(cell,"side")=="river" ? 'r' : 's');
                s.push_back(ch);
                if (ch=='r'){
                    s.push_back(util::get_or(cell,"orientation","h")[0]);
                }
            }
        }
    }
    return s;
}

inline double basic_eval(const Board& board, const std::string& me, int rows, int cols, const std::vector<int>& score_cols,
                         const std::vector<std::string>& board_hist)
{
    std::string opp = util::opponent_of(me);

    // Stage estimation by scored stones
    int total_scored = count_stones_in_scoring_area(board,"circle",rows,cols,score_cols)
                     + count_stones_in_scoring_area(board,"square",rows,cols,score_cols);

    double W_SCORING, W_ONEMOVE, W_RIVERS, W_MOB, W_POS;
    if (total_scored <= 1) { // early
        W_SCORING=300; W_ONEMOVE=150; W_RIVERS=400; W_MOB=20; W_POS=10;
    } else if (total_scored < 3) { // mid
        W_SCORING=10000; W_ONEMOVE=400; W_RIVERS=250; W_MOB=15; W_POS=20;
    } else { // late
        W_SCORING=20000; W_ONEMOVE=1000; W_RIVERS=100; W_MOB=5; W_POS=30;
    }

    double my_score =
        W_SCORING * count_stones_in_scoring_area(board,me,rows,cols,score_cols)
      + W_ONEMOVE * count_one_move_stones(board,me,rows,cols,score_cols)
      + W_RIVERS  * rivers_near_scoring(board,me,rows,cols,score_cols)
      + W_MOB     * mobility(board,me,rows,cols,score_cols)
      + W_POS     * positional(board,me,rows,cols,score_cols);

    double opp_score =
        W_SCORING * count_stones_in_scoring_area(board,opp,rows,cols,score_cols)
      + W_ONEMOVE * count_one_move_stones(board,opp,rows,cols,score_cols)
      + W_RIVERS  * rivers_near_scoring(board,opp,rows,cols,score_cols)
      + W_MOB     * mobility(board,opp,rows,cols,score_cols)
      + W_POS     * positional(board,opp,rows,cols,score_cols);

    double rep_pen = 0.0;
    std::string h = hash_board_simple(board, me);
    if (std::find(board_hist.begin(), board_hist.end(), h) != board_hist.end()) rep_pen = -100.0;

    return (my_score - opp_score) + rep_pen;
}

} // namespace eval

// ----------------------------- StudentAgent -----------------------------
class StudentAgent {
public:
    explicit StudentAgent(std::string side)
        : side_(std::move(side)), rd_(), gen_(rd_()), depth_(3) {} // DEPTH TO BE CHANGED

    Move choose(const Board& board, int rows, int cols, const std::vector<int>& score_cols,
                float current_player_time, float opponent_time)
    {
        // Greedy probability by stage
        double p_greedy = 0.9; // early/mid bias; could adapt like Python
        if (random01_() < p_greedy) {
            auto mv = greedy_move(board, rows, cols, score_cols);
            if (mv.has_value()) {
                record_state(board);
                return *mv;
            }
        }

        // Fallback: all moves -> minimax (alpha-beta)
        auto moves = gen::generate_all_moves(board, side_, rows, cols, score_cols);
        if (moves.empty()) {
            return {"move",{0,0},{0,0},{}, ""}; // fallback
        }

        double best = -1e18;
        Move best_move = moves[0];
        std::string opp = util::opponent_of(side_);
        double alpha = -1e18, beta = 1e18;

        // basic move ordering by quick eval
        struct Cand{ double sc; Move mv; Board nb; };
        std::vector<Cand> cands;
        cands.reserve(moves.size());
        for (const auto& m : moves){
            auto [ok, nb] = sim::apply_move(board, m, side_, rows, cols, score_cols);
            if (!ok) continue;
            double sc = eval::basic_eval(nb, side_, rows, cols, score_cols, board_hist_);
            cands.push_back({sc,m,std::move(nb)});
        }
        // maximizing node: sort high->low
        std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b){ return a.sc>b.sc; });
        cands.resize(std::min(cands.size(), static_cast<size_t>(20))); // BEAM WIDTH : PARAMETER TO BE CHANGED

        for (size_t i=0;i<cands.size();++i){
            double val = minimax_ab(cands[i].nb, opp, depth_-1, rows, cols, score_cols, alpha, beta);
            // print("At least reached here")
            if (val>best){ best=val; best_move=cands[i].mv; }
            alpha = std::max(alpha, val);
            if (beta<=alpha) break;
        }

        record_state(board);
        return best_move;
    }

private:
    std::string side_;
    std::random_device rd_;
    std::mt19937 gen_;
    int depth_ = 3; // DEPTH TO BE CHANGED

    std::vector<std::string> board_hist_;
    size_t max_hist_ = 10;

    double random01_(){ std::uniform_real_distribution<double> d(0.0,1.0); return d(gen_); }

    void record_state(const Board& b){
        std::string h = eval::hash_board_simple(b, side_);
        board_hist_.push_back(h);
        if (board_hist_.size()>max_hist_) board_hist_.erase(board_hist_.begin());
    }

    // Simple greedy move using local atomic generators similar to Python’s survey-driven pick.
    std::optional<Move> greedy_move(const Board& board, int rows, int cols, const std::vector<int>& score_cols){
        auto moves = gen::generate_all_moves(board, side_, rows, cols, score_cols);
        if (moves.empty()) return std::nullopt;

        Move best = moves[0];
        double best_sc = -1e18;

        for (const auto& m : moves){
            auto [ok, nb] = sim::apply_move(board, m, side_, rows, cols, score_cols);
            if (!ok) continue;
            double sc = eval::basic_eval(nb, side_, rows, cols, score_cols, board_hist_);
            if (sc>best_sc){ best_sc=sc; best=m; }
        }
        return best;
    }

    double minimax_ab(const Board& board, const std::string& player, int depth, int rows, int cols,
                      const std::vector<int>& score_cols, double alpha, double beta)
    {
        if (depth<=0) {
            return eval::basic_eval(board, side_, rows, cols, score_cols, board_hist_);
        }

        auto moves = gen::generate_all_moves(board, player, rows, cols, score_cols);
        if (moves.empty()){
            return eval::basic_eval(board, side_, rows, cols, score_cols, board_hist_);
        }

        // order by quick eval (maximize if it's me, minimize if opp)
        struct Cand{ double sc; Move mv; Board nb; };
        std::vector<Cand> cands;
        cands.reserve(moves.size());
        for (const auto& m : moves) {
            auto [ok, nb] = sim::apply_move(board, m, player, rows, cols, score_cols);
            if (!ok) continue;
            double sc = eval::basic_eval(nb, side_, rows, cols, score_cols, board_hist_);
            cands.push_back({sc,m,std::move(nb)});
        }

        bool me = (player==side_);
        std::sort(cands.begin(), cands.end(), [&](const Cand& a, const Cand& b){
            return me ? (a.sc>b.sc) : (a.sc<b.sc);
        }); // Requires the convention of negating opponent's values in the evaluation

        cands.resize(std::min(cands.size(), static_cast<size_t>(20))); //// POSSIBLE PARAMETER TO TUNE: BEAM WIDTH

        if (me){
            double best = -1e18;
            std::string next = util::opponent_of(player);
            for (size_t i=0;i<cands.size();++i){
                double val = minimax_ab(cands[i].nb, next, depth-1, rows, cols, score_cols, alpha, beta);
                best = std::max(best, val);
                alpha = std::max(alpha, val);
                if (beta<=alpha) break;
            }
            return best;
        } else {
            double best = 1e18;
            std::string next = util::opponent_of(player);
            for (size_t i=0;i<cands.size();++i){
                double val = minimax_ab(cands[i].nb, next, depth-1, rows, cols, score_cols, alpha, beta);
                best = std::min(best, val);
                beta = std::min(beta, val);
                if (beta<=alpha) break;
            }
            return best;
        }
    }
};

// ----------------------------- PyBind11 -----------------------------
PYBIND11_MODULE(student_agent_module, m) {
    py::class_<Move>(m, "Move")
        .def_readonly("action", &Move::action)
        .def_readonly("from_pos", &Move::from)
        .def_readonly("to_pos", &Move::to)
        .def_readonly("pushed_to", &Move::pushed_to)
        .def_readonly("orientation", &Move::orientation);

    py::class_<StudentAgent>(m, "StudentAgent")
        .def(py::init<std::string>())
        .def("choose", &StudentAgent::choose);
}
