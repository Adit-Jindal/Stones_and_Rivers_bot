#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <random>
#include <optional>
#include <algorithm>
#include <queue>
#include <unordered_set>
#include <limits> 
#include "structures.hpp"      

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
        moves.push_back({"flip",{x,y},{},{}, "stone"});
        return moves;
    }

    inline std::vector<Move> get_valid_moves_for_piece(const Board& board,int x,int y,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
        std::vector<Move> all_moves;
        
        auto step = get_step_moves(board,x,y,player,rows,cols,score_cols);
        all_moves.insert(all_moves.end(),step.begin(),step.end());
        
        auto river_flow = get_river_flow_moves(board,x,y,player,rows,cols,score_cols);
        all_moves.insert(all_moves.end(),river_flow.begin(),river_flow.end());
        
        auto stone_push = get_stone_push_moves(board,x,y,player,rows,cols,score_cols);
        all_moves.insert(all_moves.end(),stone_push.begin(),stone_push.end());
        
        auto river_push = get_river_push_moves(board,x,y,player,rows,cols,score_cols);
        all_moves.insert(all_moves.end(),river_push.begin(),river_push.end());
        
        auto stone_flip = get_stone_flip_moves(board,x,y,player);
        all_moves.insert(all_moves.end(),stone_flip.begin(),stone_flip.end());
        
        auto river_transform = get_river_transform_moves(board,x,y,player);
        all_moves.insert(all_moves.end(),river_transform.begin(),river_transform.end());
        
        return all_moves;
    }

    inline std::vector<Move> generate_all_moves(const Board& board,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
        std::vector<Move> all;
        for(int y=0;y<rows;y++){
            for(int x=0;x<cols;x++){
                const Cell& c = board[y][x];
                if(!util::is_empty(c) && util::get_or(c,"owner")==player){
                    auto moves = get_valid_moves_for_piece(board,x,y,player,rows,cols,score_cols);
                    all.insert(all.end(),moves.begin(),moves.end());
                }
            }
        }
        return all;
    }

} 

// ----------------------------- Move Simulation -----------------------------
namespace sim {

    inline std::pair<bool,Board> apply_move(const Board& board,const Move& m,const std::string& player,int rows,int cols,const std::vector<int>& score_cols){
        Board b = board;
        
        if(m.action=="move"){
            auto [fx,fy] = std::make_tuple(m.from[0],m.from[1]);
            auto [tx,ty] = std::make_tuple(m.to[0],m.to[1]);
            if(!util::in_bounds(fx,fy,rows,cols)||!util::in_bounds(tx,ty,rows,cols)) return {false,b};
            if(util::is_empty(b[fy][fx])) return {false,b};
            if(!util::is_empty(b[ty][tx])) return {false,b};
            b[ty][tx] = b[fy][fx];
            b[fy][fx].clear();
            return {true,b};
        }
        else if(m.action=="push"){
            auto [fx,fy] = std::make_tuple(m.from[0],m.from[1]);
            auto [tx,ty] = std::make_tuple(m.to[0],m.to[1]);
            auto [px,py] = std::make_tuple(m.pushed_to[0],m.pushed_to[1]);
            if(!util::in_bounds(fx,fy,rows,cols)||!util::in_bounds(tx,ty,rows,cols)||!util::in_bounds(px,py,rows,cols)) return {false,b};
            if(util::is_empty(b[fy][fx])||util::is_empty(b[ty][tx])) return {false,b};
            if(!util::is_empty(b[py][px])) return {false,b};
            
            b[py][px] = b[ty][tx];
            b[ty][tx] = b[fy][fx];
            b[fy][fx].clear();
            
            if(m.orientation=="flip_after"){
                std::string ori = util::get_or(b[ty][tx],"orientation","horizontal");
                b[ty][tx]["orientation"] = (ori=="horizontal"?"vertical":"horizontal");
            }
            return {true,b};
        }
        else if(m.action=="flip"){
            auto [fx,fy] = std::make_tuple(m.from[0],m.from[1]);
            if(!util::in_bounds(fx,fy,rows,cols)) return {false,b};
            if(util::is_empty(b[fy][fx])) return {false,b};
            
            if(m.orientation=="stone"){
                b[fy][fx]["side"]="stone";
                b[fy][fx].erase("orientation");
            } else {
                b[fy][fx]["side"]="river";
                b[fy][fx]["orientation"]=m.orientation;
            }
            return {true,b};
        }
        return {false,b};
    }

} 

