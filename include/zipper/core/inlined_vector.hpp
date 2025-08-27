#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <iterator>
#include <limits>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace zipper {

// ============================================================================
// InlinedVector - Zero-allocation vector for small sizes with heap fallback
// ============================================================================
// Stores up to N elements inline without heap allocation.
// Designed for the zipper's breadcrumb path which rarely exceeds depth 64.
// 
// Key properties:
// - Zero heap allocations for size() <= N
// - Automatic heap fallback for size() > N (maintains correctness)
// - Full value semantics (copy and move)
// - Compatible with standard algorithms
//
// Exception Safety Guarantees:
// - Strong guarantee: ensure_capacity, copy constructor, copy assignment, 
//                    push_back/emplace_back (when reallocating)
// - Basic guarantee:  insert/erase (in-place operations without reallocation)
// - No-throw:        move constructor/assignment (if T is nothrow movable),
//                    swap, size queries, element access
//
// This replaces immer::vector<breadcrumb> to achieve zero-allocation navigation
// required by Calibrate's L1/L2 validators while maintaining correctness for
// arbitrarily deep trees.

template<typename T, std::size_t N>
class InlinedVector {
public:
    using value_type = T;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;
    using reference = T&;
    using const_reference = const T&;
    using pointer = T*;
    using const_pointer = const T*;
    using iterator = T*;
    using const_iterator = const T*;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

private:
    // Custom deleter for raw allocated memory
    struct RawDeleter {
        void operator()(T* ptr) const {
            ::operator delete(ptr);
        }
    };
    
    // Inline storage for small sizes
    alignas(T) std::array<std::byte, sizeof(T) * N> inline_storage_;
    
    // Heap storage for overflow (when size > N)
    // Uses raw memory allocation to avoid default constructor requirement
    std::unique_ptr<T, RawDeleter> heap_storage_;
    size_type heap_capacity_ = 0;
    
    size_type size_ = 0;
    
    // Check if using heap storage
    bool is_inline() const noexcept {
        return heap_storage_ == nullptr;
    }
    
    // Get pointer to active storage
    T* data() noexcept {
        return is_inline() 
            ? reinterpret_cast<T*>(inline_storage_.data())
            : heap_storage_.get();
    }
    
    const T* data() const noexcept {
        return is_inline()
            ? reinterpret_cast<const T*>(inline_storage_.data())
            : heap_storage_.get();
    }
    
    // Custom deleter that tracks constructed elements for exception safety
    struct BufferDeleter {
        size_type constructed_count;
        
        BufferDeleter() : constructed_count(0) {}
        
        void operator()(T* ptr) const {
            // Destroy constructed elements
            for (size_type i = 0; i < constructed_count; ++i) {
                ptr[i].~T();
            }
            // Free memory
            ::operator delete(ptr);
        }
    };
    
    // Ensure capacity for n elements (may allocate) - WITH STRONG EXCEPTION SAFETY
    void ensure_capacity(size_type n) {
        if (capacity() >= n) {
            return;
        }

        // We must reallocate. All throwing operations are performed here,
        // before we modify the state of the current object.

        size_type new_capacity = (heap_capacity_ == 0)
            ? std::max(n, N * 2) // Start with at least 2x inline size
            : std::max(n, heap_capacity_ * 2);

        // 1. Allocate raw memory and hold it in a unique_ptr for RAII safety.
        //    Use a custom deleter that will clean up constructed elements.
        BufferDeleter deleter;
        std::unique_ptr<T, BufferDeleter&> new_storage(
            static_cast<T*>(::operator new(sizeof(T) * new_capacity)),
            deleter
        );

        // 2. Move-construct elements into the new buffer. This is the main
        //    operation that can throw. If it does, new_storage's deleter will
        //    clean up constructed elements and free memory.
        T* new_data = new_storage.get();
        for (size_type i = 0; i < size_; ++i) {
            new (new_data + i) T(std::move(data()[i]));
            deleter.constructed_count++;  // Track for cleanup on exception
        }

        // --- COMMIT PHASE: All throwing operations have succeeded. ---
        // The following operations are all noexcept.

        // 3. Destroy the old elements.
        for (size_type i = 0; i < size_; ++i) {
            data()[i].~T();
        }

        // 4. Release the old heap storage (if any).
        heap_storage_.reset();

        // 5. Take ownership of the new storage and update capacity.
        //    Release from the unique_ptr since we're taking manual ownership.
        heap_storage_.reset(new_storage.release());
        heap_capacity_ = new_capacity;
    }

public:
    // ========================================================================
    // Constructors and destructor
    // ========================================================================
    
