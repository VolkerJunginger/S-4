// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cmath>
#include <optional>
namespace s4link {
// Sorted explicit choices. The patch sets index4 after host startup; the
// native initial value is100ms until the initial knob bindings have settled.
inline constexpr std::array<unsigned, 11> receiverLatencyMs{10, 15, 20, 50, 100, 150, 200, 250, 300, 400, 500};
inline std::optional<unsigned> latencyChoice(double value) {
  if (!std::isfinite(value) || value < 0 || value > receiverLatencyMs.size() - 1) return {};
  return receiverLatencyMs[size_t(std::floor(value + .5))];
}
}
