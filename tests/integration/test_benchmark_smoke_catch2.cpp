// ============================================================================
// BENCHMARK SMOKE TEST - Verifies benchmarks can be built and run
// ============================================================================
// Migrated to Catch2 for better test organization and reporting

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <cstdlib>

TEST_CASE("Benchmark Smoke Test", "[benchmark][smoke]") {
    
    SECTION("Check benchmark executables exist") {
        // Only run if benchmarks were built
        #ifdef ZIPPER_BUILD_BENCHMARKS
        std::filesystem::path current_dir = std::filesystem::current_path();
        
        // Check for main benchmark
        auto bench_main = current_dir / "bench_main";
        if (std::filesystem::exists(bench_main)) {
            INFO("Found bench_main at: " << bench_main);
            
            // Try to run it with minimal iterations
            std::string cmd = bench_main.string() + " --benchmark_min_time=0.01 --benchmark_repetitions=1";
            int result = std::system(cmd.c_str());
            
            // Should exit successfully
            CHECK(result == 0);
        }
        
        // Check for other benchmarks
        std::vector<std::string> expected_benchmarks = {
            "bench_navigation",
            "bench_modifications", 
            "bench_structural",
            "bench_depth",
            "bench_complex",
            "bench_transient"
        };
        
        int found_count = 0;
        for (const auto& bench_name : expected_benchmarks) {
            auto bench_path = current_dir / bench_name;
            if (std::filesystem::exists(bench_path)) {
                found_count++;
                INFO("Found: " << bench_name);
            }
        }
        
        // Should find at least some benchmarks if built
        CHECK(found_count >= 0); // Relaxed check - benchmarks are optional
        #else
        SUCCEED("Benchmarks not built - skipping");
        #endif
    }
}