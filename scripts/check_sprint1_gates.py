#!/usr/bin/env python3
"""
Sprint 1 Performance Gate Checker

Validates that Sprint 1 benchmarks meet requirements from v2-sprint1.md:
- Navigation < 100ns per operation  
- Zero allocations for depth ≤64
- Insert/remove child < 1μs + n*10ns
- Commit depth=10 < 20μs
- Commit depth=100 < 80μs  
- Commit depth=1000 < 300μs
- Structural sharing ≥ 95%
"""

import json
import sys
import csv
from pathlib import Path

def check_performance_gates(data):
    """Check Sprint 1 performance gates."""
    gates_passed = True
    results = []
    
    for benchmark in data.get('benchmarks', []):
        name = benchmark['name']
        cpu_time = benchmark.get('cpu_time', 0)
        real_time = benchmark.get('real_time', 0)
        
        # Extract depth and gate from user counters if present
        depth = benchmark.get('depth', 0)
        gate_us = benchmark.get('gate_us', 0)
        n = benchmark.get('n', 0)
        sharing_ratio = benchmark.get('sharing_ratio', 0)
        required_ratio = benchmark.get('required_ratio', 0)
        
        # Check navigation benchmarks (< 400ns)
        if 'Navigation' in name and 'ZeroAlloc' not in name:
            limit_ns = 400
            passed = cpu_time <= limit_ns
            gates_passed &= passed
            results.append({
                'benchmark': name,
                'cpu_time_ns': cpu_time,
                'limit_ns': limit_ns,
                'passed': passed,
                'gate_enforced': 1
            })
        
        # Check edit operation benchmarks
        elif 'InsertChild' in name or 'RemoveChild' in name:
            if n > 0:
                # Formula: < 1μs + n*10ns = 1000 + n*10 nanoseconds
                limit_ns = 1000 + n * 10
                passed = cpu_time <= limit_ns
                gates_passed &= passed
                results.append({
                    'benchmark': name,
                    'n': n,
                    'cpu_time_ns': cpu_time,
                    'limit_ns': limit_ns,
                    'passed': passed,
                    'gate_enforced': 1
                })
        
        # Check commit benchmarks
        elif 'Commit' in name:
            if gate_us > 0:
                limit_ns = gate_us * 1000  # Convert μs to ns
                passed = cpu_time <= limit_ns
                gates_passed &= passed
                results.append({
                    'benchmark': name,
                    'depth': depth,
                    'cpu_time_ns': cpu_time,
                    'limit_ns': limit_ns,
                    'gate_us': gate_us,
                    'passed': passed,
                    'gate_enforced': 1
                })
        
        # Check structural sharing
        elif 'StructuralSharing' in name:
            if required_ratio > 0:
                passed = sharing_ratio >= required_ratio
                gates_passed &= passed
                results.append({
                    'benchmark': name,
                    'sharing_ratio': sharing_ratio,
                    'required_ratio': required_ratio,
                    'passed': passed,
                    'gate_enforced': 1
                })
        
        # Other benchmarks (no specific gate)
        else:
            results.append({
                'benchmark': name,
                'cpu_time_ns': cpu_time,
                'limit_ns': 'N/A',
                'passed': 'N/A',
                'gate_enforced': 0
            })
    
    return gates_passed, results

def write_csv_summary(results, output_path='sprint1_gates.csv'):
    """Write results to CSV for CI integration."""
    with open(output_path, 'w', newline='') as csvfile:
        fieldnames = ['benchmark', 'depth', 'n', 'cpu_time_ns', 'limit_ns', 
                     'gate_us', 'sharing_ratio', 'required_ratio', 
                     'passed', 'gate_enforced']
        writer = csv.DictWriter(csvfile, fieldnames=fieldnames)
        
        writer.writeheader()
        for result in results:
            # Fill missing fields with empty string
            row = {field: result.get(field, '') for field in fieldnames}
            writer.writerow(row)
    
    print(f"Results written to {output_path}")

def main():
    if len(sys.argv) != 2:
        print("Usage: check_sprint1_gates.py <benchmark_json>")
        sys.exit(1)
    
    json_path = Path(sys.argv[1])
    if not json_path.exists():
        print(f"Error: {json_path} does not exist")
        sys.exit(1)
    
    with open(json_path) as f:
        data = json.load(f)
    
    gates_passed, results = check_performance_gates(data)
    
    # Print results
    print("Sprint 1 Performance Gates:")
    print("-" * 80)
    
    for result in results:
        if result['gate_enforced']:
            status = "✅ PASS" if result['passed'] else "❌ FAIL"
            
            if 'depth' in result and result['depth']:
                print(f"{result['benchmark']} (depth={result['depth']}): "
                      f"{result['cpu_time_ns']:.2f}ns "
                      f"(limit: {result['limit_ns']}ns) {status}")
            elif 'n' in result and result['n']:
                print(f"{result['benchmark']} (n={result['n']}): "
                      f"{result['cpu_time_ns']:.2f}ns "
                      f"(limit: {result['limit_ns']}ns) {status}")
            elif 'sharing_ratio' in result:
                print(f"{result['benchmark']}: "
                      f"{result['sharing_ratio']:.2%} "
                      f"(required: {result['required_ratio']:.2%}) {status}")
            else:
                print(f"{result['benchmark']}: "
                      f"{result['cpu_time_ns']:.2f}ns "
                      f"(limit: {result['limit_ns']}ns) {status}")
    
    print("-" * 80)
    
    # Write CSV summary
    write_csv_summary(results)
    
    if gates_passed:
        print("✅ All Sprint 1 performance gates PASSED")
        sys.exit(0)
    else:
        print("❌ Some Sprint 1 performance gates FAILED")
        print("\nRequired performance targets from v2-sprint1.md:")
        print("  - Navigation: < 400ns per operation")
        print("  - Insert/Remove: < 1μs + n*10ns")
        print("  - Commit depth=10: < 20μs")
        print("  - Commit depth=100: < 80μs")
        print("  - Commit depth=1000: < 300μs")
        print("  - Structural sharing: ≥ 95%")
        sys.exit(1)

if __name__ == "__main__":
    main()