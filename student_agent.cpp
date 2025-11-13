#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <random>
#include <optional>
#include <algorithm>
#include <queue>
#include <unordered_set>
#include <limits> 
#include "structures.hpp"      
#include "minimax_logger.hpp"   

namespace py = pybind11;

struct Candidate {
    double static_score;  // Heuristic evaluation
    Move move;            // The move itself
    Board next_board;     // Resulting board state
};

// ----------------------------- Utils -----------------------------
namespace util {

    //Check if coordinates in grid
    inline bool in_bounds(int x, int y, int rows, int cols) {
        return (0 <= x && x < cols && 0 <= y && y < rows);
    }

    //For logging 
    inline std::string get_or(const Cell& c, const std::string& k, const std::string& def="") {
        auto it = c.find(k);
        return (it == c.end() ? def : it->second);
    }

    // Check if cell is empty
    inline bool is_empty(const Cell& c) { return c.empty(); }

    //Top score area (row number 2)
    inline int top_score_row() { return 2; }
    //Bottom score area (row number rows-3)
    inline int bottom_score_row(int rows) { return rows - 3; }

    //Take number of columns and returns vector of column number in scoring area (eg. for )
    inline std::vector<int> score_cols_for(int cols) {
        // Scale scoring area width with board size
        // For 12 cols: 4 scoring cols 
        // For 14 cols: 5 scoring cols  
        // For 16 cols: 6 scoring cols
        int w;
        if (cols <= 12) {
            w = 4;
        } else if (cols <= 14) {
            w = 5;
        } else {
            w = 6;
        }
        
        int start = std::max(0, (cols - w) / 2);
        
        std::vector<int> result;
        for (int i = start; i < start + w; i++) {
            result.push_back(i);
        }
        
        return result;
    }

    //Returns opponent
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

    // ----------------------------- For logging -----------------------------
    // Helper to generate a simple ASCII representation of the board
    inline std::string board_to_ascii(const Board& board, int rows, int cols) {
        std::string s = "";
        for (int y = 0; y < rows; ++y) {
            for (int x = 0; x < cols; ++x) {
                const Cell& c = board[y][x];
                if (is_empty(c)) {
                    s += ". ";
                } 
                else {
                    std::string owner = get_or(c, "owner", "?");
                    std::string side = get_or(c, "side", "?");
                    if (owner == "circle") s += (side == "stone" ? "O " : "o ");
                    else if (owner == "square") s += (side == "stone" ? "X " : "x ");
                    else s += "? ";
                }
            }
            s += "\n";
        }
        return s;
    }


} 

// ----------------------------- River Flow -----------------------------
namespace flow {

