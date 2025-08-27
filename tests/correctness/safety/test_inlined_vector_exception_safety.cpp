// Test that vector state is preserved after exception
#include <iostream>
#include <stdexcept>
#include <cassert>
#include <zipper/core/inlined_vector.hpp>

struct ThrowOnN {
    int value;
    static int move_count;
    
    ThrowOnN(int v = 0) : value(v) {}
    ThrowOnN(const ThrowOnN& other) : value(other.value) {}
    ThrowOnN(ThrowOnN&& other) : value(other.value) {
        if (++move_count == 4) {
            throw std::runtime_error("Move failed at count 4");
        }
    }
};

int ThrowOnN::move_count = 0;

int main() {
    std::cout << "Testing strong exception safety - state preservation\n\n";
    
    try {
        zipper::InlinedVector<ThrowOnN, 4> vec;
        
        // Fill inline storage with known values
        ThrowOnN::move_count = 100;  // Set high so initial fill doesn't throw
        for (int i = 0; i < 4; ++i) {
            vec.push_back(ThrowOnN(i * 10));  // 0, 10, 20, 30
        }
        
        std::cout << "Initial state: ";
        for (size_t i = 0; i < vec.size(); ++i) {
            std::cout << vec[i].value << " ";
        }
        std::cout << "\n";
        
        // Verify initial state
        assert(vec.size() == 4);
        assert(vec[0].value == 0);
        assert(vec[1].value == 10);
        assert(vec[2].value == 20);
        assert(vec[3].value == 30);
        
        try {
            // This should trigger reallocation and throw during move
            ThrowOnN::move_count = 0;  // Reset counter
            vec.push_back(ThrowOnN(999));
            
            std::cout << "ERROR: Should have thrown!\n";
            return 1;
        } catch (const std::exception& e) {
            std::cout << "\nCaught exception as expected: " << e.what() << "\n\n";
        }
        
        // CRITICAL TEST: Vector should be in its ORIGINAL state
        std::cout << "State after exception: ";
        for (size_t i = 0; i < vec.size(); ++i) {
            std::cout << vec[i].value << " ";
        }
        std::cout << "\n";
        
        // Verify state is preserved
        assert(vec.size() == 4);  // Size unchanged
        assert(vec[0].value == 0);  // Values unchanged
        assert(vec[1].value == 10);
        assert(vec[2].value == 20);
        assert(vec[3].value == 30);
        
        std::cout << "\n✅ SUCCESS: Vector state preserved after exception!\n";
        std::cout << "Strong exception safety guarantee is working.\n";
        
    } catch (const std::exception& e) {
        std::cerr << "Unexpected error: " << e.what() << "\n";
        return 1;
    }
    
    return 0;
}