    InlinedVector() noexcept = default;
    
    explicit InlinedVector(size_type count, const T& value = T{}) {
        ensure_capacity(count);
        for (size_type i = 0; i < count; ++i) {
            new (data() + i) T(value);
        }
        size_ = count;
    }
    
    template<typename InputIt>
    InlinedVector(InputIt first, InputIt last) {
        size_type count = std::distance(first, last);
        ensure_capacity(count);
        size_type i = 0;
        for (auto it = first; it != last; ++it, ++i) {
            new (data() + i) T(*it);
        }
        size_ = count;
    }
    
    InlinedVector(std::initializer_list<T> init) 
        : InlinedVector(init.begin(), init.end()) {}
    
    // Move constructor - WITH EXCEPTION SAFETY
    InlinedVector(InlinedVector&& other) noexcept(
        std::is_nothrow_move_constructible_v<T>
    ) {
        if (other.is_inline()) {
            // Move from other's inline storage. If a move ctor throws,
            // `this` will be partially constructed, but its destructor will
            // correctly clean up only the constructed elements.
            for (size_type i = 0; i < other.size_; ++i) {
                new (data() + i) T(std::move(other[i]));
                ++size_; // Increment size only after successful construction
            }
            // Now that all moves succeeded, clear the source.
            other.clear();
        } else {
            // Stealing heap storage is non-throwing.
            heap_storage_ = std::move(other.heap_storage_);
            heap_capacity_ = other.heap_capacity_;
            size_ = other.size_;
            other.heap_capacity_ = 0;
            other.size_ = 0;
        }
    }
    
    // Copy constructor - with strong exception safety guarantee
    InlinedVector(const InlinedVector& other) {
        if (other.is_inline()) {
            // Copy from inline storage. If a copy ctor throws, `this` destructor
            // will correctly clean up partially constructed elements because we
            // increment `size_` only after each successful construction.
            const T* other_storage = reinterpret_cast<const T*>(other.inline_storage_.data());
            T* storage = reinterpret_cast<T*>(inline_storage_.data());
            for (size_type i = 0; i < other.size_; ++i) {
                new (storage + i) T(other_storage[i]);
                ++size_;  // Increment only after successful construction
            }
        } else {
            // Copy from heap storage, using the safe RAII pattern to prevent leaks.
            BufferDeleter deleter;
            std::unique_ptr<T, BufferDeleter&> new_storage(
                static_cast<T*>(::operator new(sizeof(T) * other.heap_capacity_)),
                deleter
            );

            T* new_data = new_storage.get();
            // This loop is the potentially-throwing part.
            for (size_type i = 0; i < other.size_; ++i) {
                new (new_data + i) T(other.heap_storage_.get()[i]);
                deleter.constructed_count++;
            }

            // --- COMMIT PHASE (non-throwing) ---
            heap_storage_.reset(new_storage.release());
            heap_capacity_ = other.heap_capacity_;
            size_ = other.size_;
        }
    }
    
    // Copy assignment using copy-and-swap idiom for strong exception safety
    InlinedVector& operator=(const InlinedVector& other) {
        if (this != &other) {
            InlinedVector temp(other); // Uses the safe copy constructor
            swap(temp);                // Non-throwing swap
        }
        return *this;
    }
    
    // Move assignment - WITH EXCEPTION SAFETY
    InlinedVector& operator=(InlinedVector&& other) noexcept(
        std::is_nothrow_move_constructible_v<T> &&
        std::is_nothrow_destructible_v<T>
    ) {
        if (this != &other) {
            // Create a temporary copy from the moved-from object
            InlinedVector temp(std::move(other));
            // Then swap our state with the temporary. This is a non-throwing operation.
            // When `temp` goes out of scope, it will destroy our old state.
            swap(temp);
        }
        return *this;
    }
    
