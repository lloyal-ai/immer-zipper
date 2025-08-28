# Production Payload Benchmark Specification

## Overview
Benchmark spec for realistic production data structures commonly encountered in LLM runtimes, API processing, and semantic validation workloads.

## Payload Categories

### 1. JSON API Response Patterns

#### Small API Response (BM_PayloadAPISmall)
- **Size**: 50-200 nodes total
- **Depth**: 3-5 levels
- **Shape**: Wide object with nested arrays
- **Pattern**:
  ```
  Root (20-30 keys)
  ├── metadata (5-10 keys, depth 2)
  ├── data[] (10-50 items, depth 2)
  │   └── item (8-15 keys each, depth 3)
  ├── pagination (3-5 keys, depth 2)
  └── links[] (5-20 items, depth 2)
  ```
- **Navigation**: 70% sibling, 20% down, 10% up
- **Critical operations**: Array iteration, object key access

#### Medium API Response (BM_PayloadAPIMedium) 
- **Size**: 500-2000 nodes
- **Depth**: 4-6 levels  
- **Shape**: Complex nested objects with large arrays
- **Pattern**:
  ```
  Root (30-50 keys)
  ├── users[] (100-500 items)
  │   ├── profile (10-20 keys, depth 3)
  │   ├── permissions[] (5-50 items, depth 3)
  │   └── history[] (20-100 items, depth 3)
  │       └── event (8-12 keys, depth 4)
  ├── groups[] (10-100 items)
  └── settings (50-100 keys, depth 2)
  ```
- **Navigation**: 80% sibling, 15% down, 5% up

#### Large API Response (BM_PayloadAPILarge)
- **Size**: 5000-20000 nodes
- **Depth**: 5-8 levels
- **Shape**: Enterprise API with deep nesting
- **Pattern**: Massive user/resource collections with rich metadata

### 2. Configuration File Patterns

#### Application Config (BM_PayloadConfigApp)
- **Size**: 200-800 nodes
- **Depth**: 4-7 levels
- **Shape**: Hierarchical sections with arrays
- **Pattern**:
  ```
  Root
  ├── database
  │   ├── connections[] (3-10 items)
  │   ├── pools (5-15 keys)
  │   └── migrations[] (50-200 items)
  ├── services[] (10-50 items)
  │   ├── endpoints[] (5-30 per service)
  │   └── middleware[] (3-15 per service)
  └── logging (complex nested structure)
  ```

#### Infrastructure Config (BM_PayloadConfigInfra)  
- **Size**: 1000-5000 nodes
- **Depth**: 6-10 levels
- **Shape**: Kubernetes/Terraform-like deeply nested configs
- **Navigation**: High depth traversal, moderate sibling walking

### 3. Parse Tree / AST Patterns

#### Function AST (BM_PayloadASTFunction)
- **Size**: 100-500 nodes
- **Depth**: 8-15 levels
- **Shape**: Deep expression trees, moderate width
- **Pattern**:
  ```
  FunctionDecl
  ├── params[] (3-10 items, depth 2)
  ├── body
  │   └── statements[] (10-50 items, depth 3)
  │       ├── expressions (depth 4-12)
  │       └── nested_blocks[] (depth 4-8)
  ```
- **Navigation**: 40% down (deep expressions), 50% sibling, 10% up

#### File AST (BM_PayloadASTFile)
- **Size**: 2000-10000 nodes  
- **Depth**: 12-20 levels
- **Shape**: Wide at top level, deep in expressions
- **Pattern**: Classes/functions (wide) containing deep expression trees

#### Large Codebase AST (BM_PayloadASTCodebase)
- **Size**: 20000-100000 nodes
- **Depth**: 15-25 levels
- **Shape**: Extremely wide at module level, very deep in complex expressions

### 4. Document Structure Patterns

#### HTML DOM (BM_PayloadDOMPage)
- **Size**: 500-3000 nodes
- **Depth**: 8-15 levels
- **Shape**: Moderate depth, high sibling density
- **Pattern**:
  ```
  html
  ├── head (10-30 children)
  └── body
      ├── header (5-20 children)
      ├── main
      │   ├── sections[] (5-50 sections)
      │   │   ├── articles[] (1-20 per section)
      │   │   └── elements[] (10-100 per article)
      │   └── sidebar (20-100 children)
      └── footer (10-50 children)
  ```

#### Document Tree (BM_PayloadDocLarge)
- **Size**: 5000-50000 nodes
- **Shape**: Very wide document with tables, lists, nested content

### 5. LLM-Specific Patterns

#### Token Tree (BM_PayloadTokenTree)
- **Size**: 1000-10000 nodes
- **Depth**: 5-12 levels  
- **Shape**: Parse tree of tokenized input with attention metadata
- **Pattern**: Wide token sequences with nested semantic groupings

#### Attention Pattern (BM_PayloadAttention)
- **Size**: 10000-100000 nodes
- **Depth**: 3-8 levels
- **Shape**: Extremely wide attention matrices with sparse depth

## Benchmark Implementation Guidelines

### Navigation Pattern Distributions
For each payload type, implement these navigation patterns:

1. **Sequential Sibling Walk** (40-60% of operations)
   - Iterate through arrays/object keys
   - Skip patterns (every nth sibling)

2. **Random Child Access** (20-30% of operations)  
   - Access specific array indices
   - Jump to specific object keys

3. **Depth Traversal** (10-20% of operations)
   - Navigate to deeply nested values
   - Backtrack to parent/ancestor

4. **Search Patterns** (5-15% of operations)
   - Find specific values/types
   - Breadth-first exploration

### Performance Targets
- **Small payloads** (< 1K nodes): < 300ns per operation
- **Medium payloads** (1K-10K nodes): < 500ns per operation  
- **Large payloads** (10K+ nodes): < 1μs per operation
- **Zero allocations** for depth ≤ 64 in all scenarios

### Test Structure Template
```cpp
static void BM_PayloadAPISmall(benchmark::State& state) {
    auto root = create_api_response_small();
    TestZipper z(root);
    
    for (auto _ : state) {
        auto z2 = z;
        
        // 70% sibling navigation  
        z2 = z2.down(0);              // data array
        for (int i = 0; i < 5; ++i) { // walk siblings
            z2 = z2.right();
        }
        
        // 20% depth traversal
        z2 = z2.down(3);              // nested object
        z2 = z2.down(0);              // deeper field
        
        // 10% backtrack
        z2 = z2.up().up();
        
        benchmark::DoNotOptimize(z2);
    }
    
    state.SetItemsProcessed(state.iterations() * 8); // 8 operations
}
```

### Scale Parameters
Use parameterized benchmarks for scalability testing:
- `BM_PayloadAPI/{small,medium,large}`  
- `BM_PayloadAST/{function,file,codebase}`
- `BM_PayloadDOM/{page,site,large}`

### Real-World Data Sources
Consider generating test data from:
- GitHub API responses
- Kubernetes manifests  
- TypeScript compiler ASTs
- React component trees
- Large JSON configuration files from popular projects

This spec captures the breadth-heavy, moderate-depth characteristics that dominate production workloads while providing clear performance targets for your LLM runtime validation needs.