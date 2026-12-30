// Small stand-ins for the parts of Chromium's //base that registry.cc uses, so
// that the patched file can be compiled and run without a full Chromium build.
#pragma once
#include <windows.h>
#include <algorithm>
#include <cassert>
#include <compare>
#include <cstdlib>
#include <expected>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>
#define BASE_EXPORT
#define DCHECK(x) if (!(x)) std::abort(); else std::cerr
#define CHECK(x) DCHECK(x)
#define DCHECK_EQ(a, b) DCHECK((a) == (b))
#define DCHECK_GT(a, b) DCHECK((a) > (b))
#define DCHECK_LE(a, b) DCHECK((a) <= (b))
#define DCHECK_LT(a, b) DCHECK((a) < (b))
#define CHECK_LT(a, b) DCHECK((a) < (b))
#define CHECK_EQ(a, b) DCHECK((a) == (b))
#define NOTREACHED() std::abort()
#define UNSAFE_TODO(...) __VA_ARGS__
#define UNSAFE_BUFFERS(...) __VA_ARGS__
namespace base {
template <class T, class E> using expected = std::expected<T, E>;
template <class E> std::unexpected<E> unexpected(E e) { return std::unexpected<E>(e); }
template <class T> T ok(T t) { return t; }
template <class T> auto as_byte_span(T& t) { return std::as_bytes(std::span(t)); }
template <class Sig> struct OnceCallback : std::function<Sig> {
  using std::function<Sig>::function;
  bool is_null() const { return !*this; }
  void Run() && { (*this)(); }
};
template <class Tag, class T> struct StrongAlias {
  T v;
  constexpr explicit StrongAlias(T t) : v(t) {}
  constexpr T value() const { return v; }
};
template <class T> struct HeapArray : std::vector<T> {
  static HeapArray WithSize(size_t n) { HeapArray h; h.resize(n); return h; }
};
inline wchar_t* WriteInto(std::wstring* s, size_t n) {
  s->resize(n - 1);
  return s->data();
}
namespace win {
struct ScopedHandle {
  HANDLE h = nullptr;
  bool is_valid() const { return h; }
  HANDLE get() const { return h; }
  void Set(HANDLE n) { Close(); h = n; }
  void Close() { if (h) CloseHandle(h); h = nullptr; }
  ~ScopedHandle() { Close(); }
};
struct ObjectWatcher {
  struct Delegate { virtual ~Delegate() = default; virtual void OnObjectSignaled(HANDLE) = 0; };
  bool StartWatchingOnce(HANDLE, Delegate*) { return true; }
};
}  // namespace win
}  // namespace base
