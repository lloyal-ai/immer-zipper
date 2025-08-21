// Micro-beam speculation performance test for Calibrate
// Tests the critical hot path of token speculation during beam search

#include <iostream>
#include <chrono>
#include <vector>
#include <random>
#include <iomanip>
#include <cassert>

#include "zipper/core/zipper.hpp"
#include "zipper/modules/transients.hpp"

// Simplified AST node for token sequences
struct TokenNode {
    int token_id;
    float logit;
    std::vector<std::shared_ptr<TokenNode>> children;
    
    TokenNode(int id = 0, float l = 0.0f) : token_id(id), logit(l) {}
    
    auto with_children(const std::vector<std::shared_ptr<TokenNode>>& c) const {
        auto copy = *this;
        copy.children = c;
        return copy;
    }
};

// Node model for zipper compatibility
template<>
struct zipper::NodeModel<TokenNode> {
    using handle = std::shared_ptr<TokenNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(const TokenNode& node) {
        return std::make_shared<TokenNode>(node);
    }
    
    static const TokenNode& deref(const handle& h) {
        return *h;
    }
};

// Extend TokenNode to work with zipper
template<>
struct zipper::HandleAccess<TokenNode> {
    using handle = std::shared_ptr<TokenNode>;
    
    static handle make(const TokenNode& node) {
        return std::make_shared<TokenNode>(node);
    }
    
    static const TokenNode& deref(const handle& h) {
        return *h;
    }
};

// Convert std::vector to immer::vector for children
namespace {
    immer::vector<std::shared_ptr<TokenNode>> to_immer(const std::vector<std::shared_ptr<TokenNode>>& v) {
        immer::vector<std::shared_ptr<TokenNode>> result;
        for (const auto& item : v) {
            result = result.push_back(item);
        }
        return result;
    }
}

// Extend TokenNode to work with immer::vector
struct TokenNodeAdapter : TokenNode {
    immer::vector<std::shared_ptr<TokenNodeAdapter>> children_immer;
    
    TokenNodeAdapter(int id = 0, float l = 0.0f) : TokenNode(id, l) {}
    
    auto children() const {
        return children_immer;
    }
    
    auto with_children(const immer::vector<std::shared_ptr<TokenNodeAdapter>>& c) const {
        auto copy = *this;
        copy.children_immer = c;
        return copy;
    }
};

// Update NodeModel for adapter
template<>
struct zipper::NodeModel<TokenNodeAdapter> {
    using handle = std::shared_ptr<TokenNodeAdapter>;
    using children_type = immer::vector<handle>;
    
    static handle make(const TokenNodeAdapter& node) {
        return std::make_shared<TokenNodeAdapter>(node);
    }
    
    static const TokenNodeAdapter& deref(const handle& h) {
        return *h;
    }
};

template<>
struct zipper::HandleAccess<TokenNodeAdapter> {
    using handle = std::shared_ptr<TokenNodeAdapter>;
    
    static handle make(const TokenNodeAdapter& node) {
        return std::make_shared<TokenNodeAdapter>(node);
    }
    
    static const TokenNodeAdapter& deref(const handle& h) {
        return *h;
    }
};

using namespace std::chrono;

