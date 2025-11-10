#include "minimax_logger.hpp"
#include "board.hpp"
#include "evaluate.hpp"
#include <sys/stat.h>
#include <iostream>
#include <sstream>
#include <iomanip>

// Helper to get heuristic breakdown
std::vector<std::pair<std::string, double>> getHeuristicBreakdown(Board& board, const std::string& player) {
    BoardEvaluator evaluator(player);
    auto result = evaluator.computeBoardValueLOGGING(board);
    return result.second; // Return the components vector
}

void MinimaxLogger::startNewTree(const std::string& board_ascii) {
    root_board_ascii = board_ascii;
    node_stack.clear();
    
    mode_t mode = 0755;
    
    // Split path and create each level
    std::string path = "";
    std::istringstream iss(output_dir);
    std::string token;
    
    while (std::getline(iss, token, '/')) {
        if (token.empty()) {
            path += "/";
            continue;
        }
        path += token + "/";
        mkdir(path.c_str(), mode);  // Ignores error if exists
    }
}

std::shared_ptr<TreeNode> MinimaxLogger::createRootNode(Board& board, int depth, double alpha, double beta, bool is_max, const std::vector<MovePiece>& legalMoves, const std::vector<std::pair<MovePiece, double>>& move_evals) {
    if (!enabled) return nullptr;
    
    auto node = std::make_shared<TreeNode>();
    node->node_id = node_counter++;
    node->depth = depth;
    node->is_maximizing = is_max;
    node->alpha = alpha;
    node->beta = beta;
    node->eval_score = 0.0;
    node->is_root = true;
    node->is_best_child = false;
    node->was_pruned = false;
    node->legal_moves = legalMoves;

    for (const auto& [move, eval] : move_evals) {
        std::string move_key = move.action + "_" + 
                              std::to_string(move.from.empty() ? -1 : move.from[0]) + "_" +
                              std::to_string(move.from.empty() ? -1 : move.from[1]) + "_" +
                              std::to_string(move.to.empty() ? -1 : move.to[0]) + "_" +
                              std::to_string(move.to.empty() ? -1 : move.to[1]);
        node->move_evaluations[move_key] = eval;
    }
    
    root = node;
    return node;
}

std::shared_ptr<TreeNode> MinimaxLogger::createChildNode(Board& board, const MovePiece& move, int depth, double alpha, double beta, bool is_max, const std::vector<MovePiece>& legalMoves, const std::vector<std::pair<MovePiece, double>>& move_evals) {
    if (!enabled) return nullptr;
    
    auto node = std::make_shared<TreeNode>();
    node->node_id = node_counter++;
    node->depth = depth;
    node->is_maximizing = is_max;
    node->alpha = alpha;
    node->beta = beta;
    node->eval_score = 0.0;
    node->move_from_parent = move;
    node->is_root = false;
    node->is_best_child = false;
    node->was_pruned = false;
    node->legal_moves = legalMoves;

    for (const auto& [move, eval] : move_evals) {
        std::string move_key = move.action + "_" + 
                              std::to_string(move.from.empty() ? -1 : move.from[0]) + "_" +
                              std::to_string(move.from.empty() ? -1 : move.from[1]) + "_" +
                              std::to_string(move.to.empty() ? -1 : move.to[0]) + "_" +
                              std::to_string(move.to.empty() ? -1 : move.to[1]);
        node->move_evaluations[move_key] = eval;
    }
    
    return node;
}

void MinimaxLogger::enterNode(std::shared_ptr<TreeNode> node) {
    if (!enabled || !node) return;
    
    // Add as child to current node if we have a parent
    if (!node_stack.empty()) {
        node_stack.back()->children.push_back(node);
    }
    
    node_stack.push_back(node);
}

void MinimaxLogger::exitNode(std::shared_ptr<TreeNode> node, double value) {
    if (!enabled || !node) return;
    
    node->eval_score = value;
    
    if (!node_stack.empty() && node_stack.back() == node) {
        node_stack.pop_back();
    }
}

void MinimaxLogger::markPruned(std::shared_ptr<TreeNode> node) {
    if (!enabled || !node) return;
    node->was_pruned = true;
}

void MinimaxLogger::markBestChild(std::shared_ptr<TreeNode> node) {
    if (!enabled || !node) return;
    node->is_best_child = true;
}

std::string MinimaxLogger::getIndent(int level) {
    return std::string(level * 2, ' ');
}

std::string MinimaxLogger::escapeJSON(const std::string& s) {
    std::string result;
    for (char c : s) {
        switch (c) {
            case '"': result += "\\\""; break;
            case '\\': result += "\\\\"; break;
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            case '\t': result += "\\t"; break;
            default: result += c;
        }
    }
    return result;
}

