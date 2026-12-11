#pragma once

namespace CORE::Internal::Optimizations {

// Which chains of equality tests the minterm tree's equality switch (backlog
// item 37, EngineOptions::equality_switch_min_chain) turns into one lookup.
// Only meaningful when the switch is on; every value gives the same bitset for
// every event, only how a chain is walked changes.
//   All           integer and string chains (the switch as first built).
//   IntegersOnly  integer chains only; a string chain stays a chain of tests.
// Why the choice exists (overnight S15, 2026-12-06): an integer chain becomes
// a dense table (one bounds check and one load) and wins clearly, while a
// string chain becomes a bisection over sorted keys whose direction at each
// step depends on the event's value, so the CPU mispredicts it (branch misses
// per event 0.62 -> 1.95 on str_eq_ladder_16) and it is slower than the chain
// it replaces, whose outcome the predictor learns (real taxis 1.15x -> 0.92x
// against the improved baseline). IntegersOnly keeps the first and drops the
// second.
// Dependency-free (like the *_strategy.hpp headers) so the rest of the engine
// can name it without knowing how the switch is implemented.
enum class EqualitySwitchKeys {
  All,
  IntegersOnly,
};

}  // namespace CORE::Internal::Optimizations