    inline std::vector<std::pair<int,int>> river_path_destinations(const Board& board, int rx, int ry, int sx, int sy,const std::string& player, int rows, int cols, const std::vector<int>& score_cols){        
        std::vector<std::pair<int,int>> destinations;
        //Either the river or the other piece is not in bounds 
        if (!util::in_bounds(rx,ry,rows,cols) || !util::in_bounds(sx,sy,rows,cols)) return destinations;

        const Cell& river_piece = board[ry][rx];
        const Cell& stone_piece = board[sy][sx];

        //Checking if both pieces exist
        if (util::is_empty(river_piece) || util::is_empty(stone_piece)) return destinations;
        //Checking if expected river piece is a river
        if (util::get_or(river_piece,"side")!="river") return destinations;

        // Calculate initial flow direction (normalized)
        int init_dx = 0, init_dy = 0;
        if (rx != sx) init_dx = (rx > sx) ? 1 : -1;
        if (ry != sy) init_dy = (ry > sy) ? 1 : -1;

        std::queue<std::tuple<int,int,int,int>> q; // x,y,flow_dx,flow_dy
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
            auto [x,y,fdx,fdy] = q.front(); 
            q.pop();
            
            if (!util::in_bounds(x,y,rows,cols)) continue;

            Key key{x,y,fdx,fdy};
            if (visited.count(key)) continue;
            visited.insert(key);

            const Cell& cell = board[y][x];
            
            // Must be river cell
            if (util::get_or(cell,"side")!="river") continue;

            std::vector<std::pair<int,int>> allowed;
            if (util::get_or(cell,"orientation")=="horizontal") allowed = {{1,0},{-1,0}};
            else allowed = {{0,1},{0,-1}};

            //Possible directions to follow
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

} 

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
        return moves;
    }

    inline std::vector<Move> get_stone_push_moves(const Board& board,int x,int y,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
        std::vector<Move> moves;
        const Cell& piece = board[y][x];
        if (util::is_empty(piece) || util::get_or(piece,"owner")!=player || util::get_or(piece,"side")!="stone") return moves;

        const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};
        for (auto [dx,dy] : dirs){
            int nx=x+dx, ny=y+dy;
            int px=nx+dx, py=ny+dy;
            const Cell& pushed_piece = board[ny][nx];
            if (!util::in_bounds(nx,ny,rows,cols)) continue;
            if (util::is_opponent_score_cell(nx,ny,player,rows,cols,score_cols)) continue;
            if (util::get_or(pushed_piece,"owner")==player && util::is_opponent_score_cell(px,py,player,rows,cols,score_cols)) continue;
            if (util::get_or(pushed_piece,"owner")!=player && util::is_own_score_cell(px,py,player,rows,cols,score_cols)) continue;
                

            const Cell& target = board[ny][nx];

            if (util::is_empty(target)|| util::get_or(target,"side")!="stone") continue;

            if (!util::in_bounds(px,py,rows,cols)) continue;

            if (util::is_empty(board[py][px])) {
                // Cannot push opponent piece into own scoring area
                if (util::get_or(target,"owner")!=player && !util::is_own_score_cell(px,py,player,rows,cols,score_cols)) {
                    moves.push_back({"push",{x,y},{nx,ny},{px,py}, ""});
                }
                // Cannot push own piece into opponent score area
                if (util::get_or(target,"owner")==player && !util::is_opponent_score_cell(px,py,player,rows,cols,score_cols)){
                    moves.push_back({"push",{x,y},{nx,ny},{px,py}, ""});
                }
            }
        }
        return moves;
    }
    // inline std::vector<Move> get_stone_push_moves(const Board& board, int x, int y, const std::string& player, int rows, int cols, const std::vector<int>& score_cols){
    //     std::vector<Move> moves;
    //     const Cell& piece = board[y][x];
    //     if (util::is_empty(piece) || util::get_or(piece,"owner")!=player || util::get_or(piece,"side")!="stone") return moves;
        
    //     const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};
        
    //     for (auto [dx,dy] : dirs){
    //         int nx=x+dx, ny=y+dy;
    //         if (!util::in_bounds(nx,ny,rows,cols)) continue;
            
    //         const Cell& target = board[ny][nx];
    //         // Must have a stone at adjacent position
    //         if (util::is_empty(target) || util::get_or(target,"side")!="stone") continue;
            
    //         int px=nx+dx, py=ny+dy;
    //         if (!util::in_bounds(px,py,rows,cols)) continue;
            
    //         // Destination must be empty
    //         if (!util::is_empty(board[py][px])) continue;
            
    //         // CRITICAL FIX: Cannot push ANY piece into opponent's scoring area
    //         // This applies to both your pieces and opponent's pieces
    //         if (util::is_opponent_score_cell(px,py,player,rows,cols,score_cols)) continue;
            
    //         // Valid push move
    //         moves.push_back({"push",{x,y},{nx,ny},{px,py}, ""});
    //     }
        
    //     return moves;
    // }

    inline std::vector<Move> get_river_push_moves(const Board& board,int x,int y,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
        std::vector<Move> moves;
        const Cell& piece = board[y][x];
        if (util::is_empty(piece) || util::get_or(piece,"owner")!=player || util::get_or(piece,"side")!="river") 
            return moves;

        // Get river's allowed flow directions
        std::vector<std::pair<int,int>> allowed_dirs;
        if (util::get_or(piece,"orientation")=="horizontal") {
            allowed_dirs = {{1,0},{-1,0}};
        } else { // vertical
            allowed_dirs = {{0,1},{0,-1}};
        }
        
        for (auto [dx,dy] : allowed_dirs){
            int nx=x+dx, ny=y+dy;
            if (!util::in_bounds(nx,ny,rows,cols) || util::is_opponent_score_cell(nx,ny,player,rows,cols,score_cols)) continue;
            
            const Cell& target = board[ny][nx];
            
            // Target must be a stone
            if (util::is_empty(target) || util::get_or(target,"side")!="stone") continue;
            
            // River pushes stone along its flow direction
            // Simulate: stone at (nx,ny) flows from river at (x,y) continuing in direction (dx,dy)
            int push_x = nx, push_y = ny;
            std::vector<std::pair<int,int>> push_destinations;
            
            // Continue pushing along flow direction until blocked
            while (true) {
                push_x += dx;
                push_y += dy;
                const Cell& pushed_piece = board[ny][nx];
                
                if (!util::in_bounds(push_x,push_y,rows,cols)) break;
                if (util::get_or(pushed_piece,"owner")==player && util::is_opponent_score_cell(push_x,push_y,player,rows,cols,score_cols)) break;
                if (util::get_or(pushed_piece,"owner")!=player && util::is_own_score_cell(push_x,push_y,player,rows,cols,score_cols)) break;
                
                const Cell& dest_cell = board[push_y][push_x];
                
                if (util::is_empty(dest_cell)) {
                    push_destinations.emplace_back(push_x, push_y);
                } else {
                    // Hit another piece - can't push further
                    break;
                }
            }
            
            // Add all valid push destinations
            for (auto [tx,ty] : push_destinations){
                moves.push_back({"push",{x,y},{nx,ny},{tx,ty}, "flip_after"});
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

} 

// ----------------------------- Simulation -----------------------------
namespace sim {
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

            if (util::get_or(target,"side") != "stone") return {false,board};

            get(px,py) = target;
            Cell pusher_cell = pusher; // Copy before modifying
            if (util::get_or(pusher_cell,"side") == "river") {
                pusher_cell["side"] = "stone";
                pusher_cell["orientation"] = "";
            }
            
            // Move pusher into target's position
            get(tx,ty) = pusher_cell;
            
            // Clear original position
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
} 

// ----------------------------- Evaluation -----------------------------
//-----------------To be updated -----------------
// ----------------------------- Evaluation -----------------------------
namespace eval {

    // ==================== Basic Utility Functions ====================
    
    /**
     * @brief Count stones in player's scoring area
     */
    inline int count_stones_in_scoring_area(const Board& board, const std::string& player,
                                             int rows, int cols, const std::vector<int>& score_cols) {
        int score_row = (player == "circle" ? util::top_score_row() : util::bottom_score_row(rows));
        int count = 0;
        for (int x : score_cols) {
            if (!util::in_bounds(x, score_row, rows, cols)) continue;
            const Cell& c = board[score_row][x];
            if (!util::is_empty(c) && util::get_or(c, "owner") == player ) {
                count++;
            }
        }
        return count;
    }

    /**
     * @brief Simple board hash for repetition detection
     */
    inline std::string hash_board_simple(const Board& board, const std::string& me) {
        std::string s;
        s.reserve(board.size() * board[0].size());
        for (const auto& row : board) {
            for (const auto& cell : row) {
                if (util::is_empty(cell) || util::get_or(cell, "owner") != me) {
                    s.push_back('.');
                } else {
                    char ch = (util::get_or(cell, "side") == "river" ? 'r' : 's');
                    s.push_back(ch);
                    if (ch == 'r') {
                        s.push_back(util::get_or(cell, "orientation", "h")[0]);
                    }
                }
            }
        }
        return s;
    }

    // ==================== Core Heuristic Functions ====================

    /**
     * @brief Evaluate scoring area control (PRIMARY OBJECTIVE)
     * Returns raw score based on stones in SA and proximity to winning
     */
    inline double eval_scoring_area(const Board& board, const std::string& player,
                                     int rows, int cols, const std::vector<int>& score_cols) {
        int score_row = (player == "circle" ? util::top_score_row() : util::bottom_score_row(rows));
        int required_stones = score_cols.size();
        
        double score = 0.0;
        int stones_in_sa = 0;
        int rivers_in_sa = 0;
        
        for (int x : score_cols) {
            const Cell& c = board[score_row][x];
            if (!util::is_empty(c) && util::get_or(c, "owner") == player) {
                if (util::get_or(c, "side") == "stone") {
                    stones_in_sa++;
                    score += 100.0;
                } else {
                    rivers_in_sa++;
                    score += 100.0; // River in SA needs flipping
                }
            }
        }
        
        // Exponential bonus for nearing victory
        double completion_ratio = (double)stones_in_sa / required_stones;
        score += completion_ratio * completion_ratio * 500.0;
        
        return score;
    }

    /**
     * @brief Evaluate proximity to scoring area (1-2 move threats)
     * Stones that can reach SA in 1-2 moves are critical
     */
    inline double eval_scoring_proximity(const Board& board, const std::string& player,
                                          int rows, int cols, const std::vector<int>& score_cols) {
        int score_row = (player == "circle" ? util::top_score_row() : util::bottom_score_row(rows));
        std::vector<std::pair<int,int>> sa_cells;
        for (int x : score_cols) sa_cells.emplace_back(x, score_row);
        
        double score = 0.0;
        const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};
        
        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < cols; x++) {
                const Cell& p = board[y][x];
                if (util::is_empty(p) || util::get_or(p, "owner") != player) continue;
                
                std::string side = util::get_or(p, "side");
                
                // 1-move threats: stones adjacent to empty SA cells
                if (side == "stone") {
                    for (auto [dx, dy] : dirs) {
                        int nx = x + dx, ny = y + dy;
                        if (util::in_bounds(nx, ny, rows, cols) && util::is_empty(board[ny][nx])) {
                            if (std::find(sa_cells.begin(), sa_cells.end(), 
                                         std::make_pair(nx, ny)) != sa_cells.end()) {
                                score += 200.0; // Immediate scoring threat
                            }
                        }
                    }
                }
                
                // 2-move threats: stones next to rivers leading to SA
                for (auto [dx, dy] : dirs) {
                    int rx = x + dx, ry = y + dy;
                    if (!util::in_bounds(rx, ry, rows, cols)) continue;
                    const Cell& neighbor = board[ry][rx];
                    
                    if (!util::is_empty(neighbor) && util::get_or(neighbor, "side") == "river") {
                        auto dests = flow::river_path_destinations(board, rx, ry, x, y,
                                                                   player, rows, cols, score_cols);
                        for (auto [tx, ty] : dests) {
                            if (std::find(sa_cells.begin(), sa_cells.end(),
                                         std::make_pair(tx, ty)) != sa_cells.end()) {
                                score += 100.0; // 2-move scoring threat
                                break;
                            }
                        }
                    }
                }
            }
        }
        
        return score;
    }

    /**
     * @brief Strategic mobility - quality over quantity
     * Weight moves by strategic value of destination squares
     */
    inline double eval_strategic_mobility(const Board& board, const std::string& player,
                                           int rows, int cols, const std::vector<int>& score_cols) {
        // Pre-compute square values based on strategic importance
        std::vector<std::vector<double>> square_value(rows, std::vector<double>(cols, 1.0));
        
        int my_sa_row = (player == "circle" ? util::top_score_row() : util::bottom_score_row(rows));
        int opp_sa_row = (player == "circle" ? util::bottom_score_row(rows) : util::top_score_row());
        
        // Scoring area squares are most valuable
        for (int x : score_cols) {
            square_value[my_sa_row][x] = 100.0;
        }
        
        // Squares adjacent to my SA
        const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};
        for (int x : score_cols) {
            for (auto [dx, dy] : dirs) {
                int nx = x + dx, ny = my_sa_row + dy;
                if (util::in_bounds(nx, ny, rows, cols)) {
                    square_value[ny][nx] = std::max(square_value[ny][nx], 20.0);
                }
            }
        }
        
        // Central squares (board control)
        int center_row = rows / 2;
        for (int x = cols / 3; x < 2 * cols / 3; x++) {
            for (int y = center_row - 2; y <= center_row + 2; y++) {
                if (util::in_bounds(x, y, rows, cols)) {
                    square_value[y][x] = std::max(square_value[y][x], 10.0);
                }
            }
        }
        
        // Squares near opponent's SA (blocking potential)
        for (int x : score_cols) {
            for (auto [dx, dy] : dirs) {
                int nx = x + dx, ny = opp_sa_row + dy;
                if (util::in_bounds(nx, ny, rows, cols)) {
                    square_value[ny][nx] = std::max(square_value[ny][nx], 15.0);
                }
            }
        }
        
        // Calculate weighted mobility
        double my_mobility = 0.0;
        
        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < cols; x++) {
                const Cell& p = board[y][x];
                if (util::is_empty(p) || util::get_or(p, "owner") != player) continue;
                
                // Get all moves from this piece
                auto moves = gen::get_valid_moves_for_piece(board, x, y, player, rows, cols, score_cols);
                
                // Weight each destination by square value
                std::set<std::pair<int,int>> unique_dests;
                for (const auto& m : moves) {
                    if (m.action == "move") {
                        unique_dests.insert({m.to[0], m.to[1]});
                    }
                }
                
                for (auto [tx, ty] : unique_dests) {
                    my_mobility += square_value[ty][tx];
                }
            }
        }
        
        return my_mobility;
    }

    /**
     * @brief River network quality
     * Evaluates river positioning, connectivity, and effectiveness
     */
    inline double eval_river_network(const Board& board, const std::string& player,
                                      int rows, int cols, const std::vector<int>& score_cols) {
        double score = 0.0;
        int my_sa_row = (player == "circle" ? util::top_score_row() : util::bottom_score_row(rows));
        
        const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};
        
        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < cols; x++) {
                const Cell& p = board[y][x];
                if (util::is_empty(p) || util::get_or(p, "owner") != player) continue;
                if (util::get_or(p, "side") != "river") continue;
                
                double river_score = 0.0;
                
                // 1. Proximity to scoring area
                int dist_to_sa = std::abs(y - my_sa_row);
                river_score += (rows - dist_to_sa) * 5.0;
                
                // 2. Rivers in or adjacent to SA are extremely valuable
                bool in_sa = false;
                for (int sx : score_cols) {
                    if (x == sx && y == my_sa_row) {
                        river_score += 150.0;
                        in_sa = true;
                        break;
                    }
                }
                
                if (!in_sa) {
                    for (int sx : score_cols) {
                        int man_dist = std::abs(x - sx) + std::abs(y - my_sa_row);
                        if (man_dist <= 2) {
                            river_score += (3 - man_dist) * 30.0;
                        }
                    }
                }
                
                // 3. Count friendly stones adjacent to this river
                int adj_friendly_stones = 0;
                for (auto [dx, dy] : dirs) {
                    int nx = x + dx, ny = y + dy;
                    if (util::in_bounds(nx, ny, rows, cols)) {
                        const Cell& neighbor = board[ny][nx];
                        if (!util::is_empty(neighbor) &&
                            util::get_or(neighbor, "owner") == player &&
                            util::get_or(neighbor, "side") == "stone") {
                            adj_friendly_stones++;
                        }
                    }
                }
                river_score += adj_friendly_stones * 25.0;
                
                // 4. Check if river flows toward SA
                std::string orientation = util::get_or(p, "orientation", "horizontal");
                bool flows_toward_sa = false;
                
                if (player == "circle") {
                    // Circle's SA is at top (lower y values)
                    if (orientation == "vertical") flows_toward_sa = true;
                } else {
                    // Square's SA is at bottom (higher y values)
                    if (orientation == "vertical") flows_toward_sa = true;
                }
                
                if (flows_toward_sa) river_score += 20.0;
                
                // 5. Check if river can reach SA
                auto dests = flow::river_path_destinations(board, x, y, x, y, player, rows, cols, score_cols);
                for (auto [tx, ty] : dests) {
                    for (int sx : score_cols) {
                        if (tx == sx && ty == my_sa_row) {
                            river_score += 200.0; // Direct path to SA!
                            break;
                        }
                    }
                }
                
                score += river_score;
            }
        }
        
        return score;
    }

    /**
     * @brief Stone positioning relative to opponents
     * Stones near opponent pieces can use their rivers or push them
     */
    inline double eval_stone_opponent_proximity(const Board& board, const std::string& player,
                                                 int rows, int cols, const std::vector<int>& score_cols) {
        double score = 0.0;
        std::string opponent = util::opponent_of(player);
        const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};
        
        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < cols; x++) {
                const Cell& p = board[y][x];
                if (util::is_empty(p) || util::get_or(p, "owner") != player) continue;
                if (util::get_or(p, "side") != "stone") continue;
                
                // Check adjacent cells for opponent pieces
                for (auto [dx, dy] : dirs) {
                    int nx = x + dx, ny = y + dy;
                    if (!util::in_bounds(nx, ny, rows, cols)) continue;
                    
                    const Cell& neighbor = board[ny][nx];
                    if (util::is_empty(neighbor)) continue;
                    if (util::get_or(neighbor, "owner") != opponent) continue;
                    
                    if (util::get_or(neighbor, "side") == "river") {
                        // My stone next to opponent's river - can use it!
                        score += 30.0;
                        
                        // Even better if river leads toward my SA
                        auto dests = flow::river_path_destinations(board, nx, ny, x, y,
                                                                   player, rows, cols, score_cols);
                        if (!dests.empty()) {
                            score += 20.0;
                        }
                    } else {
                        // My stone next to opponent's stone - push opportunity
                        int px = nx + dx, py = ny + dy;
                        if (util::in_bounds(px, py, rows, cols) && util::is_empty(board[py][px])) {
                            score += 15.0;
                        }
                    }
                }
            }
        }
        
        return score;
    }

    /**
     * @brief Stone clustering evaluation
     * Stones next to each other with clear fronts can convert to rivers
     */
    inline double eval_stone_clustering(const Board& board, const std::string& player,
                                         int rows, int cols, const std::vector<int>& score_cols) {
        double score = 0.0;
        int my_sa_row = (player == "circle" ? util::top_score_row() : util::bottom_score_row(rows));
        int direction = (player == "circle" ? -1 : 1); // Direction toward SA
        
        const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};
        
        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < cols; x++) {
                const Cell& p = board[y][x];
                if (util::is_empty(p) || util::get_or(p, "owner") != player) continue;
                if (util::get_or(p, "side") != "stone") continue;
                
                // Count adjacent friendly stones
                int adj_stones = 0;
                for (auto [dx, dy] : dirs) {
                    int nx = x + dx, ny = y + dy;
                    if (util::in_bounds(nx, ny, rows, cols)) {
                        const Cell& neighbor = board[ny][nx];
                        if (!util::is_empty(neighbor) &&
                            util::get_or(neighbor, "owner") == player &&
                            util::get_or(neighbor, "side") == "stone") {
                            adj_stones++;
                        }
                    }
                }
                
                if (adj_stones >= 2) {
                    // Good cluster - check if front is vacant
                    int front_y = y + direction;
                    if (util::in_bounds(x, front_y, rows, cols) && util::is_empty(board[front_y][x])) {
                        score += 25.0 * adj_stones;
                        
                        // Extra bonus if cluster is near SA
                        int dist_to_sa = std::abs(y - my_sa_row);
                        if (dist_to_sa <= 3) {
                            score += 30.0;
                        }
                    }
                }
                
                // Horizontal formations (can create river highways)
                int horizontal_chain = 1;
                for (int dx = 1; dx < 3; dx++) {
                    int nx = x + dx;
                    if (util::in_bounds(nx, y, rows, cols)) {
                        const Cell& neighbor = board[y][nx];
                        if (!util::is_empty(neighbor) &&
                            util::get_or(neighbor, "owner") == player &&
                            util::get_or(neighbor, "side") == "stone") {
                            horizontal_chain++;
                        } else break;
                    }
                }
                
                if (horizontal_chain >= 2) {
                    score += 15.0 * horizontal_chain;
                }
            }
        }
        
        return score;
    }

    /**
     * @brief Distance-based positioning heuristic
     * Weighted Euclidean distances to strategic points
     */
    inline double eval_distance_heuristic(const Board& board, const std::string& player,
                                           int rows, int cols, const std::vector<int>& score_cols) {
        double score = 0.0;
        int my_sa_row = (player == "circle" ? util::top_score_row() : util::bottom_score_row(rows));
        std::string opponent = util::opponent_of(player);
        
        // Collect strategic points
        std::vector<std::pair<int,int>> my_sa_cells;
        std::vector<std::pair<int,int>> opp_river_cells;
        
        for (int x : score_cols) {
            my_sa_cells.emplace_back(x, my_sa_row);
        }
        
        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < cols; x++) {
                const Cell& c = board[y][x];
                if (!util::is_empty(c) && util::get_or(c, "owner") == opponent &&
                    util::get_or(c, "side") == "river") {
                    opp_river_cells.emplace_back(x, y);
                }
            }
        }
        
        // Evaluate each of my stones
        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < cols; x++) {
                const Cell& p = board[y][x];
                if (util::is_empty(p) || util::get_or(p, "owner") != player) continue;
                if (util::get_or(p, "side") != "stone") continue;
                
                // Distance to my SA (minimize)
                double min_dist_to_sa = std::numeric_limits<double>::infinity();
                for (auto [sx, sy] : my_sa_cells) {
                    double dist = std::sqrt((x - sx) * (x - sx) + (y - sy) * (y - sy));
                    min_dist_to_sa = std::min(min_dist_to_sa, dist);
                }
                score += (rows - min_dist_to_sa) * 3.0;
                
                // Distance to opponent rivers (minimize - want to use them)
                if (!opp_river_cells.empty()) {
                    double min_dist_to_opp_river = std::numeric_limits<double>::infinity();
                    for (auto [rx, ry] : opp_river_cells) {
                        double dist = std::sqrt((x - rx) * (x - rx) + (y - ry) * (y - ry));
                        min_dist_to_opp_river = std::min(min_dist_to_opp_river, dist);
                    }
                    if (min_dist_to_opp_river <= 3.0) {
                        score += (4.0 - min_dist_to_opp_river) * 5.0;
                    }
                }
            }
        }
        
        return score;
    }

    /**
     * @brief River flow power analysis
     * Analyze effectiveness of river flows and reachability
     */
    inline double eval_river_flow_power(const Board& board, const std::string& player,
                                         int rows, int cols, const std::vector<int>& score_cols) {
        double score = 0.0;
        int my_sa_row = (player == "circle" ? util::top_score_row() : util::bottom_score_row(rows));
        
        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < cols; x++) {
                const Cell& p = board[y][x];
                if (util::is_empty(p)) continue;
                if (util::get_or(p, "side") != "river") continue;
                
                std::string owner = util::get_or(p, "owner");
                bool is_mine = (owner == player);
                
                // Simulate a stone using this river
                auto dests = flow::river_path_destinations(board, x, y, x, y,
                                                           is_mine ? player : util::opponent_of(player),
                                                           rows, cols, score_cols);
                
                int reachable_squares = dests.size();
                int sa_reachable = 0;
                int near_sa_reachable = 0;
                
                for (auto [tx, ty] : dests) {
                    if (is_mine) {
                        // Can reach my SA?
                        for (int sx : score_cols) {
                            if (tx == sx && ty == my_sa_row) {
                                sa_reachable++;
                            }
                        }
                        
                        // Near my SA?
                        for (int sx : score_cols) {
                            int dist = std::abs(tx - sx) + std::abs(ty - my_sa_row);
                            if (dist <= 1) near_sa_reachable++;
                        }
                    }
                }
                
                if (is_mine) {
                    score += reachable_squares * 5.0; // Raw mobility
                    score += sa_reachable * 300.0; // Direct scoring path!
                    score += near_sa_reachable * 50.0; // Near scoring
                } else {
                    // Opponent's river - evaluate if I can use it
                    score += reachable_squares * 2.0;
                }
            }
        }
        
        return score;
    }

    // ==================== Master Evaluation Function ====================

    /**
     * @brief Comprehensive evaluation with stage-adaptive weights
     * This is the main evaluation function used by minimax
     */
    inline double comprehensive_eval(const Board& board, const std::string& me,
                                      int rows, int cols, const std::vector<int>& score_cols,
                                      const std::vector<std::string>& board_hist) {
        std::string opp = util::opponent_of(me);
        
        // Determine game stage
        int total_scored = count_stones_in_scoring_area(board, "circle", rows, cols, score_cols)
                         + count_stones_in_scoring_area(board, "square", rows, cols, score_cols);
        int required_to_win = score_cols.size();
        
        enum Stage { EARLY, MID, LATE, CRITICAL };
        Stage stage;
        if (total_scored == 0) {
            stage = EARLY;
        } else if (total_scored < required_to_win / 2) {
            stage = MID;
        } else if (total_scored < required_to_win - 1) {
            stage = LATE;
        } else {
            stage = CRITICAL;
        }
        
        // Stage-adaptive weights
        double W_SCORING, W_PROXIMITY, W_MOBILITY, W_RIVERS, W_OPP_PROX, W_CLUSTER, W_DISTANCE, W_FLOW;
        
        switch (stage) {
            case EARLY:
                W_SCORING = 50000;    // Build position
                W_PROXIMITY = 100;
                W_MOBILITY = 50;
                W_RIVERS = 400;     // Rivers crucial early
                W_OPP_PROX = 30;
                W_CLUSTER = 60;
                W_DISTANCE = 20;
                W_FLOW = 150;
                break;
            case MID:
                W_SCORING = 50000;   // Scoring becomes important
                W_PROXIMITY = 300;
                W_MOBILITY = 40;
                W_RIVERS = 300;
                W_OPP_PROX = 50;
                W_CLUSTER = 40;
                W_DISTANCE = 25;
                W_FLOW = 120;
                break;
            case LATE:
                W_SCORING = 60000;  // Race to win
                W_PROXIMITY = 600;
                W_MOBILITY = 20;
                W_RIVERS = 150;
                W_OPP_PROX = 70;
                W_CLUSTER = 20;
                W_DISTANCE = 30;
                W_FLOW = 80;
                break;
            case CRITICAL:
                W_SCORING = 70000;  // Only scoring matters
                W_PROXIMITY = 1000;
                W_MOBILITY = 10;
                W_RIVERS = 50;
                W_OPP_PROX = 80;
                W_CLUSTER = 10;
                W_DISTANCE = 15;
                W_FLOW = 40;
                break;
        }
        
        // Calculate components for me
        double my_score =
            W_SCORING * eval_scoring_area(board, me, rows, cols, score_cols) +
            W_PROXIMITY * eval_scoring_proximity(board, me, rows, cols, score_cols) +
            W_MOBILITY * eval_strategic_mobility(board, me, rows, cols, score_cols) +
            W_RIVERS * eval_river_network(board, me, rows, cols, score_cols) +
            W_OPP_PROX * eval_stone_opponent_proximity(board, me, rows, cols, score_cols) +
            W_CLUSTER * eval_stone_clustering(board, me, rows, cols, score_cols) +
            W_DISTANCE * eval_distance_heuristic(board, me, rows, cols, score_cols) +
            W_FLOW * eval_river_flow_power(board, me, rows, cols, score_cols);
        
        // Calculate components for opponent
        double opp_score =
            W_SCORING * eval_scoring_area(board, opp, rows, cols, score_cols) +
            W_PROXIMITY * eval_scoring_proximity(board, opp, rows, cols, score_cols) +
            W_MOBILITY * eval_strategic_mobility(board, opp, rows, cols, score_cols) +
            W_RIVERS * eval_river_network(board, opp, rows, cols, score_cols) +
            W_OPP_PROX * eval_stone_opponent_proximity(board, opp, rows, cols, score_cols) +
            W_CLUSTER * eval_stone_clustering(board, opp, rows, cols, score_cols) +
            W_DISTANCE * eval_distance_heuristic(board, opp, rows, cols, score_cols) +
            W_FLOW * eval_river_flow_power(board, opp, rows, cols, score_cols);
        
        // Repetition penalty
        double rep_pen = 0.0;
        std::string h = hash_board_simple(board, me);
        if (std::find(board_hist.begin(), board_hist.end(), h) != board_hist.end()) {
            rep_pen = -5000000.0;
        }
        
        return (my_score - opp_score) + rep_pen;
    }

    /**
     * @brief Get detailed breakdown of heuristic components
     * Used for logging and debugging
     */
    inline std::vector<std::pair<std::string, double>> getHeuristicBreakdown(
        const Board& board, const std::string& me, int rows, int cols,
        const std::vector<int>& score_cols, const std::vector<std::string>& board_hist)
    {
        std::string opp = util::opponent_of(me);
        
        double my_scoring = eval_scoring_area(board, me, rows, cols, score_cols);
        double my_proximity = eval_scoring_proximity(board, me, rows, cols, score_cols);
        double my_mobility = eval_strategic_mobility(board, me, rows, cols, score_cols);
        double my_rivers = eval_river_network(board, me, rows, cols, score_cols);
        double my_opp_prox = eval_stone_opponent_proximity(board, me, rows, cols, score_cols);
        double my_cluster = eval_stone_clustering(board, me, rows, cols, score_cols);
        double my_distance = eval_distance_heuristic(board, me, rows, cols, score_cols);
        double my_flow = eval_river_flow_power(board, me, rows, cols, score_cols);
        
        double opp_scoring = eval_scoring_area(board, opp, rows, cols, score_cols);
        double opp_proximity = eval_scoring_proximity(board, opp, rows, cols, score_cols);
        double opp_mobility = eval_strategic_mobility(board, opp, rows, cols, score_cols);
        double opp_rivers = eval_river_network(board, opp, rows, cols, score_cols);
        double opp_opp_prox = eval_stone_opponent_proximity(board, opp, rows, cols, score_cols);
        double opp_cluster = eval_stone_clustering(board, opp, rows, cols, score_cols);
        double opp_distance = eval_distance_heuristic(board, opp, rows, cols, score_cols);
        double opp_flow = eval_river_flow_power(board, opp, rows, cols, score_cols);
        
        double rep_pen = 0.0;
        std::string h = hash_board_simple(board, me);
        if (std::find(board_hist.begin(), board_hist.end(), h) != board_hist.end()) {
            rep_pen = -500.0;
        }
        
        double total_score = comprehensive_eval(board, me, rows, cols, score_cols, board_hist);
        
        return {
            {"my_scoring_area", my_scoring},
            {"my_scoring_proximity", my_proximity},
            {"my_strategic_mobility", my_mobility},
            {"my_river_network", my_rivers},
            {"my_opponent_proximity", my_opp_prox},
            {"my_stone_clustering", my_cluster},
            {"my_distance_heuristic", my_distance},
            {"my_river_flow_power", my_flow},
            {"opp_scoring_area", -opp_scoring},
            {"opp_scoring_proximity", -opp_proximity},
            {"opp_strategic_mobility", -opp_mobility},
            {"opp_river_network", -opp_rivers},
            {"opp_opponent_proximity", -opp_opp_prox},
            {"opp_stone_clustering", -opp_cluster},
            {"opp_distance_heuristic", -opp_distance},
            {"opp_river_flow_power", -opp_flow},
            {"repetition_penalty", rep_pen},
            {"total_weighted_score", total_score}
        };
    }

    // ==================== Backward Compatibility ====================
    
    /**
     * @brief Legacy basic_eval wrapper for compatibility
     * Redirects to comprehensive_eval
     */
    inline double basic_eval(const Board& board, const std::string& me,
                             int rows, int cols, const std::vector<int>& score_cols,
                             const std::vector<std::string>& board_hist) {
        return comprehensive_eval(board, me, rows, cols, score_cols, board_hist);
    }

} // namespace eval

