#pragma once

#include <string>
#include <vector>
#include <map>

using Cell = std::map<std::string, std::string>;
using Board = std::vector<std::vector<Cell>>;

struct Move {
    std::string action;
    std::vector<int> from;
    std::vector<int> to;
    std::vector<int> pushed_to;
    std::string orientation;
};

// struct Candidate {
//     double static_score;  // Heuristic evaluation
//     Move move;            // The move itself
//     Board next_board;     // Resulting board state
// };