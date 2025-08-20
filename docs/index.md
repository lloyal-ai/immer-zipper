# Calibrate Documentation

Welcome to the **Calibrate** documentation - a real-time agentic decoding kernel with Type-0 semantic validation in the decode hot path.

## 📚 Documentation Overview

### [CalSession Documentation](session/index.md)
The persistent state kernel that powers Calibrate. CalSession provides:
- Immutable tree operations with O(depth) edits
- Structural sharing (>95% pointer reuse)
- Time-travel and branching capabilities
- Lock-free hot-path operations via `fork_value()`
- Episodic persistence and provenance tracking

Browse the complete [CalSession API and guides →](session/index.md)

### [Strategic Documentation](strategic/roadmap.md)
The vision, architecture, and roadmap for Calibrate:
- [Roadmap](strategic/roadmap.md) - Development milestones and critical path
- [Product Brief](strategic/product.md) - Business case and market positioning
- [Engineering Whitepaper](strategic/engineering.md) - Technical deep dive and algorithms

## 🚀 Quick Links

**Getting Started**
- [Installation Guide](session/getting-started/installation.md)
- [Quick Start Tutorial](session/getting-started/quick-start.md)
- [Core Concepts](session/getting-started/concepts.md)

**API Reference**
- [CalSession API](session/api/core/zipper.md)
- [Performance Helpers](session/batch-helpers.md)
- [Session Handle Patterns](session/session-handle.md)

**Advanced Topics**
- [Performance Guide](session/PERFORMANCE.md)
- [Migration from ImmerZipper](session/migration-guide.md)
- [Facade Usage Patterns](session/facade_usage.md)

## 🎯 Use Cases

Calibrate with CalSession excels at:
- **Agentic Decoding** - Type-0 semantic validation in the decode loop
- **On-Device Generation** - Reliable structured outputs without cloud dependency
- **Compositional Grammars** - KPN-style sub-pipelines with deterministic merges
- **Provenance & Auditing** - Every token decision tracked and explainable

## 📊 Performance

CalSession microbenchmarks on Apple M2 Pro:
- Navigation: 13-20M ops/sec at 10k depth
- Modification: ~2μs for 1M nodes
- Value-mode: 3x faster in tight loops
- Structural sharing: ~95% between versions

See [Performance Guide](session/PERFORMANCE.md) for detailed benchmarks.

## 🤝 Contributing

We welcome contributions to Calibrate and CalSession! Check our [GitHub repository](https://github.com/lloyal-ai/immer-zipper) for:
- Issue tracking
- Pull requests
- Discussion forums

## 📄 License

Apache License 2.0 - see [LICENSE](../LICENSE) for details.

---

*Part of the [lloyal-ai](https://github.com/lloyal-ai) ecosystem*