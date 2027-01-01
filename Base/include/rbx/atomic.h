#pragma once

#if defined(__linux__)
// Phase 21 (threading/atomics): Linux previously fell through to the
// #error at the bottom of this file, so every translation unit that
// includes rbx/atomic.h -- threadsafe.h, TaskScheduler.h and everything
// built on them, i.e. the shared core Studio sits on -- failed to
// compile on Linux at all. This branch gives Linux the same API and
// the same sequentially-consistent semantics as the __sync branch
// below (which stays byte-identical for iOS/macOS/Android), using the
// __atomic builtins GCC has shipped since 4.7. Unlike that branch,
// plain load/store (operator T / operator=) are real atomic
// operations here instead of unsynchronised accesses, because the
// concurrency catchers in threadsafe.h read the value from other
// threads. compare_and_swap(value, comparand) returns the previous
// value, matching __sync_val_compare_and_swap and the Windows
// BOOST_INTERLOCKED_COMPARE_EXCHANGE branch.
namespace rbx
{
    template<typename T>
    class atomic
    {
        mutable T v;
    public:
        atomic(T value = 0) : v(value) {}

        T operator=(T value)
        {
            __atomic_store_n(&v, value, __ATOMIC_SEQ_CST);
            return value;
        }

        operator T() const
        {
            return __atomic_load_n(&v, __ATOMIC_SEQ_CST);
        }

        T compare_and_swap(T value, T comparand)
        {
            T expected = comparand;
            __atomic_compare_exchange_n(&v, &expected, value, false,
                                        __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
            // On success expected still holds comparand (the previous
            // value); on failure the builtin overwrote it with the
            // actual previous value. Either way it is the return
            // value the other branches produce.
            return expected;
        }

        T operator++()
        {
            return __atomic_add_fetch(&v, 1, __ATOMIC_SEQ_CST);
        }

        T operator--()
        {
            return __atomic_sub_fetch(&v, 1, __ATOMIC_SEQ_CST);
        }

        T operator++(int)
        {
            return __atomic_fetch_add(&v, 1, __ATOMIC_SEQ_CST);
        }

        T operator--(int)
        {
            return __atomic_fetch_sub(&v, 1, __ATOMIC_SEQ_CST);
        }

        T swap(T value)
        {
            return __atomic_exchange_n(&v, value, __ATOMIC_SEQ_CST);
        }
    };
} // namespace rbx

#elif defined(RBX_PLATFORM_IOS) || defined(__APPLE__) || __ANDROID__
namespace rbx
{
    template<typename T>
    class atomic
    {
        T v;
    public:
        atomic(T value = 0) : v(value) {}
        
        T operator=(T v)
        {
            this->v = v;
            return v;
        }
        
        operator T() const { return v; }
        
        T compare_and_swap(T value, T comparand) {
            return __sync_val_compare_and_swap(&v, comparand, value);
        }
        
        T operator++() {
            return __sync_add_and_fetch(&v, 1);
        }
        
        T operator--() {
            return __sync_sub_and_fetch(&v, 1);
        }
        
        T operator++(int) {
            return __sync_fetch_and_add(&v, 1);
        }
        
        T operator--(int) {
            return __sync_fetch_and_sub(&v, 1);
        }
        
        T swap(T value)
        {
            return __sync_lock_test_and_set(&v, value);
        }
    };
} // namespace rbx

#elif defined(_WIN32)  // Windows

#include "rbx/debug.h"
#include "boost/detail/interlocked.hpp"
#include "boost/static_assert.hpp"
#include <cstdint>

namespace rbx
{
    template <typename T>
    class atomic
    {
        BOOST_STATIC_ASSERT(sizeof(T) == sizeof(long));
        long v;

    public:
        atomic(T value = 0) : v(value)
        {
            // http://msdn.microsoft.com/en-us/library/ms683614.aspx: The variable pointed to must be aligned on a 32-bit boundary
            RBXASSERT((((uintptr_t)(&(this->v))) & (sizeof(T) - 1)) == 0);
        }

        T operator=(T v)
        {
            this->v = v;
            return v;
        }

        operator T() const { return v; }

        T compare_and_swap(T value, T comparand) {
            return BOOST_INTERLOCKED_COMPARE_EXCHANGE(&v, value, comparand);
        }

        T operator++() {
            return BOOST_INTERLOCKED_INCREMENT(&v);
        }

        T operator--() {
            return BOOST_INTERLOCKED_DECREMENT(&v);
        }

        T operator++(int) {
            return BOOST_INTERLOCKED_INCREMENT(&v)-1;
        }

        T operator--(int) {
            return BOOST_INTERLOCKED_DECREMENT(&v)+1;
        }

        T swap(T value) {
            return BOOST_INTERLOCKED_EXCHANGE(&v, value);
        }
    };
} // namespace rbx
#else // you are using the wrong atomic
#error "not supported"
#endif
