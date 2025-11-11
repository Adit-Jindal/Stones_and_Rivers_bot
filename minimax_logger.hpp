#pragma once

#include <string>
#include <vector>
#include <memory>
#include <fstream>
#include <map>
#include <iostream>
#include <unordered_map> 
#include "structures.hpp" 

struct TreeNode {
    int node_id;
    int depth;
    bool is_maximizing;
    double alpha;
    double beta;
    double eval_score;
    std::vector<Move> legal_moves; 
    Move move_from_parent; 
    bool is_root;
    
    std::vector<std::pair<std::string, double>> heuristic_components;
    std::unordered_map<std::string, double> move_evaluations;
    
    std::vector<std::shared_ptr<TreeNode>> children;
    bool is_best_child;
    bool was_pruned;
};

class MinimaxLogger {
private:
    bool enabled;
    int target_move_number;
    int current_move_count;
    std::shared_ptr<TreeNode> root;
    std::shared_ptr<TreeNode> current_node;
    int node_counter;
    std::string root_board_ascii;
    std::vector<std::shared_ptr<TreeNode>> node_stack;
    
public:
    std::string output_dir;
    MinimaxLogger(): enabled(false),target_move_number(-1), current_move_count(0),node_counter(0),output_dir("./minimax_logs/") {}
    
    void setTargetMove(int move_num) {
        target_move_number = move_num;
    }

    int getTargetMove() const { 
        return target_move_number;
    }
    
    void incrementMoveCount() {
        current_move_count++;
        if (current_move_count == target_move_number) {
            std::cout << "Enabling Minimax Logger at move " << current_move_count << std::endl;
            enabled = true;
            node_counter = 0;
        }
    }
    
    bool isEnabled() const {
        return enabled;
    }
    
    void startNewTree(const std::string& board_ascii);
    
    // Updated to use our types
    std::shared_ptr<TreeNode> createRootNode(
        const Board& board, int depth, double alpha, double beta, bool is_max, 
        const std::vector<Move>& legalMoves, 
        const std::vector<std::pair<Move, double>>& move_evals
    );
    
    std::shared_ptr<TreeNode> createChildNode(
        const Board& board, const Move& move, int depth, double alpha, double beta, bool is_max, 
        const std::vector<Move>& legalMoves, 
        const std::vector<std::pair<Move, double>>& move_evals
    );
    
    void enterNode(std::shared_ptr<TreeNode> node);
    void exitNode(std::shared_ptr<TreeNode> node, double value);
    void markPruned(std::shared_ptr<TreeNode> node);
    void markBestChild(std::shared_ptr<TreeNode> node);
    
    void exportToJSON(const std::string& filename);
    
    void reset() {
        if (enabled) {
            enabled = false;
            root = nullptr;
            node_stack.clear();
        }
    }
    
private:
    void nodeToJSON(std::ofstream& out, const std::shared_ptr<TreeNode>& node, int indent_level);
    std::string getIndent(int level);
    std::string escapeJSON(const std::string& s);
};

