#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace zipper {

// ============================================================================
// InlinedVector - Zero-allocation vector for small sizes
// ============================================================================
// Stores up to N elements inline without heap allocation.
// Designed for the zipper's breadcrumb path which rarely exceeds depth 64.
// 
// Key properties:
// - Zero heap allocations for size() <= N
// - Move-only (no copy constructor/assignment)
// - Strong exception safety
// - Compatible with standard algorithms
//
// This replaces immer::vector<breadcrumb> to achieve zero-allocation navigation
// required by Calibrate's L1/L2 validators.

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
    // Use aligned storage for proper alignment of T
    alignas(T) std::array<std::byte, sizeof(T) * N> storage_;
    size_type size_ = 0;
    
    // Helper to get pointer to storage
    T* data() noexcept {
        return reinterpret_cast<T*>(storage_.data());
    }
    
    const T* data() const noexcept {
        return reinterpret_cast<const T*>(storage_.data());
    }

public:
    // ========================================================================
    // Constructors and destructor
    // ========================================================================
    
    InlinedVector() noexcept = default;
    
    explicit InlinedVector(size_type count, const T& value = T{}) {
        if (count > N) {
            throw std::length_error("InlinedVector size exceeds capacity");
        }
        for (size_type i = 0; i < count; ++i) {
            new (data() + i) T(value);
        }
        size_ = count;
    }
    
    template<typename InputIt>
    InlinedVector(InputIt first, InputIt last) {
        size_type count = std::distance(first, last);
        if (count > N) {
            throw std::length_error("InlinedVector size exceeds capacity");
        }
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
        for (size_type i = 0; i < other.size_; ++i) {
            new (data() + i) T(std::move(other[i]));
        }
        size_ = other.size_;
        other.clear();
    }
    
    // Delete copy operations (move-only)
    InlinedVector(const InlinedVector&) = delete;
    InlinedVector& operator=(const InlinedVector&) = delete;
    
    // Move assignment
    InlinedVector& operator=(InlinedVector&& other) noexcept(
        std::is_nothrow_move_constructible_v<T> &&
        std::is_nothrow_destructible_v<T>
    ) {
        if (this != &other) {
            clear();
            for (size_type i = 0; i < other.size_; ++i) {
                new (data() + i) T(std::move(other[i]));
            }
            size_ = other.size_;
            other.clear();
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
    
    [[nodiscard]] size_type max_size() const noexcept { return N; }
    
    [[nodiscard]] size_type capacity() const noexcept { return N; }
    
    void reserve(size_type new_cap) {
        if (new_cap > N) {
            throw std::length_error("InlinedVector reserve exceeds capacity");
        }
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
        if (size_ >= N) {
            throw std::length_error("InlinedVector push_back exceeds capacity");
        }
        new (data() + size_) T(value);
        ++size_;
    }
    
    void push_back(T&& value) {
        if (size_ >= N) {
            throw std::length_error("InlinedVector push_back exceeds capacity");
        }
        new (data() + size_) T(std::move(value));
        ++size_;
    }
    
    template<typename... Args>
    reference emplace_back(Args&&... args) {
        if (size_ >= N) {
            throw std::length_error("InlinedVector emplace_back exceeds capacity");
        }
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
        if (count > N) {
            throw std::length_error("InlinedVector resize exceeds capacity");
        }
        
        if (count < size_) {
            // Destroy excess elements
            for (size_type i = count; i < size_; ++i) {
                data()[i].~T();
            }
        } else if (count > size_) {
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
        if (size_ >= N) {
            throw std::length_error("InlinedVector insert exceeds capacity");
        }
        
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
        if (size_ >= N) {
            throw std::length_error("InlinedVector insert exceeds capacity");
        }
        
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