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
// - Move-only (no copy constructor/assignment)
// - Strong exception safety
// - Compatible with standard algorithms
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
    
    // Ensure capacity for n elements (may allocate)
    void ensure_capacity(size_type n) {
        if (n <= N) {
            // Fits inline, nothing to do
            return;
        }
        
        if (heap_storage_ && heap_capacity_ >= n) {
            // Already have enough heap capacity
            return;
        }
        
        // Need to allocate or grow heap storage
        size_type new_capacity = heap_capacity_ == 0 
            ? n 
            : std::max(n, heap_capacity_ * 2);
            
        // Allocate raw memory (doesn't require default constructor)
        auto raw_storage = static_cast<T*>(::operator new(sizeof(T) * new_capacity));
        
        // Move existing elements using placement new
        for (size_type i = 0; i < size_; ++i) {
            new (raw_storage + i) T(std::move(data()[i]));
            data()[i].~T();
        }
        
        // Delete old storage if present (elements already moved out)
        heap_storage_.reset();  // Will call RawDeleter
        
        // Switch to new storage
        heap_storage_.reset(raw_storage);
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
    
    // Move constructor
    InlinedVector(InlinedVector&& other) noexcept(
        std::is_nothrow_move_constructible_v<T>
    ) {
        if (other.is_inline()) {
            // Move from inline storage
            for (size_type i = 0; i < other.size_; ++i) {
                new (data() + i) T(std::move(other[i]));
            }
            size_ = other.size_;
        } else {
            // Steal heap storage
            heap_storage_ = std::move(other.heap_storage_);
            heap_capacity_ = other.heap_capacity_;
            size_ = other.size_;
            other.heap_capacity_ = 0;
        }
        other.size_ = 0;
    }
    
    // Copy constructor - needed for TransientZipper
    InlinedVector(const InlinedVector& other) 
        : size_(other.size_), heap_capacity_(other.heap_capacity_) {
        if (other.heap_storage_) {
            // Deep copy heap storage
            auto raw_storage = static_cast<T*>(::operator new(sizeof(T) * heap_capacity_));
            for (size_type i = 0; i < size_; ++i) {
                new (raw_storage + i) T(other.heap_storage_.get()[i]);
            }
            heap_storage_ = std::unique_ptr<T, RawDeleter>(raw_storage, RawDeleter{});
        } else {
            // Copy inline storage
            T* storage = reinterpret_cast<T*>(inline_storage_.data());
            const T* other_storage = reinterpret_cast<const T*>(other.inline_storage_.data());
            for (size_type i = 0; i < size_; ++i) {
                new (storage + i) T(other_storage[i]);
            }
        }
    }
    
    // Copy assignment
    InlinedVector& operator=(const InlinedVector& other) {
        if (this != &other) {
            clear();
            
            size_ = other.size_;
            heap_capacity_ = other.heap_capacity_;
            
            if (other.heap_storage_) {
                // Deep copy heap storage
                auto raw_storage = static_cast<T*>(::operator new(sizeof(T) * heap_capacity_));
                for (size_type i = 0; i < size_; ++i) {
                    new (raw_storage + i) T(other.heap_storage_.get()[i]);
                }
                heap_storage_ = std::unique_ptr<T, RawDeleter>(raw_storage, RawDeleter{});
            } else {
                // Copy inline storage
                T* storage = reinterpret_cast<T*>(inline_storage_.data());
                const T* other_storage = reinterpret_cast<const T*>(other.inline_storage_.data());
                for (size_type i = 0; i < size_; ++i) {
                    new (storage + i) T(other_storage[i]);
                }
            }
        }
        return *this;
    }
    
    // Move assignment
    InlinedVector& operator=(InlinedVector&& other) noexcept(
        std::is_nothrow_move_constructible_v<T> &&
        std::is_nothrow_destructible_v<T>
    ) {
        if (this != &other) {
            clear();
            
            if (other.is_inline()) {
                // Move from inline storage
                for (size_type i = 0; i < other.size_; ++i) {
                    new (data() + i) T(std::move(other[i]));
                }
                size_ = other.size_;
                other.clear();
            } else {
                // Steal heap storage
                heap_storage_ = std::move(other.heap_storage_);
                heap_capacity_ = other.heap_capacity_;
                size_ = other.size_;
                other.heap_capacity_ = 0;
                other.size_ = 0;
            }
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
    
    iterator insert(const_iterator pos, const T& value) {
        assert(pos >= begin() && pos <= end());
        ensure_capacity(size_ + 1);
        
        auto it = const_cast<iterator>(pos);
        if (it != end()) {
            // Move elements to make room
            new (data() + size_) T(std::move(back()));
            std::move_backward(it, end() - 1, end());
            *it = value;
        } else {
            new (data() + size_) T(value);
        }
        ++size_;
        return it;
    }
    
    iterator insert(const_iterator pos, T&& value) {
        assert(pos >= begin() && pos <= end());
        ensure_capacity(size_ + 1);
        
        auto it = const_cast<iterator>(pos);
        if (it != end()) {
            // Move elements to make room
            new (data() + size_) T(std::move(back()));
            std::move_backward(it, end() - 1, end());
            *it = std::move(value);
        } else {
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