// ----------------------------- StudentAgent -----------------------------
/**
 * @class StudentAgent
 * @brief AI agent for playing Rivers and Stones game using Minimax with Alpha-Beta pruning
 * 
 * Key Features:
 * - Hybrid greedy/minimax strategy with configurable probability
 * - Alpha-beta pruning for efficient search
 * - Beam search to limit branching factor
 * - Move ordering for better pruning
 * - Optional tree logging for debugging
 * - Board state history tracking to avoid repetition
 */
class StudentAgent {
    public:
        /**
        * @brief Constructor initializes the agent with player side and search parameters
        * @param side Player identifier ("circle" or "square")
        */
        explicit StudentAgent(std::string side)
            : side_(std::move(side))
            , rd_()
            , gen_(rd_()) // Seed generator immediately with random device
            , depth_(3)   // Search depth (tunable parameter)
            , beam_width_(20) // Max moves to consider per node (tunable parameter)
            , max_history_(10) // Board states to remember
            , greedy_probability_(0.1) // Chance to use greedy move (tunable parameter)
            , move_count_(0)
        {
            // Configure logger for debugging
            logger.output_dir = "./minimax_logs/";
            logger.setTargetMove(10); // Log specific move number for analysis
        }

        /**
        * @brief Main decision function - selects best move for current board state
        * @param board Current game board
        * @param rows Board height
        * @param cols Board width
        * @param score_cols Columns that are part of scoring areas
        * @param current_player_time Remaining time for current player (unused currently)
        * @param opponent_time Remaining time for opponent (unused currently)
        * @return Best move to play
        */
        Move choose(const Board& board, int rows, int cols, const std::vector<int>& score_cols,
                    float current_player_time, float opponent_time)
        {
            // Initialize logging if enabled for this move
            logger.incrementMoveCount();
            // if (logger.isEnabled()) {
            //     std::string board_ascii = util::board_to_ascii(board, rows, cols);
            //     logger.startNewTree(board_ascii);
            // }

            // Strategy: Try greedy move with probability p_greedy (unless logging)
            // Greedy is faster but minimax is more accurate
            // NOTE: When logging is enabled, we must use minimax to generate the tree
            if (random01_() < greedy_probability_) {
                auto mv = greedy_move(board, rows, cols, score_cols);
                if (mv.has_value()) {
                    record_state(board);
                    move_count_++;
                    return *mv;
                }
                // Fall through to minimax if greedy fails
            }

            // Generate all legal moves for current position
            auto moves = gen::generate_all_moves(board, side_, rows, cols, score_cols);
            
            // Handle edge case: no legal moves available
            if (moves.empty()) {
                // if (logger.isEnabled()) {
                //     logger.exportToJSON("move_" + std::to_string(logger.getTargetMove()) + "_tree.json");
                //     logger.reset();
                // }
                move_count_++;
                // Return a dummy move (game should handle this as forfeit)
                return {"move", {0,0}, {0,0}, {}, ""};
            }

            // Initialize minimax search at root
            double best_score = -1e18;
            Move best_move = moves[0]; // Default to first legal move
            std::string opponent = util::opponent_of(side_);
            double alpha = -1e18;
            double beta = 1e18;

            // Logging setup: track root node and child evaluations
            std::shared_ptr<TreeNode> root_node = nullptr;
            std::vector<std::pair<Move, double>> move_static_evals;

            // Phase 1: Quick evaluation of all moves for ordering
           
            
            std::vector<Candidate> candidates;
            candidates.reserve(moves.size());

            for (const auto& m : moves) {
                auto [valid, next_board] = sim::apply_move(board, m, side_, rows, cols, score_cols);
                if (!valid) continue; // Skip invalid moves (shouldn't happen)
                
                double score = eval::basic_eval(next_board, side_, rows, cols, score_cols, board_hist_);
                candidates.push_back({score, m, std::move(next_board)});
                
                // Store static evaluations for logging
                // if (logger.isEnabled()) {
                //     move_static_evals.push_back({m, score});
                // }
            }

            // Sort candidates by static eval (best first for better alpha-beta pruning)
            // This is move ordering - examining better moves first improves cutoffs
            std::sort(candidates.begin(), candidates.end(), 
                    [](const Candidate& a, const Candidate& b) { 
                        return a.static_score > b.static_score; 
                    });

            // Apply beam search: only consider top N moves to reduce branching
            candidates = select_beam_with_focus(candidates, 20, false, 0, 0);
            // candidates.resize(std::min(candidates.size(), ((depth_%2)*15)+beam_width_)); // 15+5 for odd, else 5

            // Create root node for logging if enabled
            // if (logger.isEnabled()) {
            //     root_node = logger.createRootNode(
            //         board,
            //         depth_,           // Maximum search depth
            //         alpha, beta,      // Initial alpha-beta window
            //         true,             // Root is always a MAX node (we're maximizing)
            //         moves,            // All legal moves
            //         move_static_evals // Static evaluations of children
            //     );
            //     logger.enterNode(root_node);
                
            //     // Store heuristic breakdown for analysis
            //     root_node->heuristic_components = eval::getHeuristicBreakdown(
            //         board, side_, rows, cols, score_cols, board_hist_
            //     );
            // }

            // Track which candidate corresponds to which child node (for logging)
            std::map<size_t, size_t> candidate_to_child_index;

            // Phase 2: Evaluate each candidate move with minimax search
            for (size_t i = 0; i < candidates.size(); ++i) {
                // Track child index for logging purposes
                if (root_node) {
                    candidate_to_child_index[i] = root_node->children.size();
                }

                // Recursively evaluate this move
                double score = minimax_ab(
                    candidates[i].next_board,
                    opponent,         // Opponent moves next
                    depth_ - 1,       // Reduce depth
                    rows, cols, score_cols,
                    alpha, beta,
                    candidates[i].move,  // Move that led to this state
                    root_node            // Parent node for logging
                );

                // Update best move if this is better
                if (score > best_score) {
                    best_score = score;
                    best_move = candidates[i].move;
                    
                    // Mark best child in log
                    if (root_node) {
                        auto it = candidate_to_child_index.find(i);
                        if (it != candidate_to_child_index.end() && 
                            it->second < root_node->children.size()) {
                            logger.markBestChild(root_node->children[it->second]);
                        }
                    }
                }

                // Update alpha for pruning
                alpha = std::max(alpha, score);
                
                // Beta cutoff: remaining moves can't be better
                if (beta <= alpha) {
                    break; // Prune remaining candidates
                }
            }

            // Finalize logging for root node
            if (root_node) {
                // Find and mark the child corresponding to best move
                std::shared_ptr<TreeNode> best_child = nullptr;
                for (auto& child : root_node->children) {
                    child->is_best_child = false; // Reset previous marks
                    
                    // Compare moves to find the best one
                    const auto& child_move = child->move_from_parent;
                    if (child_move.action == best_move.action &&
                        child_move.from == best_move.from &&
                        child_move.to == best_move.to &&
                        child_move.pushed_to == best_move.pushed_to &&
                        child_move.orientation == best_move.orientation) {
                        best_child = child;
                    }
                }
                
                if (best_child) {
                    logger.markBestChild(best_child);
                }
                
                logger.exitNode(root_node, best_score);
            }

            // Export log file if enabled
            // if (logger.isEnabled()) {
            //     logger.exportToJSON("move_" + std::to_string(logger.getTargetMove()) + "_tree.json");
            //     logger.reset();
            // }

            // Update history and return best move
            record_state(board);
            move_count_++;
            return best_move;
        }