// ----------------------------- Evaluation Functions -----------------------------
namespace eval {

    inline std::string hash_board_simple(const Board& board, const std::string& player) {
        std::string h = player + ":";
        for (const auto& row : board) {
            for (const auto& cell : row) {
                if (util::is_empty(cell)) {
                    h += ".";
                } else {
                    std::string owner = util::get_or(cell, "owner", "?");
                    std::string side = util::get_or(cell, "side", "?");
                    h += owner[0];
                    h += side[0];
                }
            }
        }
        return h;
    }

    inline int count_stones_in_scoring_area(const Board& board, const std::string& player,
                                             int rows, int cols, const std::vector<int>& score_cols) {
        int count = 0;
        int target_row = (player == "circle" ? util::top_score_row() : util::bottom_score_row(rows));
        
        for (int x : score_cols) {
            const Cell& c = board[target_row][x];
            if (!util::is_empty(c) && 
                util::get_or(c, "owner") == player && 
                util::get_or(c, "side") == "stone") {
                count++;
            }
        }
        return count;
    }

    inline int count_rivers_in_scoring_area(const Board& board, const std::string& player,
                                             int rows, int cols, const std::vector<int>& score_cols) {
        int count = 0;
        int target_row = (player == "circle" ? util::top_score_row() : util::bottom_score_row(rows));
        
        for (int x : score_cols) {
            const Cell& c = board[target_row][x];
            if (!util::is_empty(c) && 
                util::get_or(c, "owner") == player && 
                util::get_or(c, "side") == "river") {
                count++;
            }
        }
        return count;
    }

    inline double eval_scoring_area(const Board& board, const std::string& player,
                                     int rows, int cols, const std::vector<int>& score_cols) {
        return static_cast<double>(count_stones_in_scoring_area(board, player, rows, cols, score_cols)+
                                   0.6*count_rivers_in_scoring_area(board, player, rows, cols, score_cols)); /////////////////////////////////////
    }

