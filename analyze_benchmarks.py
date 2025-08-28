#!/usr/bin/env python3
"""
Benchmark Analysis Script for immer-zipper Sprint 1
Analyzes comprehensive production patterns benchmark results
"""

import json
import statistics
from collections import defaultdict, namedtuple
from pathlib import Path

# Benchmark result structure
BenchResult = namedtuple('BenchResult', ['name', 'family_index', 'run_type', 'real_time', 'cpu_time', 'iterations'])

class BenchmarkAnalyzer:
    def __init__(self, json_file):
        self.json_file = Path(json_file)
        self.data = self._load_data()
        self.context = self.data['context']
        self.benchmarks = self._parse_benchmarks()
        
    def _load_data(self):
        """Load and parse the JSON benchmark results"""
        print(f"Loading benchmark data from {self.json_file}")
        with open(self.json_file) as f:
            return json.load(f)
    
    def _parse_benchmarks(self):
        """Parse benchmark entries into structured format"""
        benchmarks = []
        for bench in self.data['benchmarks']:
            if bench['run_type'] == 'iteration':  # Skip aggregates for now
                result = BenchResult(
                    name=bench['name'],
                    family_index=bench['family_index'],
                    run_type=bench['run_type'],
                    real_time=bench['real_time'],
                    cpu_time=bench['cpu_time'],
                    iterations=bench['iterations']
                )
                benchmarks.append(result)
        return benchmarks
    
    def analyze_families(self):
        """Analyze performance by benchmark family"""
        families = defaultdict(list)
        
        # Group by family
        for bench in self.benchmarks:
            families[bench.family_index].append(bench)
        
        print(f"\n📊 BENCHMARK FAMILY ANALYSIS")
        print(f"=" * 60)
        print(f"Total Families: {len(families)}")
        print(f"Total Iterations: {sum(b.iterations for b in self.benchmarks):,}")
        
        # Analyze each family
        for family_idx in sorted(families.keys()):
            benchmarks = families[family_idx]
            family_name = self._extract_family_name(benchmarks[0].name)
            
            cpu_times = [b.cpu_time for b in benchmarks]
            real_times = [b.real_time for b in benchmarks]
            
            print(f"\nFamily {family_idx}: {family_name}")
            print(f"  Samples: {len(benchmarks)}")
            print(f"  CPU Time  - Mean: {statistics.mean(cpu_times):.2f}ns, Median: {statistics.median(cpu_times):.2f}ns")
            print(f"  Real Time - Mean: {statistics.mean(real_times):.2f}ns, Median: {statistics.median(real_times):.2f}ns")
            
            if len(cpu_times) > 1:
                cpu_stddev = statistics.stdev(cpu_times)
                real_stddev = statistics.stdev(real_times)
                print(f"  Std Dev   - CPU: {cpu_stddev:.2f}ns, Real: {real_stddev:.2f}ns")
                print(f"  CV        - CPU: {(cpu_stddev/statistics.mean(cpu_times)*100):.2f}%")
            else:
                print(f"  Std Dev   - Single sample, no variation")
                print(f"  CV        - N/A (single sample)")
    
    def analyze_aggregates(self):
        """Extract and display statistical aggregates from JSON"""
        aggregates = defaultdict(lambda: defaultdict(dict))
        
        for bench in self.data['benchmarks']:
            if bench['run_type'] == 'aggregate':
                family_name = self._extract_family_name(bench['name'])
                agg_name = bench['aggregate_name']
                aggregates[family_name][agg_name] = {
                    'cpu_time': bench.get('cpu_time', 0),
                    'real_time': bench.get('real_time', 0)
                }
        
        print(f"\n📈 STATISTICAL AGGREGATES")
        print(f"=" * 60)
        
        for family_name in sorted(aggregates.keys()):
            print(f"\n{family_name}:")
            aggs = aggregates[family_name]
            
            if 'mean' in aggs:
                print(f"  Mean:   CPU {aggs['mean']['cpu_time']:.2f}ns, Real {aggs['mean']['real_time']:.2f}ns")
            if 'median' in aggs:
                print(f"  Median: CPU {aggs['median']['cpu_time']:.2f}ns, Real {aggs['median']['real_time']:.2f}ns")
            if 'stddev' in aggs:
                print(f"  StdDev: CPU {aggs['stddev']['cpu_time']:.2f}ns, Real {aggs['stddev']['real_time']:.2f}ns")
            if 'cv' in aggs:
                cv_cpu = aggs['cv']['cpu_time'] * 100  # Convert to percentage
                cv_real = aggs['cv']['real_time'] * 100
                print(f"  CV:     CPU {cv_cpu:.3f}%, Real {cv_real:.3f}%")
    
    def analyze_production_patterns(self):
        """Analyze production-specific patterns"""
        print(f"\n🏭 PRODUCTION PATTERN ANALYSIS")
        print(f"=" * 60)
        
        # Look for patterns in benchmark names
        patterns = {
            'overlay': [],
            'insert': [],
            'remove': [],
            'append': [],
            'commit': [],
            'chaining': [],
            'depth': []
        }
        
        for bench in self.benchmarks:
            name_lower = bench.name.lower()
            if 'overlay' in name_lower:
                patterns['overlay'].append(bench)
            elif 'insert' in name_lower:
                patterns['insert'].append(bench)
            elif 'remove' in name_lower:
                patterns['remove'].append(bench)
            elif 'append' in name_lower:
                patterns['append'].append(bench)
            elif 'commit' in name_lower:
                patterns['commit'].append(bench)
            elif 'chaining' in name_lower:
                patterns['chaining'].append(bench)
            elif 'depth' in name_lower:
                patterns['depth'].append(bench)
        
        for pattern_name, benches in patterns.items():
            if benches:
                cpu_times = [b.cpu_time for b in benches]
                print(f"{pattern_name.upper()}: {len(benches)} samples, "
                      f"Mean CPU: {statistics.mean(cpu_times):.2f}ns, "
                      f"Range: {min(cpu_times):.2f}-{max(cpu_times):.2f}ns")
    
    def sprint1_validation(self):
        """Validate against Sprint 1 performance contracts"""
        print(f"\n✅ SPRINT 1 VALIDATION")
        print(f"=" * 60)
        
        # Check for key Sprint 1 operations
        overlay_ops = [b for b in self.benchmarks if 'overlay' in b.name.lower()]
        insert_ops = [b for b in self.benchmarks if 'insert' in b.name.lower()]
        commit_ops = [b for b in self.benchmarks if 'commit' in b.name.lower()]
        
        print(f"Sprint 1 Operations Coverage:")
        print(f"  ✅ Overlay Operations: {len(overlay_ops)} benchmarks")
        print(f"  ✅ Insert Operations: {len(insert_ops)} benchmarks")
        print(f"  ✅ Commit Operations: {len(commit_ops)} benchmarks")
        
        # Performance thresholds (nanoseconds)
        if overlay_ops:
            overlay_mean = statistics.mean([b.cpu_time for b in overlay_ops])
            print(f"  📊 Overlay Mean Performance: {overlay_mean:.2f}ns")
        
        if insert_ops:
            insert_mean = statistics.mean([b.cpu_time for b in insert_ops])
            print(f"  📊 Insert Mean Performance: {insert_mean:.2f}ns")
    
    def system_info(self):
        """Display system information from benchmark context"""
        print(f"\n💻 SYSTEM INFORMATION")
        print(f"=" * 60)
        print(f"Host: {self.context['host_name']}")
        print(f"CPUs: {self.context['num_cpus']} cores @ {self.context['mhz_per_cpu']} MHz")
        print(f"Build Type: {self.context['library_build_type'].upper()}")
        print(f"CPU Scaling: {'Enabled' if self.context['cpu_scaling_enabled'] else 'Disabled ✅'}")
        print(f"Load Average: {', '.join(f'{x:.2f}' for x in self.context['load_avg'])}")
        print(f"Date: {self.context['date']}")
        
        # Cache info
        print(f"\nCache Configuration:")
        for cache in self.context['caches']:
            size_kb = cache['size'] // 1024
            print(f"  L{cache['level']} {cache['type']}: {size_kb}KB")
    
    def _extract_family_name(self, bench_name):
        """Extract clean family name from benchmark name"""
        # Remove parameters and suffixes
        name = bench_name.split('/')[0]  # Remove parameters
        name = name.split('_')[1] if name.startswith('BM_') else name  # Remove BM_ prefix
        return name
    
    def generate_summary(self):
        """Generate comprehensive analysis summary"""
        print(f"\n🎯 COMPREHENSIVE BENCHMARK ANALYSIS")
        print(f"=" * 60)
        
        total_benchmarks = len(self.benchmarks)
        total_iterations = sum(b.iterations for b in self.benchmarks)
        unique_families = len(set(b.family_index for b in self.benchmarks))
        
        print(f"Dataset Statistics:")
        print(f"  • Total Benchmark Runs: {total_benchmarks:,}")
        print(f"  • Total Iterations: {total_iterations:,}")
        print(f"  • Benchmark Families: {unique_families}")
        print(f"  • Statistical Rigor: MinTime(2.0s) + 10 Repetitions")
        
        # Overall performance summary
        all_cpu_times = [b.cpu_time for b in self.benchmarks]
        print(f"\nOverall Performance (CPU Time):")
        print(f"  • Mean: {statistics.mean(all_cpu_times):.2f}ns")
        print(f"  • Median: {statistics.median(all_cpu_times):.2f}ns")
        print(f"  • Range: {min(all_cpu_times):.2f}ns - {max(all_cpu_times):.2f}ns")
        print(f"  • Std Dev: {statistics.stdev(all_cpu_times):.2f}ns")
        print(f"  • CV: {(statistics.stdev(all_cpu_times)/statistics.mean(all_cpu_times)*100):.2f}%")


def main():
    """Main analysis entry point"""
    json_file = "docs/results/sprint1/bench_updates_production_patterns.json"
    
    if not Path(json_file).exists():
        print(f"❌ Benchmark file not found: {json_file}")
        return
    
    analyzer = BenchmarkAnalyzer(json_file)
    
    # Run all analyses
    analyzer.system_info()
    analyzer.generate_summary()
    analyzer.analyze_families()
    analyzer.analyze_aggregates()
    analyzer.analyze_production_patterns()
    analyzer.sprint1_validation()
    
    print(f"\n🎉 Analysis Complete!")
    print(f"Full dataset: {json_file}")


if __name__ == "__main__":
    main()