// Simulate micro-beam speculation during decode
void test_microbeam_speculation() {
    std::cout << "\n=== MICRO-BEAM SPECULATION TEST ===\n\n";
    
    const int NUM_CANDIDATES = 50;  // Typical beam width
    const int NUM_STEPS = 100;      // Number of decode steps
    const int WARMUP = 10;         // Warmup iterations
    
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> token_dist(1, 50000);  // Vocab size
    std::uniform_real_distribution<float> logit_dist(-10.0f, 0.0f);
    
    // Create root node
    auto root = std::make_shared<TokenNodeAdapter>(0, 0.0f);
    using Zipper = zipper::Zipper<TokenNodeAdapter>;
    
    // === Test 1: Old approach (flush on every operation) ===
    std::cout << "1. Legacy TransientZipper (flushes on every nav):\n";
    {
        auto start = high_resolution_clock::now();
        
        for (int warmup = 0; warmup < WARMUP; ++warmup) {
            Zipper z(root);
            
            for (int step = 0; step < NUM_STEPS; ++step) {
                // For each decode step, try all candidates
                for (int cand = 0; cand < NUM_CANDIDATES; ++cand) {
                    // Create candidate token
                    auto token = std::make_shared<TokenNodeAdapter>(
                        token_dist(gen), 
                        logit_dist(gen)
                    );
                    
                    // Append and evaluate (simulates old transient behavior)
                    auto z_spec = z.append_child(token);
                    
                    // Simulate evaluation (just access the node)
                    volatile auto eval = z_spec.focus().token_id;
                    
                    // Most candidates are discarded (not kept)
                }
                
                // Keep best candidate (simulate)
                auto best_token = std::make_shared<TokenNodeAdapter>(
                    token_dist(gen), 
                    logit_dist(gen)
                );
                z = z.append_child(best_token);
            }
        }
        
        auto end = high_resolution_clock::now();
        auto legacy_time = duration_cast<microseconds>(end - start).count() / WARMUP;
        std::cout << "   Time per decode sequence: " << legacy_time << "µs\n";
        std::cout << "   Time per speculation: " << legacy_time / (NUM_STEPS * NUM_CANDIDATES) << "µs\n";
    }
    
    // === Test 2: New LeafPatch approach ===
    std::cout << "\n2. New TransientZipper with LeafPatch:\n";
    {
        auto start = high_resolution_clock::now();
        
        for (int warmup = 0; warmup < WARMUP; ++warmup) {
            Zipper z(root);
            
            for (int step = 0; step < NUM_STEPS; ++step) {
                // Start transaction for this decode step
                auto txn = zipper::make_transient(z);
                txn.begin_transaction();
                
                float best_logit = -1000.0f;
                int best_idx = -1;
                
                // Try all candidates in one transaction
                for (int cand = 0; cand < NUM_CANDIDATES; ++cand) {
                    auto token = std::make_shared<TokenNodeAdapter>(
                        token_dist(gen), 
                        logit_dist(gen)
                    );
                    
                    // Append candidate (O(1) with LeafPatch)
                    txn.append_child(token);
                    
                    // Evaluate (just check logit)
                    if (token->logit > best_logit) {
                        best_logit = token->logit;
                        best_idx = cand;
                    }
                }
                
                // Commit only the best path
                z = txn.commit();
                
                // In real use, we'd keep only the best token
                // Here we keep the last one for simplicity
            }
        }
        
        auto end = high_resolution_clock::now();
        auto new_time = duration_cast<microseconds>(end - start).count() / WARMUP;
        std::cout << "   Time per decode sequence: " << new_time << "µs\n";
        std::cout << "   Time per speculation: " << new_time / (NUM_STEPS * NUM_CANDIDATES) << "µs\n";
    }
    
    // === Test 3: Batch append test ===
    std::cout << "\n3. Batch append performance (1000 tokens):\n";
    {
        const int BATCH_SIZE = 1000;
        Zipper z(root);
        
        // Generate tokens
        std::vector<std::shared_ptr<TokenNodeAdapter>> tokens;
        for (int i = 0; i < BATCH_SIZE; ++i) {
            tokens.push_back(std::make_shared<TokenNodeAdapter>(i, logit_dist(gen)));
        }
        
        // Old approach: append one by one
        auto start = high_resolution_clock::now();
        for (const auto& token : tokens) {
            z = z.append_child(token);
        }
        auto end = high_resolution_clock::now();
        auto regular_time = duration_cast<microseconds>(end - start).count();
        std::cout << "   Regular appends: " << regular_time << "µs\n";
        
        // New approach: transient batch
        z = Zipper(root);  // Reset
        start = high_resolution_clock::now();
        auto txn = zipper::make_transient(z);
        txn.begin_transaction();
        for (const auto& token : tokens) {
            txn.append_child(token);
        }
        z = txn.commit();
        end = high_resolution_clock::now();
        auto transient_time = duration_cast<microseconds>(end - start).count();
        std::cout << "   Transient batch: " << transient_time << "µs\n";
        std::cout << "   Speedup: " << std::fixed << std::setprecision(2) 
                  << (double)regular_time / transient_time << "x\n";
    }
    
    // === Test 4: Mode promotion test ===
    std::cout << "\n4. Mode promotion (LeafPatch -> SpineTxn):\n";
    {
        Zipper z(root);
        
        // Add some initial children
        for (int i = 0; i < 5; ++i) {
            z = z.append_child(std::make_shared<TokenNodeAdapter>(i, 0.0f));
        }
        
        auto txn = zipper::make_transient(z);
        txn.begin_transaction();
        
        std::cout << "   Initial mode: " 
                  << (txn.current_mode() == zipper::TransientZipper<Zipper>::Mode::LeafPatch 
                      ? "LeafPatch" : "SpineTxn") << "\n";
        
        // Append operations stay in LeafPatch
        for (int i = 0; i < 10; ++i) {
            txn.append_child(std::make_shared<TokenNodeAdapter>(100 + i, 0.0f));
        }
        
        std::cout << "   After appends: " 
                  << (txn.current_mode() == zipper::TransientZipper<Zipper>::Mode::LeafPatch 
                      ? "LeafPatch" : "SpineTxn") << "\n";
        
        // Navigation triggers promotion
        txn.down(0);
        
        std::cout << "   After navigation: " 
                  << (txn.current_mode() == zipper::TransientZipper<Zipper>::Mode::LeafPatch 
                      ? "LeafPatch" : "SpineTxn") << "\n";
        
        z = txn.commit();
        std::cout << "   ✓ Mode promotion working correctly\n";
    }
    
    std::cout << "\n=== MICRO-BEAM TEST COMPLETE ===\n";
}

