// Forced into every C++ file of the PS5 build: what libc++ 18 lacks and ReXGlue uses.
#pragma once
#if defined(__cplusplus) && __cplusplus >= 202002L
#include <atomic>
#include <cstddef>
#include <type_traits>
#include <version>
#ifndef __cpp_lib_atomic_ref
namespace std {
/** std::atomic_ref for the trivially copyable types of 1, 2, 4 and 8 bytes, over the compiler's atomics. */
template <class T>
class atomic_ref {
  static_assert(is_trivially_copyable_v<T>);
  static_assert(sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 || sizeof(T) == 8);
  T* p_;
  static constexpr int O(memory_order o) noexcept { return static_cast<int>(o); }
  static constexpr int F(memory_order o) noexcept {
    return o == memory_order_acq_rel   ? __ATOMIC_ACQUIRE
           : o == memory_order_release ? __ATOMIC_RELAXED
                                       : static_cast<int>(o);
  }

 public:
  using value_type = T;
  static constexpr size_t required_alignment = sizeof(T) > alignof(T) ? sizeof(T) : alignof(T);
  static constexpr bool is_always_lock_free = true;
  explicit atomic_ref(T& v) noexcept : p_(__builtin_addressof(v)) {}
  atomic_ref(const atomic_ref&) noexcept = default;
  atomic_ref& operator=(const atomic_ref&) = delete;
  bool is_lock_free() const noexcept { return true; }
  T load(memory_order o = memory_order_seq_cst) const noexcept {
    alignas(T) unsigned char b[sizeof(T)];
    T* r = reinterpret_cast<T*>(b);
    __atomic_load(p_, r, O(o));
    return *r;
  }
  operator T() const noexcept { return load(); }
  void store(T v, memory_order o = memory_order_seq_cst) const noexcept {
    __atomic_store(p_, __builtin_addressof(v), O(o));
  }
  T operator=(T v) const noexcept {
    store(v);
    return v;
  }
  T exchange(T v, memory_order o = memory_order_seq_cst) const noexcept {
    alignas(T) unsigned char b[sizeof(T)];
    T* r = reinterpret_cast<T*>(b);
    __atomic_exchange(p_, __builtin_addressof(v), r, O(o));
    return *r;
  }
  bool compare_exchange_strong(T& e, T d, memory_order s, memory_order f) const noexcept {
    return __atomic_compare_exchange(p_, __builtin_addressof(e), __builtin_addressof(d), false, O(s), O(f));
  }
  bool compare_exchange_weak(T& e, T d, memory_order s, memory_order f) const noexcept {
    return __atomic_compare_exchange(p_, __builtin_addressof(e), __builtin_addressof(d), true, O(s), O(f));
  }
  bool compare_exchange_strong(T& e, T d, memory_order o = memory_order_seq_cst) const noexcept {
    return compare_exchange_strong(e, d, o, static_cast<memory_order>(F(o)));
  }
  bool compare_exchange_weak(T& e, T d, memory_order o = memory_order_seq_cst) const noexcept {
    return compare_exchange_weak(e, d, o, static_cast<memory_order>(F(o)));
  }
  T fetch_add(T v, memory_order o = memory_order_seq_cst) const noexcept requires is_integral_v<T> {
    return __atomic_fetch_add(p_, v, O(o));
  }
  T fetch_sub(T v, memory_order o = memory_order_seq_cst) const noexcept requires is_integral_v<T> {
    return __atomic_fetch_sub(p_, v, O(o));
  }
  T fetch_and(T v, memory_order o = memory_order_seq_cst) const noexcept requires is_integral_v<T> {
    return __atomic_fetch_and(p_, v, O(o));
  }
  T fetch_or(T v, memory_order o = memory_order_seq_cst) const noexcept requires is_integral_v<T> {
    return __atomic_fetch_or(p_, v, O(o));
  }
  T fetch_xor(T v, memory_order o = memory_order_seq_cst) const noexcept requires is_integral_v<T> {
    return __atomic_fetch_xor(p_, v, O(o));
  }
  T operator++() const noexcept requires is_integral_v<T> { return fetch_add(1) + 1; }
  T operator++(int) const noexcept requires is_integral_v<T> { return fetch_add(1); }
  T operator--() const noexcept requires is_integral_v<T> { return fetch_sub(1) - 1; }
  T operator--(int) const noexcept requires is_integral_v<T> { return fetch_sub(1); }
};
template <class T>
atomic_ref(T&) -> atomic_ref<T>;
}  // namespace std
#endif
#endif
