# R2K16 on Linux — Boost.Signals (v1) audit and disposition

Status: **audit and decision record only.** Nothing was compiled, linked or
run; no clone, no checkout, no build. Audited 2026-12-31 against
`linux-main` at `bd4479fb` through the GitHub API (`get_file_contents`;
`search_code` returns `total_count: 0` for this repo even for terms known to
exist, e.g. `RBX_LINUX` and `DataModel`, so it is not indexed and proves
nothing). Read first: `docs/linux-dependencies.md` and
`docs/linux-rendering.md` (wave-1 inventories).

## Headline finding

**The engine does not use `boost::signal`. It has its own signal
implementation, `rbx::signal`, and that is what first-party code uses.**
Boost.Signals v1 is therefore not a Linux porting blocker for the engine
code audited here — but it *is* currently a configure-time blocker, because
`cmake/Modules/Boost.cmake` asks CMake for a `signals` component that modern
Boost no longer ships (see "The one real blocker" below).

Evidence, from files actually read:

- `Base/include/rbx/signal.h` (21,681 chars) defines `rbx::signals::signal`,
  `rbx::signals::connection`, `rbx::signals::scoped_connection` (plus a
  `scoped_connection_logged` variant) and the public alias-style wrapper
  `rbx::signal<Signature>` (line 656) over
  `signals::signal_with_args<arity, Signature>` for 0–7 arguments. Its own
  comment (lines 42–54) says the classes "mimic a small fraction of the
  features contained in boost signals" and that the advantage over
  `boost::signal` is limited thread safety for connect/disconnect (firing is
  single-threaded). It includes `boost/type_traits.hpp`, `boost/any.hpp`,
  `rbx/boost.hpp`, `rbx/threadsafe.h`, `rbx/callable.h` — **not**
  `boost/signals.hpp`.
- `Base/rbx/Signal.cpp` only defines
  `rbx::signals::slot_exception_handler`; no Boost.Signals symbols.
- `Base/include/rbx/Boost.hpp` (the central Boost include) pulls
  `boost/shared_ptr.hpp`, `boost/bind.hpp`, `boost/scoped_ptr.hpp`,
  `boost/weak_ptr.hpp`, type traits, `boost/throw_exception.hpp`,
  `boost/static_assert.hpp`, `boost/noncopyable.hpp` — no signals header.
- Consumers read use the in-house type throughout, e.g.
  `App/include/reflection/Event.h` (`rbx::signals::connection connect(...)`,
  `SignalType = rbx::signal<Signature>` / `rbx::remote_signal<Signature>`),
  `App/include/v8datamodel/DataModel.h` (ten `rbx::signal<...>` members, one
  `rbx::signals::scoped_connection`), `App/include/v8tree/Instance.h`
  (`childAddedSignal`, `ancestryChangedSignal`, … all `rbx::signal<...>`),
  `App/include/script/ScriptContext.h` (`rbx::signal`, `scoped_connection`,
  `connection`), `App/include/util/standardout.h` (`rbx::signal`),
  `ClientShared/SDLGameController.h` (four
  `rbx::signals::scoped_connection` members).
- Zero occurrences of `boost::signal`, `boost/signals.hpp`, `boost::signals`,
  `signals2` or `boost::trackable` in any first-party file read (full list
  under "Audit scope"). The only `trackable` hit anywhere read is the
  vendored source filename in `boostlibs/CMakeLists.txt`.

## Why v1 cannot come from the distro anyway

Boost.Signals v1 was deprecated in favour of Signals2 for years and was
**removed in Boost 1.69**; current distro Boost packages (the system Boost
Phase 10 mandates, see `docs/linux-dependencies.md`) contain no
`boost/signals.hpp` header and no `libboost_signals` library. The vendored
trees in this repo still have it (contrib `boost_1_55_0` on non-Linux,
`Library/boost` 1.74.0 — itself already past the removal, one of the three
version discrepancies the dependencies inventory flags), which is why
Windows/Android builds never noticed. On Linux there is nothing to link
against: any real `boost::signal` use would have to migrate to Signals2 or
to `rbx::signal`. The audit found none.