void MinimaxLogger::nodeToJSON(std::ofstream& out, const std::shared_ptr<TreeNode>& node, int indent_level) {
    std::string ind = getIndent(indent_level);
    
    out << ind << "{\n";
    out << ind << "  \"node_id\": " << node->node_id << ",\n";
    out << ind << "  \"depth\": " << node->depth << ",\n";
    out << ind << "  \"is_maximizing\": " << (node->is_maximizing ? "true" : "false") << ",\n";
    out << ind << "  \"alpha\": " << node->alpha << ",\n";
    out << ind << "  \"beta\": " << node->beta << ",\n";
    out << ind << "  \"eval_score\": " << node->eval_score << ",\n";
    out << ind << "  \"is_root\": " << (node->is_root ? "true" : "false") << ",\n";
    out << ind << "  \"is_best_child\": " << (node->is_best_child ? "true" : "false") << ",\n";
    out << ind << "  \"was_pruned\": " << (node->was_pruned ? "true" : "false") << ",\n";
    
    // Move information
    if (!node->is_root) {
        out << ind << "  \"move\": {\n";
        out << ind << "    \"action\": \"" << escapeJSON(node->move_from_parent.action) << "\",\n";
        out << ind << "    \"from\": [";
        if (!node->move_from_parent.from.empty()) {
            out << node->move_from_parent.from[0] << ", " << node->move_from_parent.from[1];
        }
        out << "],\n";
        out << ind << "    \"to\": [";
        if (!node->move_from_parent.to.empty()) {
            out << node->move_from_parent.to[0] << ", " << node->move_from_parent.to[1];
        }
        out << "],\n";
        out << ind << "    \"pushed_to\": [";  // ← IMPORTANT for push moves
        if (!node->move_from_parent.pushed_to.empty()) {
            out << node->move_from_parent.pushed_to[0] << ", " << node->move_from_parent.pushed_to[1];
        }
        out << "],\n";
        out << ind << "    \"orientation\": \"" << escapeJSON(node->move_from_parent.orientation) << "\"\n";
        out << ind << "  },\n";
    }
    
    // Heuristic components
    out << ind << "  \"heuristics\": {\n";
    for (size_t i = 0; i < node->heuristic_components.size(); i++) {
        out << ind << "    \"" << escapeJSON(node->heuristic_components[i].first) << "\": " 
            << std::fixed << std::setprecision(2) << node->heuristic_components[i].second;
        if (i < node->heuristic_components.size() - 1) out << ",";
        out << "\n";
    }
    out << ind << "  },\n";

    // ================== ADD THIS NEW BLOCK ==================
    out << ind << "  \"legal_moves_count\": " << node->legal_moves.size() << ",\n";
    out << ind << "  \"legal_moves\": [\n";
    for (size_t i = 0; i < node->legal_moves.size(); i++) {
        const auto& m = node->legal_moves[i];

        std::string move_key = m.action + "_" + 
                              std::to_string(m.from.empty() ? -1 : m.from[0]) + "_" +
                              std::to_string(m.from.empty() ? -1 : m.from[1]) + "_" +
                              std::to_string(m.to.empty() ? -1 : m.to[0]) + "_" +
                              std::to_string(m.to.empty() ? -1 : m.to[1]);
        
        double eval_score = 0.0;
        auto it = node->move_evaluations.find(move_key);
        if (it != node->move_evaluations.end()) {
            eval_score = it->second;
        }

        out << ind << "    {\n";
        out << ind << "      \"action\": \"" << escapeJSON(m.action) << "\",\n";
        out << ind << "      \"from\": [" << (m.from.empty() ? "" : std::to_string(m.from[0])) << (m.from.empty() ? "" : ", ") << (m.from.empty() ? "" : std::to_string(m.from[1])) << "],\n";
        out << ind << "      \"to\": [" << (m.to.empty() ? "" : std::to_string(m.to[0])) << (m.to.empty() ? "" : ", ") << (m.to.empty() ? "" : std::to_string(m.to[1])) << "],\n";
        out << ind << "      \"pushed_to\": [" << (m.pushed_to.empty() ? "" : std::to_string(m.pushed_to[0])) << (m.pushed_to.empty() ? "" : ", ") << (m.pushed_to.empty() ? "" : std::to_string(m.pushed_to[1])) << "],\n";
        out << ind << "      \"orientation\": \"" << escapeJSON(m.orientation) << "\",\n";
        out << ind << "      \"static_eval\": " << eval_score << "\n";
        out << ind << "    }";
        if (i < node->legal_moves.size() - 1) out << ",";
        out << "\n";
    }
    out << ind << "  ],\n";
    // ========================================================
    
    // Children
    out << ind << "  \"children\": [\n";
    for (size_t i = 0; i < node->children.size(); i++) {
        nodeToJSON(out, node->children[i], indent_level + 2);
        if (i < node->children.size() - 1) out << ",";
        out << "\n";
    }
    out << ind << "  ]\n";
    out << ind << "}";
}

void MinimaxLogger::exportToJSON(const std::string& filename) {
    if (!enabled || !root) return;
    
    std::string filepath = output_dir + filename;
    std::ofstream out(filepath);
    
    if (!out.is_open()) {
        std::cerr << "Failed to open " << filepath << " for writing\n";
        return;
    }
    
    out << "{\n";
    out << "  \"move_number\": " << target_move_number << ",\n";
    out << "  \"root_board\": \"" << escapeJSON(root_board_ascii) << "\",\n";
    out << "  \"tree\": ";
    
    nodeToJSON(out, root, 1);
    
    out << "\n}\n";
    out.close();
    
    std::cout << "Minimax tree exported to: " << filepath << std::endl;
}