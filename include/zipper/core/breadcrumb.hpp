#pragma once

#include "concepts.hpp"
#include <cstddef>
#include <utility>
#include <variant>

namespace zipper {

// ============================================================================
// Breadcrumb - Navigation history element
// ============================================================================

template<ZipperNode Node, class Context = std::monostate>
struct Breadcrumb {
    using handle = typename NodeModel<Node>::handle;

    handle      parent;   // Parent node reference
    std::size_t idx;      // Index in parent's children
    Context     context;  // User-defined navigation context

    Breadcrumb(handle p, std::size_t i, Context c = {})
        : parent(std::move(p)), idx(i), context(std::move(c)) {}
};

} // namespace zipper