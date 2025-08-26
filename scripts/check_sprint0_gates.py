#!/usr/bin/env python3
"""
Sprint 0 Performance Gate Checker

This script reads JSON benchmark output and enforces performance gates.
It checks tests that have gate_enforced=1 and compares cpu_time to limit_ns.
Generates a CSV summary and exits non-zero on any failures.

Usage: python3 check_sprint0_gates.py <benchmark_json_file>
"""

import json
import sys
import csv
import os
from pathlib import Path

def load_benchmark_json(filepath):
    """Load and parse benchmark JSON file"""
    with open(filepath, 'r') as f:
        return json.load(f)

def check_performance_gates(data):
    """Check performance gates for all benchmarks with gate_enforced=1"""
    results = []
    failures = []
    
    for benchmark in data.get('benchmarks', []):
        counters = benchmark.get('counters', {})
        
        # Skip if no gate enforcement
        if counters.get('gate_enforced') != 1:
            continue
            
        name = benchmark['name']
        cpu_time = benchmark.get('cpu_time', 0)
        limit_ns = counters.get('limit_ns', float('inf'))
        n = counters.get('n', 0)
        
        # Check if performance meets gate
        passed = cpu_time <= limit_ns
        
        result = {
            'test': name,
            'n': int(n),
            'cpu_time_ns': round(cpu_time, 2),
            'limit_ns': round(limit_ns, 2),
            'status': 'PASS' if passed else 'FAIL',
            'margin_pct': round(((limit_ns - cpu_time) / limit_ns * 100), 1) if limit_ns > 0 else 0
        }
        
        results.append(result)
        
        if not passed:
            failures.append(f"{name}: {cpu_time:.2f}ns > {limit_ns:.2f}ns limit")
    
    return results, failures

def check_memory_policy_overhead(data):
    """Calculate actual memory policy overhead from benchmarks"""
    hotpath_time = None
    shared_time = None
    
    for benchmark in data.get('benchmarks', []):
        if 'BM_MemoryPolicyOverhead_HotPath' in benchmark['name']:
            hotpath_time = benchmark.get('cpu_time', 0)
        elif 'BM_MemoryPolicyOverhead_Shared' in benchmark['name']:
            shared_time = benchmark.get('cpu_time', 0)
    
    if hotpath_time and shared_time:
        overhead_pct = ((shared_time - hotpath_time) / hotpath_time) * 100
        return {
            'hotpath_ns': round(hotpath_time, 2),
            'shared_ns': round(shared_time, 2),
            'overhead_pct': round(overhead_pct, 1),
            'status': 'PASS' if overhead_pct < 50 else 'FAIL'
        }
    return None

def generate_csv_report(results, memory_overhead, output_path):
    """Generate CSV summary of performance gates"""
    with open(output_path, 'w', newline='') as csvfile:
        # Write performance gates section
        if results:
            fieldnames = ['test', 'n', 'cpu_time_ns', 'limit_ns', 'status', 'margin_pct']
            writer = csv.DictWriter(csvfile, fieldnames=fieldnames)
            
            writer.writeheader()
            for result in results:
                writer.writerow(result)
            
            csvfile.write('\n')
        
        # Write memory policy overhead section
        if memory_overhead:
            csvfile.write('Memory Policy Overhead\n')
            csvfile.write(f"HotPath,{memory_overhead['hotpath_ns']}ns\n")
            csvfile.write(f"Shared,{memory_overhead['shared_ns']}ns\n")
            csvfile.write(f"Overhead,{memory_overhead['overhead_pct']}%\n")
            csvfile.write(f"Status,{memory_overhead['status']}\n")

def main():
    if len(sys.argv) != 2:
        print("Usage: python3 check_sprint0_gates.py <benchmark_json_file>")
        sys.exit(1)
    
    json_file = sys.argv[1]
    
    if not os.path.exists(json_file):
        print(f"Error: File '{json_file}' not found")
        sys.exit(1)
    
    # Load benchmark data
    try:
        data = load_benchmark_json(json_file)
    except json.JSONDecodeError as e:
        print(f"Error: Failed to parse JSON: {e}")
        sys.exit(1)
    
    # Check performance gates
    results, failures = check_performance_gates(data)
    
    # Check memory policy overhead
    memory_overhead = check_memory_policy_overhead(data)
    
    # Generate CSV report
    output_dir = Path(json_file).parent
    csv_output = output_dir / 'performance_gates.csv'
    generate_csv_report(results, memory_overhead, csv_output)
    
    # Print summary
    print(f"Sprint 0 Performance Gate Check")
    print("=" * 50)
    
    if results:
        print(f"\nPerformance Gates:")
        for result in results:
            status_symbol = "✅" if result['status'] == 'PASS' else "❌"
            print(f"  {status_symbol} {result['test']}: {result['cpu_time_ns']}ns "
                  f"{'<' if result['status'] == 'PASS' else '>'} {result['limit_ns']}ns limit "
                  f"(margin: {result['margin_pct']}%)")
    
    if memory_overhead:
        print(f"\nMemory Policy Overhead:")
        status_symbol = "✅" if memory_overhead['status'] == 'PASS' else "❌"
        print(f"  {status_symbol} Overhead: {memory_overhead['overhead_pct']}% "
              f"(HotPath: {memory_overhead['hotpath_ns']}ns, Shared: {memory_overhead['shared_ns']}ns)")
        print(f"  Target: < 50%")
    
    print(f"\nCSV report generated: {csv_output}")
    
    # Exit with error if any failures
    if failures:
        print(f"\n❌ FAILED: {len(failures)} performance gate(s) exceeded:")
        for failure in failures:
            print(f"  - {failure}")
        sys.exit(1)
    
    if memory_overhead and memory_overhead['status'] == 'FAIL':
        print(f"\n❌ FAILED: Memory policy overhead {memory_overhead['overhead_pct']}% exceeds 50% limit")
        sys.exit(1)
    
    print(f"\n✅ All performance gates PASSED")
    return 0

if __name__ == '__main__':
    sys.exit(main())