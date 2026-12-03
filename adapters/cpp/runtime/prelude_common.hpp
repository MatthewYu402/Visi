// prelude_common.hpp: the part of every generated prelude that never changes.
//
// The standard headers a LeetCode C++ solution may use without including them,
// and the runtime (leetcode_types.hpp brings ListNode, TreeNode, and trace.hpp).
// The driver's prelude.hpp includes this file first, then adds what depends on
// the problem: `using namespace std;` and the node classes from comments.
//
// Every standard header is named, because <bits/stdc++.h> does not exist in
// libc++ (macOS).
//
// The sandbox image compiles this file once into a precompiled header,
// prelude_common.hpp.pch (sandbox/cpp.Dockerfile), so a run does not parse it
// again in the rewriter and again in the compiler. Change it here only: the
// image is rebuilt from this file.

#ifndef TRACE_PRELUDE_COMMON_HPP
#define TRACE_PRELUDE_COMMON_HPP

// Checked indexing (trace-format.md, Errors): operator[] of vector, string, and
// deque aborts on an index out of range instead of reading past the end, so an
// off-by-one ends in an error the trace shows, not in a value that happens to
// be there. Defined before any standard header: libstdc++ reads
// _GLIBCXX_ASSERTIONS, libc++ (macOS) its hardening mode. A raw array is not
// checked.
#ifndef _GLIBCXX_ASSERTIONS
#define _GLIBCXX_ASSERTIONS 1
#endif
#ifndef _LIBCPP_HARDENING_MODE
#define _LIBCPP_HARDENING_MODE _LIBCPP_HARDENING_MODE_FAST
#endif

#include <algorithm>
#include <array>
#include <bitset>
#include <cassert>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <new>
#include <numeric>
#include <optional>
#include <queue>
#include <set>
#include <sstream>
#include <stack>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "leetcode_types.hpp"  // ListNode, TreeNode, and trace.hpp

// The replaced global operator delete (trace-format.md, Inputs): it tells the
// runtime when a node an input points at is deleted, so that input is left out
// of later steps instead of being followed into freed memory. The program is one
// translation unit (the user's code and main), so these are defined once.
// operator new is replaced too, with the same malloc the standard libraries'
// own use, so every delete here frees what a new here allocated.
void* operator new(std::size_t size) {
  if (size == 0) size = 1;
  while (true) {
    if (void* p = std::malloc(size)) return p;
    std::new_handler handler = std::get_new_handler();
    if (handler == nullptr) throw std::bad_alloc();
    handler();
  }
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* p) noexcept { ::trace::note_delete(p); std::free(p); }
void operator delete(void* p, std::size_t) noexcept { ::trace::note_delete(p); std::free(p); }
void operator delete[](void* p) noexcept { ::trace::note_delete(p); std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { ::trace::note_delete(p); std::free(p); }

#endif  // TRACE_PRELUDE_COMMON_HPP