## The one real blocker: `Boost.cmake` requests the `signals` component

`cmake/Modules/Boost.cmake` on Linux currently does:

```cmake
find_package(Boost REQUIRED COMPONENTS
  chrono iostreams signals filesystem thread system)
```

and mirrors the same list in the `RBX_BOOST_LINK_LIBRARIES` loop. With a
modern system Boost, CMake's FindBoost / BoostConfig has no `signals`
component, so `REQUIRED` makes configure fail on Linux before anything
compiles — even though nothing needs the library. This file is **outside
this front's possession** (docs + listed first-party headers only; root/Base/
GfxCore CMake belong to other fronts), so no patch is prepared here. The
owning front's fix is mechanical and one line in each of the two lists:

```diff
 find_package(Boost REQUIRED COMPONENTS
-  chrono iostreams signals filesystem thread system)
+  chrono iostreams filesystem thread system)
 ...
 foreach(_rbx_boost_component
-    chrono iostreams signals filesystem thread system)
+    chrono iostreams filesystem thread system)
```

Rationale to carry in that commit: components must match what first-party
code actually links; `signals` was copied from the `boostlibs` vendored
source list, but the engine's signals are `rbx::signal`
(`Base/include/rbx/signal.h`), and Boost.Signals v1 does not exist in modern
Boost. Build pending until a Linux configure actually runs.

`boostlibs/CMakeLists.txt` needs no change from this front: on Linux it
already compiles an intentionally empty TU (system Boost instead), and its
non-Linux branch still compiles the vendored
`libs/signals/src/{connection,named_slot_map,signal_base,slot,trackable}.cpp`
for the platforms that have that tree. Removing those five lines on
non-Linux is a separate, optional cleanup for whoever owns `boostlibs`, and
only after the full-tree grep below confirms no `boost::signal` use —
deleting them while some unaudited TU still includes `boost/signals.hpp`
would break Windows/Android link for no Linux benefit.

## If the full-tree grep finds a real `boost::signal` use

Migration target, in order of preference:

1. **`rbx::signal`** — already the house type, thread-safe connect/
   disconnect, no new dependency. Check arity (0–7 args supported) and that
   the slot return value is unused: `rbx::signal::operator()` returns
   `void` and routes slot exceptions to `slot_exception_handler`.
2. **Boost.Signals2** (`boost/signals2.hpp`, header-only, present in modern
   Boost) — only if the use genuinely needs combiners, slot groups/ordering
   or `trackable`-style lifetime tracking that `rbx::signal` lacks.

API mapping (v1 → Signals2), for whoever does that migration:

| Boost.Signals v1 | Boost.Signals2 | Notes |
|---|---|---|
| `#include <boost/signals.hpp>` | `#include <boost/signals2.hpp>` | Header-only; nothing to link |
| `boost::signal<R(A...)>` | `boost::signals2::signal<R(A...)>` | Same signature syntax |
| `boost::signals::connection` | `boost::signals2::connection` | Copyable handle; `disconnect()`, `connected()` |
| `boost::signals::scoped_connection` | `boost::signals2::scoped_connection` | Disconnects on destruction; **not copyable, movable in C++11** — v1's was copyable-ish via assignment from `connection`; storing it in containers or assigning from a temporary needs checking |
| `sig.connect(slot)` | `sig.connect(slot)` | Returns `connection` in both |
| `sig.connect(group, slot)` / `at_front` | same names | Group ordering semantics preserved |
| `sig()` returns combiner result (default: last slot's return, `boost::optional<R>`) | same default combiner | **Slot return risk:** code doing `*sig()` or testing the optional keeps working; code relying on v1's exact `last_value` behaviour with zero slots (empty optional) also matches. The risk is the opposite direction — migrating to `rbx::signal`, which discards returns entirely |
| `boost::signals::trackable` base + auto-disconnect | `boost::signals2::trackable`, or `slot.track_foreign(shared_ptr)` / `track(shared_ptr)` | **Lifetime risk:** Signals2 `trackable` exists but is not thread-safe in the same way; prefer `track_foreign` with the existing `shared_ptr` ownership. `rbx::signal` has no tracking at all — lifetime is the caller's `scoped_connection` |
| `sig.num_slots()`, `sig.empty()`, `sig.disconnect_all_slots()` | same names | `rbx::signal` has `empty()` only |
| Not thread-safe | Thread-safe by default (`mutex` template param) | Behaviour change: slots may now be invoked while another thread disconnects; re-entrancy during emission is handled by Signals2, was UB-ish in v1 |

Risks that make a blind sed unsafe, and why no header patch is prepared in
this front: (a) `scoped_connection` copy/assignment semantics differ;
(b) slot return values are silently dropped if the target is `rbx::signal`
but preserved by Signals2 — the right target depends on the call site;
(c) `trackable` lifetime assumptions; (d) exception propagation — v1 and
Signals2 propagate slot exceptions to the caller, `rbx::signal` catches into
`slot_exception_handler`. With zero audited call sites, there is nothing
mechanical-and-safe to patch; inventing a shim header
(`boost/signals.hpp` → signals2 aliases) is explicitly **not** recommended:
it would shadow a system header name, hide the migration, and break the
moment a TU uses a v1-only name the shim forgot.

## Audit scope and its limit (declared)

`search_code` does not index this repo (0 results for known-present terms),
and clone/build are barred, so this is a **central-headers audit, not a
full-tree grep**. Files read in full or grepped for
`boost::signal|boost/signals|signals2|scoped_connection|rbx::signals|trackable`:

`Base/include/rbx/signal.h`, `Base/rbx/Signal.cpp`, `Base/rbx/boost.cpp`,
`Base/include/rbx/Boost.hpp`, `Base/include/rbx/callable.h`,
`Base/include/rbx/TaskScheduler.h`, `Base/include/rbx/Thread.hpp`,
`Base/include/rbx/threadsafe.h`, `Base/include/RbxBase.h`,
`App/include/stdafx.h`, `App/include/reflection/{Event,Callback,Object,Descriptor}.h`,
`App/include/util/{Object,standardout,Http}.h`,
`App/include/v8datamodel/DataModel.h`, `App/include/v8tree/Instance.h`,
`App/include/script/ScriptContext.h`, `ClientShared/SDLGameController.h`,
`Rendering/GfxCore/{CMakeLists.txt,DeviceCreate.cpp,GL/DeviceGL.h,GL/CardboardVRGL.cpp,GL/GearVRGL.cpp}`,
`Rendering/GfxBase/include/GfxBase/FrameRateManager.h`,
`cmake/Modules/{Boost,VrApi}.cmake`, `boostlibs/CMakeLists.txt`,
plus directory listings of `Base/`, `Base/include/rbx/`, `App/include/`,
`Rendering/`, `ClientShared/`. (`App/include/gui/GuiObject.h` does not exist
at that path; not read.)

What this does **not** prove: that no `.cpp` deep in `App/`, `Network/`,
Studio or platform shells includes `boost/signals.hpp` directly. The
central-include evidence makes it unlikely (every signal-typed member found
is `rbx::signal`, and the house header that would re-export Boost.Signals
does not), but "unlikely" is not "none". Closing gate, to run in the first
environment where a checkout is allowed, before deleting the vendored
signals sources or declaring Phase 10 done:

```sh
grep -rnE 'boost::signals?|boost/signals\.hpp|signals::trackable' \
  --include='*.h' --include='*.hpp' --include='*.cpp' --include='*.mm' \
  App Base ClientShared Network Rendering WindowsClient \
  | grep -v 'rbx::signals' | grep -v 'similar to boost::signal'
```

Expected: no output. Any hit gets the migration table above, one commit per
call-site cluster, build per feature per the house method.

## Decision summary

- No Signals2 migration and no shim: nothing audited needs either.
- `rbx::signal` stays the engine's signal type on Linux, unchanged.
- The only action owed is dropping `signals` from the two component lists
  in `cmake/Modules/Boost.cmake` (owning front; diff above), without which
  Linux configure fails against modern Boost.
- Full-tree grep gate above closes the residual uncertainty when a checkout
  is permitted. Build/configure evidence: **pending** — none of this was
  compiled.