    private:
    // ==================== Member Variables ====================
    std::string side_;                        // Player identifier ("circle" or "square")
    std::random_device rd_;                   // Random seed generator
    std::mt19937 gen_;                        // Mersenne Twister random generator
    int depth_;                               // Minimax search depth (tunable)
    size_t beam_width_;                       // Max moves to consider per node (tunable)
    size_t max_history_;                      // Max board states to remember
    double greedy_probability_;               // Probability of using greedy move (tunable)
    int move_count_;                          // Total moves made in game
    MinimaxLogger logger;                     // Debugging/analysis logger
    std::vector<std::string> board_hist_;     // Recent board state hashes

    // ==================== Helper Methods ====================

    /**
     * @brief Generate random number in [0, 1)
     * @return Random double in range [0.0, 1.0)
     */
    double random01_() {
        std::uniform_real_distribution<double> dist(0.0, 1.0);
        return dist(gen_);
    }

    /**
     * @brief Record current board state hash to detect repetitions
     * @param board Current board state
     */
    void record_state(const Board& board) {
        std::string hash = eval::hash_board_simple(board, side_);
        if (std::find(board_hist_.begin(), board_hist_.end(), hash) == board_hist_.end()) {
            board_hist_.push_back(hash);
        }
        
        // Keep only recent history (sliding window)
        if (board_hist_.size() > max_history_) {
            board_hist_.erase(board_hist_.begin());
        }
    }