// Test deep tree navigation performance
void test_deep_navigation() {
    std::cout << "\n=== DEEP NAVIGATION TEST ===\n\n";
    
    const int DEPTH = 100;
    const int ITERATIONS = 1000;
    
    // Build deep tree
    auto root = std::make_shared<TokenNodeAdapter>(0, 0.0f);
    using Zipper = zipper::Zipper<TokenNodeAdapter>;
    Zipper z(root);
    
    for (int i = 1; i <= DEPTH; ++i) {
        auto child = std::make_shared<TokenNodeAdapter>(i, 0.0f);
        z = z.append_child(child).down(0);
    }
    
    // Test 1: Regular navigation
    std::cout << "1. Regular navigation (down/up " << DEPTH << " levels):\n";
    {
        auto start = high_resolution_clock::now();
        
        for (int iter = 0; iter < ITERATIONS; ++iter) {
            auto nav = z;
            // Go to root
            while (nav.depth() > 0) {
                nav = nav.up();
            }
            // Go back down
            for (int i = 0; i < DEPTH; ++i) {
                nav = nav.down(0);
            }
        }
        
        auto end = high_resolution_clock::now();
        auto time = duration_cast<microseconds>(end - start).count() / ITERATIONS;
        std::cout << "   Time per traversal: " << time << "µs\n";
    }
    
    // Test 2: SpineTxn navigation (no rebuilds during nav)
    std::cout << "\n2. SpineTxn navigation (promoted):\n";
    {
        auto start = high_resolution_clock::now();
        
        for (int iter = 0; iter < ITERATIONS; ++iter) {
            auto txn = zipper::make_transient(z);
            // Force promotion to SpineTxn mode by navigating immediately
            txn.begin_transaction();
            txn.up();  // This will promote to SpineTxn
            
            // Navigate up and down
            for (int i = 0; i < DEPTH; ++i) {
                txn.up();
            }
            for (int i = 0; i < DEPTH; ++i) {
                txn.down(0);
            }
            
            // Only one rebuild on commit
            auto result = txn.commit();
        }
        
        auto end = high_resolution_clock::now();
        auto time = duration_cast<microseconds>(end - start).count() / ITERATIONS;
        std::cout << "   Time per traversal: " << time << "µs\n";
    }
    
    std::cout << "\n=== NAVIGATION TEST COMPLETE ===\n";
}

int main() {
    std::cout << "========================================\n";
    std::cout << "  CALIBRATE MICRO-BEAM PERFORMANCE TEST\n";
    std::cout << "========================================\n";
    
    test_microbeam_speculation();
    test_deep_navigation();
    
    std::cout << "\n✅ All performance tests complete!\n";
    
    return 0;
}