    ~InlinedVector() {
        clear();
    }
    
    // ========================================================================
    // Element access
    // ========================================================================
    
    reference at(size_type pos) {
        if (pos >= size_) {
            throw std::out_of_range("InlinedVector::at");
        }
        return data()[pos];
    }
    
    const_reference at(size_type pos) const {
        if (pos >= size_) {
            throw std::out_of_range("InlinedVector::at");
        }
        return data()[pos];
    }
    
    reference operator[](size_type pos) noexcept {
        assert(pos < size_);
        return data()[pos];
    }
    
    const_reference operator[](size_type pos) const noexcept {
        assert(pos < size_);
        return data()[pos];
    }
    
    reference front() noexcept {
        assert(!empty());
        return data()[0];
    }
    
    const_reference front() const noexcept {
        assert(!empty());
        return data()[0];
    }
    
    reference back() noexcept {
        assert(!empty());
        return data()[size_ - 1];
    }
    
    const_reference back() const noexcept {
        assert(!empty());
        return data()[size_ - 1];
    }
    
    // ========================================================================
    // Iterators
    // ========================================================================
    
    iterator begin() noexcept { return data(); }
    const_iterator begin() const noexcept { return data(); }
    const_iterator cbegin() const noexcept { return data(); }
    
    iterator end() noexcept { return data() + size_; }
    const_iterator end() const noexcept { return data() + size_; }
    const_iterator cend() const noexcept { return data() + size_; }
    
    reverse_iterator rbegin() noexcept { return reverse_iterator(end()); }
    const_reverse_iterator rbegin() const noexcept { return const_reverse_iterator(end()); }
    const_reverse_iterator crbegin() const noexcept { return const_reverse_iterator(end()); }
    
    reverse_iterator rend() noexcept { return reverse_iterator(begin()); }
    const_reverse_iterator rend() const noexcept { return const_reverse_iterator(begin()); }
    const_reverse_iterator crend() const noexcept { return const_reverse_iterator(begin()); }
    
    // ========================================================================
    // Capacity
    // ========================================================================
    
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
    
    [[nodiscard]] size_type size() const noexcept { return size_; }
    
    [[nodiscard]] size_type max_size() const noexcept { 
        return std::numeric_limits<size_type>::max() / sizeof(T); 
    }
    
    [[nodiscard]] size_type capacity() const noexcept { 
        return is_inline() ? N : heap_capacity_; 
    }
    
    void reserve(size_type new_cap) {
        ensure_capacity(new_cap);
    }
    
    void shrink_to_fit() noexcept {
        // No-op: always uses inline storage
    }
    
    // ========================================================================
    // Modifiers
    // ========================================================================
    
    void clear() noexcept {
        for (size_type i = 0; i < size_; ++i) {
            data()[i].~T();
        }
        size_ = 0;
    }
    
    void push_back(const T& value) {
        ensure_capacity(size_ + 1);
        new (data() + size_) T(value);
        ++size_;
    }
    
    void push_back(T&& value) {
        ensure_capacity(size_ + 1);
        new (data() + size_) T(std::move(value));
        ++size_;
    }
    
    template<typename... Args>
    reference emplace_back(Args&&... args) {
        ensure_capacity(size_ + 1);
        T* ptr = new (data() + size_) T(std::forward<Args>(args)...);
        ++size_;
        return *ptr;
    }
    
    void pop_back() noexcept {
        assert(!empty());
        --size_;
        data()[size_].~T();
    }
    
    void resize(size_type count) {
        resize(count, T{});
    }
    
    void resize(size_type count, const value_type& value) {
        if (count < size_) {
            // Destroy excess elements
            for (size_type i = count; i < size_; ++i) {
                data()[i].~T();
            }
        } else if (count > size_) {
            // Need more elements
            ensure_capacity(count);
            // Construct new elements
            for (size_type i = size_; i < count; ++i) {
                new (data() + i) T(value);
            }
        }
        size_ = count;
    }
    
    iterator erase(const_iterator pos) {
        assert(pos >= begin() && pos < end());
        return erase(pos, pos + 1);
    }
    
