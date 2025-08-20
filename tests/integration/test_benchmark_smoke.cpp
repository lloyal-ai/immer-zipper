// ============================================================================
// BENCHMARK SMOKE TEST - Quick validation that benchmarks compile and run
// ============================================================================
// This test runs each benchmark executable with minimal iterations to verify:
// - All benchmarks compile correctly
// - Benchmark node types have required operators
// - Basic benchmark functionality works

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>
#include <filesystem>

namespace fs = std::filesystem;

// Helper to run a command and check result
bool run_benchmark(const std::string& bench_name, const std::string& filter = "") {
    std::string cmd = "./" + bench_name;
    
    // Add minimal iterations and time to run quickly
    cmd += " --benchmark_min_time=0.01s";
    cmd += " --benchmark_repetitions=1";
    
    // Add filter if specified
    if (!filter.empty()) {
        cmd += " --benchmark_filter=" + filter;
    }
    
    // Redirect stderr to suppress benchmark warnings
    cmd += " 2>/dev/null";
    
    std::cout << "  Running: " << bench_name;
    if (!filter.empty()) {
        std::cout << " (filter: " << filter << ")";
    }
    std::cout << "..." << std::flush;
    
    int result = std::system(cmd.c_str());
    
    if (result == 0) {
        std::cout << " ✓" << std::endl;
        return true;
    } else {
        std::cout << " ✗ (exit code: " << result << ")" << std::endl;
        return false;
    }
}

int main() {
    std::cout << "=== BENCHMARK SMOKE TEST ===" << std::endl;
    std::cout << "Testing that all benchmarks compile and run...\n" << std::endl;
    
    // List of benchmark executables to test
    std::vector<std::pair<std::string, std::string>> benchmarks = {
        {"bench_main", "BM_Navigate_Down/5"},          // Core benchmark suite
        {"bench_navigation", "BM_NavigateDown/10"},    // Navigation benchmarks
        {"bench_modifications", "BM_ModifyFocus/5"},   // Modification benchmarks
        {"bench_facade", "BM_SessionCreation/5"},      // ImmerZipper facade benchmarks
    };
    
    // Optional benchmarks (may not be built)
    std::vector<std::pair<std::string, std::string>> optional_benchmarks = {
        {"bench_structural", ""},    // Structural sharing benchmarks
        {"bench_depth", ""},         // Deep tree benchmarks
        {"bench_complex", ""},       // Complex tree benchmarks
    };
    
    int passed = 0;
    int failed = 0;
    int skipped = 0;
    
    // Test required benchmarks
    std::cout << "Required Benchmarks:" << std::endl;
    for (const auto& [bench, filter] : benchmarks) {
        if (fs::exists(bench)) {
            if (run_benchmark(bench, filter)) {
                passed++;
            } else {
                failed++;
            }
        } else {
            std::cout << "  " << bench << ": NOT FOUND (build with -DZIPPER_BUILD_BENCHMARKS=ON)" << std::endl;
            failed++;
        }
    }
    
    // Test optional benchmarks
    std::cout << "\nOptional Benchmarks:" << std::endl;
    for (const auto& [bench, filter] : optional_benchmarks) {
        if (fs::exists(bench)) {
            if (run_benchmark(bench, filter)) {
                passed++;
            } else {
                failed++;
            }
        } else {
            std::cout << "  " << bench << ": skipped (not built)" << std::endl;
            skipped++;
        }
    }
    
    // Summary
    std::cout << "\n=== SUMMARY ===" << std::endl;
    std::cout << "Passed: " << passed << std::endl;
    std::cout << "Failed: " << failed << std::endl;
    std::cout << "Skipped: " << skipped << std::endl;
    
    if (failed == 0) {
        std::cout << "\n✓ All available benchmarks work correctly!" << std::endl;
        return 0;
    } else {
        std::cout << "\n✗ Some benchmarks failed!" << std::endl;
        return 1;
    }
}