    inline double eval_scoring_proximity(const Board& board, const std::string& player,
                                          int rows, int cols, const std::vector<int>& score_cols) {
        double score = 0.0;
        int my_sa_row = (player == "circle" ? util::top_score_row() : util::bottom_score_row(rows));
        
        // Collect scoring area cells
        std::vector<std::pair<int,int>> sa_cells;
        for (int x : score_cols) {
            sa_cells.emplace_back(x, my_sa_row);
        }
        
        const std::vector<std::pair<int,int>> dirs{{1,0},{-1,0},{0,1},{0,-1}};
        
        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < cols; x++) {
                const Cell& p = board[y][x];
                if (util::is_empty(p) || util::get_or(p, "owner") != player) continue;
                // if (util::get_or(p, "side") != "stone") continue;
                
                // 1-move threats: stones adjacent to SA
                for (auto [dx, dy] : dirs) {
                    int nx = x + dx, ny = y + dy;
                    if (util::in_bounds(nx, ny, rows, cols) && util::is_empty(board[ny][nx])) {
                        if (std::find(sa_cells.begin(), sa_cells.end(), 
                                     std::make_pair(nx, ny)) != sa_cells.end()) {
                            score += 200.0; // Immediate scoring threat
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
                
                // Distance to nearest SA cell
                double min_sa_dist = 1e9;
                for (auto [sx, sy] : my_sa_cells) {
                    double dist = std::abs(x - sx) + std::abs(y - sy);
                    min_sa_dist = std::min(min_sa_dist, dist);
                }
                
                // Closer is better (inverse scoring)
                score += (rows + cols - min_sa_dist) * 2.0;
                
                // Distance to nearest opponent river
                if (!opp_river_cells.empty()) {
                    double min_opp_river_dist = 1e9;
                    for (auto [rx, ry] : opp_river_cells) {
                        double dist = std::abs(x - rx) + std::abs(y - ry);
                        min_opp_river_dist = std::min(min_opp_river_dist, dist);
                    }
                    
                    // Being near opponent rivers is good (can use them)
                    if (min_opp_river_dist <= 3) {
                        score += (4 - min_opp_river_dist) * 10.0;
                    }
                }
            }
        }
        
        return score;
    }

    inline double eval_river_flow_power(const Board& board, const std::string& player,
                                         int rows, int cols, const std::vector<int>& score_cols) {
        double score = 0.0;
        int my_sa_row = (player == "circle" ? util::top_score_row() : util::bottom_score_row(rows));
        
        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < cols; x++) {
                const Cell& p = board[y][x];
                if (util::is_empty(p)) continue;
                if (util::get_or(p, "side") != "river") continue;
                
                bool is_mine = (util::get_or(p, "owner") == player);
                
                // Calculate flow power for this river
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

    inline double comprehensive_eval(const Board& board, const std::string& me,
                                      int rows, int cols, const std::vector<int>& score_cols,
                                      const std::vector<std::string>& board_hist) {
        std::string opp = util::opponent_of(me);
        
        // Determine game stage
        int self_scored = count_stones_in_scoring_area(board,me, rows, cols, score_cols)+count_rivers_in_scoring_area(board,me, rows, cols, score_cols);
        int opp_scored = count_stones_in_scoring_area(board,opp, rows, cols, score_cols)+count_rivers_in_scoring_area(board,opp, rows, cols, score_cols);
        int total_scored = self_scored + opp_scored;
        int required_to_win = score_cols.size();
        
        enum Stage { EARLY, MID, LATE, CRITICAL };
        Stage stage; //////////////////////////////////////////////////////////////////////
        if (total_scored == 0) {
            stage = EARLY;
        } else if (self_scored>1 || opp_scored>1 || total_scored < required_to_win) {
            stage = MID;
        } else if (total_scored < 2*required_to_win - 2 || opp_scored>required_to_win - 2 || self_scored>required_to_win - 2) {
            stage = LATE;
        } else {
            stage = CRITICAL;
        }
        
        // Stage-adaptive weights
        double W_SCORING, W_PROXIMITY, W_MOBILITY, W_RIVERS, W_OPP_PROX, W_CLUSTER, W_DISTANCE, W_FLOW;
        
        switch (stage) {
            case EARLY:
                W_SCORING = 700000;    // Build position
                W_PROXIMITY = 500;
                W_MOBILITY = 40;
                W_RIVERS = 100.5;     // Rivers crucial early
                W_OPP_PROX = 30;
                W_CLUSTER = 90;
                W_DISTANCE = 40;
                W_FLOW = 50;
                break;
            case MID:
                W_SCORING = 500000;   // Scoring becomes important
                W_PROXIMITY = 500;
                W_MOBILITY = 30;
                W_RIVERS = 80;
                W_OPP_PROX = 30;
                W_CLUSTER = 70;
                W_DISTANCE = 30;
                W_FLOW = 40;
                break;
            case LATE:
                W_SCORING = 600000;  // Race to win
                W_PROXIMITY = 400;
                W_MOBILITY = 20;
                W_RIVERS = 50;
                W_OPP_PROX = 50;
                W_CLUSTER = 40;
                W_DISTANCE = 30;
                W_FLOW = 70;
                break;
            case CRITICAL:
                W_SCORING = 700000;  // Only scoring matters ////////////////////////////////////////
                W_PROXIMITY = 500;
                W_MOBILITY = 10;
                W_RIVERS = 35;
                W_OPP_PROX = 30;
                W_CLUSTER = 40;
                W_DISTANCE = 50;
                W_FLOW = 20;
                break;
        }
        
        // Calculate components for me
        double my_score = ((count_stones_in_scoring_area(board, me, rows, cols, score_cols) >= required_to_win) ? 2000000 : 0 )+
            W_SCORING * eval_scoring_area(board, me, rows, cols, score_cols) +
            W_PROXIMITY * eval_scoring_proximity(board, me, rows, cols, score_cols) +
            W_MOBILITY * eval_strategic_mobility(board, me, rows, cols, score_cols) +
            W_RIVERS * eval_river_network(board, me, rows, cols, score_cols) +
            W_OPP_PROX * eval_stone_opponent_proximity(board, me, rows, cols, score_cols) +
            W_CLUSTER * eval_stone_clustering(board, me, rows, cols, score_cols) +
            W_DISTANCE * eval_distance_heuristic(board, me, rows, cols, score_cols) +
            W_FLOW * eval_river_flow_power(board, me, rows, cols, score_cols);
        
        // Calculate components for opponent
        double opp_score = ((count_stones_in_scoring_area(board, opp, rows, cols, score_cols) >= required_to_win) ? 1000000 : 0 )+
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

    inline double basic_eval(const Board& board, const std::string& me,
                             int rows, int cols, const std::vector<int>& score_cols,
                             const std::vector<std::string>& board_hist) {
        return comprehensive_eval(board, me, rows, cols, score_cols, board_hist);
    }

} 

// ----------------------------- Main Agent Class -----------------------------
class StudentAgent {
    public:
        explicit StudentAgent(std::string side)
            : side_(std::move(side))
            , rd_()
            , gen_(rd_())
            , depth_(3)
            , beam_width_(20)
            , max_history_(10)
            , greedy_probability_(0.05)
            , move_count_(0)
        {
        }

        Move choose(const Board& board, int rows, int cols, const std::vector<int>& score_cols,
                    float current_player_time, float opponent_time)
        {
            // Strategy: Try greedy move with probability p_greedy
            if (random01_() < greedy_probability_) {
                auto mv = greedy_move(board, rows, cols, score_cols);
                if (mv.has_value()) {
                    record_state(board);
                    move_count_++;
                    return *mv;
                }
            }
            record_state(board);

            // Generate all legal moves for current position
            auto moves = gen::generate_all_moves(board, side_, rows, cols, score_cols);
            
            // Handle edge case: no legal moves available
            if (moves.empty()) {
                move_count_++;
                return {"move", {0,0}, {0,0}, {}, ""};
            }

            // Initialize minimax search at root
            double best_score = -1e18;
            Move best_move = moves[0];
            std::string opponent = util::opponent_of(side_);
            double alpha = -1e18;
            double beta = 1e18;

            // Evaluate and sort all moves (single evaluation per move)
            std::vector<Candidate> candidates;
            candidates.reserve(moves.size());

            for (const auto& m : moves) {
                auto [valid, next_board] = sim::apply_move(board, m, side_, rows, cols, score_cols);
                if (!valid) continue;
                
                // Evaluate once - this score is used for ordering only
                double score = eval::basic_eval(next_board, side_, rows, cols, score_cols, board_hist_);
                candidates.push_back({score, m, std::move(next_board)});
            }

            // Sort candidates by static eval (best first for better alpha-beta pruning)
            std::sort(candidates.begin(), candidates.end(), 
                    [](const Candidate& a, const Candidate& b) { 
                        return a.static_score > b.static_score; 
                    });

            // Apply beam search: only consider top N moves (simplified from select_beam_with_focus)
            if (candidates.size() > beam_width_) {
                candidates.resize(beam_width_);
            }

            // Evaluate each candidate move with minimax search
            for (size_t i = 0; i < candidates.size(); ++i) {
                double score = minimax_ab(
                    candidates[i].next_board,
                    opponent,
                    depth_ - 1,
                    rows, cols, score_cols,
                    alpha, beta,
                    candidates[i].move
                );

                // Update best move if this is better
                if (score > best_score) {
                    best_score = score;
                    best_move = candidates[i].move;
                }

                // Update alpha for pruning
                alpha = std::max(alpha, score);
                
                // Beta cutoff
                if (beta <= alpha) {
                    break;
                }
            }

            // Avoid repeating last move if possible
            // if (best_move == last_move_) {
            //     for (auto c : candidates) {
            //         if (c.move == best_move) {
            //             candidates.erase(std::remove(candidates.begin(), candidates.end(), c), candidates.end());
            //             break;
            //         }
            //     }
            //     for (size_t i = 0; i < candidates.size(); ++i) {
            //         double score = minimax_ab(
            //             candidates[i].next_board,
            //             opponent,
            //             depth_ - 1,
            //             rows, cols, score_cols,
            //             alpha, beta,
            //             candidates[i].move
            //         );

            //         // Update best move if this is better
            //         if (score > best_score) {
            //             best_score = score;
            //             best_move = candidates[i].move;
            //         }

            //         // Update alpha for pruning
            //         alpha = std::max(alpha, score);
                    
            //         // Beta cutoff
            //         if (beta <= alpha) {
            //             break;
            //         }
            //     }
            // }
            // last_move_ = best_move;

            // Update history and return best move
            // record_state(board);
            move_count_++;
            return best_move;
        }

    private:
    // Member Variables
    std::string side_;
    std::random_device rd_;
    std::mt19937 gen_;
    int depth_;
    size_t beam_width_;
    size_t max_history_;
    double greedy_probability_;
    int move_count_;
    std::vector<std::string> board_hist_;
    Move last_move_;

    double random01_() {
        std::uniform_real_distribution<double> dist(0.0, 1.0);
        return dist(gen_);
    }

    void record_state(const Board& board) {
        std::string hash = eval::hash_board_simple(board, side_);
        if (std::find(board_hist_.begin(), board_hist_.end(), hash) == board_hist_.end()) {
            board_hist_.push_back(hash);
        }
        
        if (board_hist_.size() > max_history_) {
            board_hist_.erase(board_hist_.begin());
        }
    }
    bool check_previous_state(const Board& board) {
        std::string hash = eval::hash_board_simple(board, side_);
        return std::find(board_hist_.begin(), board_hist_.end(), hash) != board_hist_.end();
    }

    std::optional<Move> greedy_move(const Board& board, int rows, int cols, 
                                     const std::vector<int>& score_cols) {
        auto moves = gen::generate_all_moves(board, side_, rows, cols, score_cols);
        if (moves.empty()) return std::nullopt;

        Move best_move = moves[0];
        double best_score = -1e18;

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

        // OPTIMIZATION: Assume input is already sorted (avoid redundant sort)
        // The caller (minimax_ab/choose) already sorted candidates by static_score
        const std::vector<Candidate>& sorted = all_moves;

        // Always pick top 10 by score
        int primary_limit = std::min<int>(10, (int)sorted.size());
        for (int i = 0; i < primary_limit; ++i) {
            selected.push_back(sorted[i]);
        }

        // Focus mode: pick next top moves near (fx, fy)
        if (focus_mode && focus_x >= 0 && focus_y >= 0) {
            for (int i = primary_limit; i < (int)sorted.size() && (int)selected.size() < beam_width; ++i) {
                const auto& mv = sorted[i];
                const auto& f = mv.move.from;
                const auto& t = mv.move.to;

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
        // Default mode: bias toward river-forming moves
        else {
            for (int i = primary_limit; i < (int)sorted.size() && (int)selected.size() < beam_width; ++i) {
                const auto& mv = sorted[i];
                if (mv.move.action == "flip" && !mv.move.orientation.empty()) {
                    selected.push_back(mv);
                }
            }
        }

        // If still under beam width, fill remaining with next best moves
        // Note: We need to avoid duplicates from the tactical/focus phase
        for (int i = primary_limit; i < (int)sorted.size() && (int)selected.size() < beam_width; ++i) {
            // Check if this move was already added in focus/tactical phase
            bool already_added = false;
            if ((int)selected.size() > primary_limit) {
                // Only check the moves added after primary_limit
                for (int j = primary_limit; j < (int)selected.size(); ++j) {
                    // Compare by pointer (same object in sorted array)
                    if (&selected[j] == &sorted[i]) {
                        already_added = true;
                        break;
                    }
                }
            }
            
            if (!already_added) {
                selected.push_back(sorted[i]);
            }
        }

        return selected;
    }

    double minimax_ab(const Board& board, const std::string& player, int depth,
                      int rows, int cols, const std::vector<int>& score_cols,
                      double alpha, double beta,
                      const Move& parent_move)
    {
        bool is_maximizing = (player == side_);
        
        // Base case 1: Reached depth limit
        if (depth <= 0) {
            return eval::basic_eval(board, side_, rows, cols, score_cols, board_hist_);
        }

        // Generate all legal moves
        auto moves = gen::generate_all_moves(board, player, rows, cols, score_cols);

        // Base case 2: No legal moves (terminal state)
        if (moves.empty()) {
            return eval::basic_eval(board, side_, rows, cols, score_cols, board_hist_);
        }

        // Move Ordering: Generate candidates with board states
        // We evaluate each position ONCE here and reuse the board state
        std::vector<Candidate> candidates;
        candidates.reserve(moves.size());

        for (const auto& m : moves) {
            auto [valid, next_board] = sim::apply_move(board, m, player, rows, cols, score_cols);
            if (!valid) continue;
            
            // Single evaluation per position - this is used for sorting only
            double score = eval::basic_eval(next_board, side_, rows, cols, score_cols, board_hist_);
            candidates.push_back({score, m, std::move(next_board)});
        }

        // Sort candidates based on who is moving
        // MAX: high scores first, MIN: low scores first (for better pruning)
        std::sort(candidates.begin(), candidates.end(),
                  [is_maximizing](const Candidate& a, const Candidate& b) {
                      return is_maximizing ? (a.static_score > b.static_score)
                                           : (a.static_score < b.static_score);
                  });

        // Apply beam search: limit branching factor to top candidates
        if (candidates.size() > beam_width_) {
            candidates.resize(beam_width_);
        }

        // Recursive Search
        if (is_maximizing) {
            double best_score = -1e18;
            std::string next_player = util::opponent_of(player);

            for (size_t i = 0; i < candidates.size(); ++i) {
                // Recurse with the pre-computed next_board (no re-evaluation needed)
                double score = minimax_ab(
                    candidates[i].next_board,
                    next_player,
                    depth - 1,
                    rows, cols, score_cols,
                    alpha, beta,
                    candidates[i].move
                );

                best_score = std::max(best_score, score);
                alpha = std::max(alpha, score);

                // Beta cutoff: opponent won't allow this branch
                if (beta <= alpha) {
                    break; // Prune remaining moves
                }
            }

            return best_score;

        } else {
            double best_score = 1e18;
            std::string next_player = util::opponent_of(player);

            for (size_t i = 0; i < candidates.size(); ++i) {
                // Recurse with the pre-computed next_board (no re-evaluation needed)
                double score = minimax_ab(
                    candidates[i].next_board,
                    next_player,
                    depth - 1,
                    rows, cols, score_cols,
                    alpha, beta,
                    candidates[i].move
                );

                best_score = std::min(best_score, score);
                beta = std::min(beta, score);

                // Alpha cutoff: we won't allow this branch
                if (beta <= alpha) {
                    break; // Prune remaining moves
                }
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