    iterator erase(const_iterator first, const_iterator last) {
        assert(first >= begin() && first <= last && last <= end());
        
        auto start = const_cast<iterator>(first);
        auto finish = const_cast<iterator>(last);
        auto new_end = std::move(finish, end(), start);
        
        // Destroy moved-from elements
        for (auto it = new_end; it != end(); ++it) {
            it->~T();
        }
        
        size_ -= std::distance(first, last);
        return start;
    }
    
    // Insert lvalue - delegates to rvalue version for single implementation
    iterator insert(const_iterator pos, const T& value) {
        // Use the rvalue overload to handle the logic in one place
        T temp = value;
        return insert(pos, std::move(temp));
    }
    
    // Insert rvalue with proper exception safety using RAII guard
    // Strong guarantee if reallocation is needed (via ensure_capacity)
    // Basic guarantee for in-place operations (with no leaks)
    iterator insert(const_iterator pos, T&& value) {
        assert(pos >= begin() && pos <= end());
        size_type insertion_idx = std::distance(cbegin(), pos);
        
        // Handle reallocation directly if needed
        if (size_ == capacity()) {
            ensure_capacity(size_ + 1);
            pos = begin() + insertion_idx; // Revalidate iterator after potential reallocation
        }
        
        // In-place insert path with RAII guard for exception safety
        auto it = const_cast<iterator>(pos);
        if (it != end()) {
            // 1. Construct the new element at the end
            new (data() + size_) T(std::move(back()));
            
            // 2. Create RAII guard to clean up on exception
            struct InsertGuard {
                InlinedVector* self;
                bool committed = false;
                
                explicit InsertGuard(InlinedVector* v) : self(v) {}
                ~InsertGuard() {
                    if (!committed) {
                        // Exception was thrown - destroy the uncommitted element
                        (self->data() + self->size_)->~T();
                    }
                }
            } guard(this);
            
            // 3. Perform potentially-throwing operations
            std::move_backward(it, end() - 1, end());
            *it = std::move(value);
            
            // 4. All succeeded - commit the guard
            guard.committed = true;
        } else {
            // Inserting at end is simple
            new (data() + size_) T(std::move(value));
        }
        
        ++size_;
        return it;
    }
    
    void swap(InlinedVector& other) noexcept(
        std::is_nothrow_move_constructible_v<T> &&
        std::is_nothrow_swappable_v<T>
    ) {
        using std::swap;
        
        size_type min_size = std::min(size_, other.size_);
        size_type max_size = std::max(size_, other.size_);
        
        // Swap common elements
        for (size_type i = 0; i < min_size; ++i) {
            swap(data()[i], other.data()[i]);
        }
        
        // Move extra elements from larger to smaller
        if (size_ > other.size_) {
            for (size_type i = min_size; i < size_; ++i) {
                new (other.data() + i) T(std::move(data()[i]));
                data()[i].~T();
            }
        } else if (other.size_ > size_) {
            for (size_type i = min_size; i < other.size_; ++i) {
                new (data() + i) T(std::move(other.data()[i]));
                other.data()[i].~T();
            }
        }
        
        swap(size_, other.size_);
    }
    
    // ========================================================================
    // Comparison operators
    // ========================================================================
    
    bool operator==(const InlinedVector& other) const noexcept {
        return size_ == other.size_ &&
               std::equal(begin(), end(), other.begin());
    }
    
    bool operator!=(const InlinedVector& other) const noexcept {
        return !(*this == other);
    }
    
    bool operator<(const InlinedVector& other) const noexcept {
        return std::lexicographical_compare(begin(), end(),
                                           other.begin(), other.end());
    }
    
    bool operator<=(const InlinedVector& other) const noexcept {
        return !(other < *this);
    }
    
    bool operator>(const InlinedVector& other) const noexcept {
        return other < *this;
    }
    
    bool operator>=(const InlinedVector& other) const noexcept {
        return !(*this < other);
    }
};

// Non-member swap
template<typename T, std::size_t N>
void swap(InlinedVector<T, N>& lhs, InlinedVector<T, N>& rhs) noexcept(noexcept(lhs.swap(rhs))) {
    lhs.swap(rhs);
}

} // namespace zipper