    /**
     * @brief Fast greedy move selection based on static evaluation
     * @return Best move according to static eval, or nullopt if no moves
     * 
     * This is much faster than minimax but less accurate.
     * Used early game when time is less critical.
     */
    std::optional<Move> greedy_move(const Board& board, int rows, int cols, 
                                     const std::vector<int>& score_cols) {
        auto moves = gen::generate_all_moves(board, side_, rows, cols, score_cols);
        if (moves.empty()) return std::nullopt;

        Move best_move = moves[0];
        double best_score = -1e18;

        // Evaluate each move with static heuristic only (no search)
        for (const auto& m : moves) {
            auto [valid, next_board] = sim::apply_move(board, m, side_, rows, cols, score_cols);
            if (!valid) continue;
            
            double score = eval::basic_eval(next_board, side_, rows, cols, score_cols, board_hist_);
            if (score > best_score) {
                best_score = score;
                best_move = m;
            }
        }
        
        return best_move;
    }

    inline std::vector<Candidate> select_beam_with_focus(
        const std::vector<Candidate>& all_moves,
        int beam_width = 20,
        bool focus_mode = false,
        int focus_x = -1,
        int focus_y = -1 )
    {
        std::vector<Candidate> selected;
        if (all_moves.empty()) return selected;

        // Sort all moves by score descending
        std::vector<Candidate> sorted = all_moves;
        std::sort(sorted.begin(), sorted.end(),[](const Candidate& a, const Candidate& b) { return a.static_score > b.static_score; });

        // 1. Always pick top 10 by score
        int primary_limit = std::min<int>(10, sorted.size());
        for (int i = 0; i < primary_limit; ++i) {
            selected.push_back(sorted[i]);
        }

        // int extra_needed = beam_width - primary_limit;

        // 2A. Focus mode: pick next top moves near (fx, fy)
        if (focus_mode && focus_x >= 0 && focus_y >= 0) {
            for (int i = primary_limit; i < (int)sorted.size() && (int)selected.size() < beam_width; ++i) {
                const auto& mv = sorted[i];
                const auto& f = mv.move.from;
                const auto& t = mv.move.to;

                // Check if move happens around (fx, fy)
                auto near_focus = [&](int x, int y) {
                    return std::abs(x - focus_x) <= 1 && std::abs(y - focus_y) <= 1;
                };

                bool affects_focus =
                    near_focus(f[0], f[1]) ||
                    near_focus(t[0], t[1]) ||
                    (mv.move.pushed_to.size()>0 &&
                    near_focus(mv.move.pushed_to.at(0), mv.move.pushed_to.at(1)));

                if (affects_focus) {
                    selected.push_back(mv);
                }
            }
        }
        // 2B. Default mode: bias toward river-forming moves
        else {
            for (int i = primary_limit; i < (int)sorted.size() && (int)selected.size() < beam_width; ++i) {
                const auto& mv = sorted[i];
                if (mv.move.action == "flip" && !mv.move.orientation.empty()) {
                    selected.push_back(mv);
                }
            }
        }

        // 3. If still under beam width, fill remaining with next best moves
        for (int i = primary_limit; i < (int)sorted.size() && (int)selected.size() < beam_width; ++i) {
            selected.push_back(sorted[i]);
        }

        return selected;
    }

    /**
     * @brief Minimax search with alpha-beta pruning (recursive)
     * @param board Current board state to evaluate
     * @param player Player to move at this node
     * @param depth Remaining search depth
     * @param rows Board height
     * @param cols Board width
     * @param score_cols Scoring area columns
     * @param alpha Best score MAX can guarantee (lower bound)
     * @param beta Best score MIN can guarantee (upper bound)
     * @param parent_move Move that led to this state (for logging)
     * @param parent_node Parent tree node (for logging)
     * @return Best score achievable from this position
     * 
     * This implements minimax with alpha-beta pruning:
     * - MAX nodes: maximize score (our moves)
     * - MIN nodes: minimize score (opponent moves)
     * - Alpha-beta pruning eliminates branches that can't affect final decision
     * - Beam search limits branching factor for efficiency
     */
    double minimax_ab(const Board& board, const std::string& player, int depth,
                      int rows, int cols, const std::vector<int>& score_cols,
                      double alpha, double beta,
                      const Move& parent_move,
                      std::shared_ptr<TreeNode> parent_node)
    {
        // Determine if this is a maximizing node (our turn) or minimizing (opponent's turn)
        bool is_maximizing = (player == side_);

        // Generate all legal moves from this position
        auto moves = gen::generate_all_moves(board, player, rows, cols, score_cols);

        // Logging setup
        std::shared_ptr<TreeNode> current_node = nullptr;
        std::vector<std::pair<Move, double>> move_static_evals;

        if (parent_node) {
            // Pre-compute static evaluations of children (if not a leaf)
            if (depth > 0) {
                for (const auto& m : moves) {
                    auto [valid, next_board] = sim::apply_move(board, m, player, rows, cols, score_cols);
                    if (!valid) continue;
                    
                    // Always evaluate from our perspective (side_), not current player
                    double score = eval::basic_eval(next_board, side_, rows, cols, score_cols, board_hist_);
                    move_static_evals.push_back({m, score});
                }
            }
        }
        // Create log node if logging is enabled and we have a parent
        // if (logger.isEnabled()) {
        //     // Create child node in tree
        //     current_node = logger.createChildNode(
        //         board,
        //         parent_move,
        //         depth, alpha, beta,
        //         is_maximizing,
        //         moves,
        //         move_static_evals
        //     );
        //     logger.enterNode(current_node);

        //     // Store heuristic breakdown for analysis
        //     current_node->heuristic_components = eval::getHeuristicBreakdown(
        //         board, side_, rows, cols, score_cols, board_hist_
        //     );
        // }

        // Base case 1: Reached depth limit
        if (depth <= 0) {
            double score = eval::basic_eval(board, side_, rows, cols, score_cols, board_hist_);
            if (current_node) {
                logger.exitNode(current_node, score);
            }
            return score;
        }

        // Base case 2: No legal moves (terminal state)
        if (moves.empty()) {
            double score = eval::basic_eval(board, side_, rows, cols, score_cols, board_hist_);
            if (current_node) {
                logger.exitNode(current_node, score);
            }
            return score;
        }

        // ==================== Move Ordering ====================
        // Sort moves by static evaluation to improve alpha-beta pruning
        // Better moves examined first → more cutoffs → faster search
        
        
        std::vector<Candidate> candidates;
        candidates.reserve(moves.size());

        // Reuse evaluations from logging if available, otherwise compute now
        if (current_node && depth > 0 && !move_static_evals.empty()) {
            // Reuse pre-computed evaluations
            for (const auto& [move, score] : move_static_evals) {
                auto [valid, next_board] = sim::apply_move(board, move, player, rows, cols, score_cols);
                if (!valid) continue;
                candidates.push_back({score, move, std::move(next_board)});
            }
        } else {
            // Compute evaluations now
            for (const auto& m : moves) {
                auto [valid, next_board] = sim::apply_move(board, m, player, rows, cols, score_cols);
                if (!valid) continue;
                
                double score = eval::basic_eval(next_board, side_, rows, cols, score_cols, board_hist_);
                candidates.push_back({score, m, std::move(next_board)});
            }
        }

        // Sort candidates based on who is moving
        // MAX: sort high to low (best moves first)
        // MIN: sort low to high (worst moves for us first, which is best for opponent)
        std::sort(candidates.begin(), candidates.end(),
                  [is_maximizing](const Candidate& a, const Candidate& b) {
                      return is_maximizing ? (a.static_score > b.static_score)
                                           : (a.static_score < b.static_score);
                  });

        // Apply beam search: limit branching factor
        candidates = select_beam_with_focus(candidates, 20, false, 0, 0);
        // candidates.resize(std::min(candidates.size(), ((depth%2)*15)+beam_width_));

        // ==================== Recursive Search ====================
        
        if (is_maximizing) {
            // MAX node: trying to maximize score
            double best_score = -1e18;
            std::string next_player = util::opponent_of(player);
            std::shared_ptr<TreeNode> best_child = nullptr;

            for (size_t i = 0; i < candidates.size(); ++i) {
                // Track child index for logging
                size_t child_index = current_node ? current_node->children.size() : 0;

                // Recursive call
                double score = minimax_ab(
                    candidates[i].next_board,
                    next_player,
                    depth - 1,
                    rows, cols, score_cols,
                    alpha, beta,
                    candidates[i].move,
                    current_node
                );

                // Update best score
                if (score > best_score) {
                    best_score = score;
                    
                    // Track best child for logging
                    if (current_node && child_index < current_node->children.size()) {
                        best_child = current_node->children[child_index];
                    }
                }

                // Update alpha (MAX's best guaranteed score)
                alpha = std::max(alpha, score);

                // Beta cutoff: MIN won't allow this branch
                if (beta <= alpha) {
                    break; // Prune remaining moves
                }
            }

            // Finalize logging
            if (current_node) {
                if (best_child) {
                    logger.markBestChild(best_child);
                }
                logger.exitNode(current_node, best_score);
            }

            return best_score;

        } else {
            // MIN node: trying to minimize score (opponent's perspective)
            double best_score = 1e18;
            std::string next_player = util::opponent_of(player);
            std::shared_ptr<TreeNode> best_child = nullptr;

            for (size_t i = 0; i < candidates.size(); ++i) {
                // Track child index for logging
                size_t child_index = current_node ? current_node->children.size() : 0;

                // Recursive call
                double score = minimax_ab(
                    candidates[i].next_board,
                    next_player,
                    depth - 1,
                    rows, cols, score_cols,
                    alpha, beta,
                    candidates[i].move,
                    current_node
                );

                // Update best score (minimum for MIN)
                if (score < best_score) {
                    best_score = score;
                    
                    // Track best child for logging
                    if (current_node && child_index < current_node->children.size()) {
                        best_child = current_node->children[child_index];
                    }
                }

                // Update beta (MIN's best guaranteed score)
                beta = std::min(beta, score);

                // Alpha cutoff: MAX won't allow this branch
                if (beta <= alpha) {
                    break; // Prune remaining moves
                }
            }

            // Finalize logging
            if (current_node) {
                if (best_child) {
                    logger.markBestChild(best_child);
                }
                logger.exitNode(current_node, best_score);
            }

            return best_score;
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