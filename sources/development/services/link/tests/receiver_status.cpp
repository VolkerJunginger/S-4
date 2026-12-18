// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/receiver_status.hpp"
#include <cassert>
#include <iostream>
using namespace s4link::display;
int main() {
  assert(network("S4RX1 10000000 1 1")->usb == 1);
  for (const auto* text : {"S4RX1 -1 1 1", "S4RX1 1 2 0", "S4RX1 1 0 0 extra", "S4RX1 18446744073709551616 0 0", ""}) assert(!network(text));
  assert(!sample("S4RX1 1 0 0 0")); assert(!sample("S4RX1 1 1 0 nan"));
  char directory[] = "/tmp/s4-status-publish-XXXXXX"; const std::string root = mkdtemp(directory);
  const auto file = root + "/status";
  s4link::control::write(file, "original");
  s4link::control::write(file + ".new-" + std::to_string(getpid()), "blocked");
  publish(file + "/invalid-child", "ignored"); // ENOTDIR must not propagate or truncate
  assert(s4link::control::read(file) == "original");
  publish(file, "replacement"); // a stale PID-derived temporary no longer blocks publication
  assert(s4link::control::read(file) == "replacement");
  assert(s4link::control::read(file + ".new-" + std::to_string(getpid())) == "blocked");
  std::filesystem::remove_all(root);
  Monitor monitor;
  uint64_t now = 10000000, rendered = 0, silent = 0, drops = 0;
  auto read = [&](unsigned source = 1, bool online = true, bool ack = true, uint64_t revision = 1, bool dsp = true) {
    return monitor.update(now, source, online, ack, revision, 100, Network{now, 1, 1}, Sample{now, revision, rendered, silent}, dsp ? now : 0, drops);
  };
  assert(read(0) == (View{1, 0, 0}));
  assert(read(1, false) == (View{1, 2, 5}));
  assert(read(1, true, false) == (View{1, 3, 1}));
  assert(read() == (View{1, 4, 1}));
  now += 1000000; rendered += 48000;
  assert(read() == (View{1, 5, 2})); // valid frames even if sample amplitudes are zero
  now += 1000000; rendered += 42000; silent += 6000;
  assert(read() == (View{1, 5, 3}));
  now += 1000000; rendered += 48000;
  assert(read() == (View{1, 5, 3})); // hold gap warning
  now += 1100000; rendered += 48000;
  assert(read() == (View{1, 5, 2}));
  ++drops; now += 100000; assert(read() == (View{1, 5, 4}));
  now += 3000000; rendered += 48000;
  assert(read(1, true, true, 1, false) == (View{1, 6, 0}));
  assert(read(1, true, true, 2) == (View{1, 4, 1})); // source/delay change resets baselines
  now += 1000000; rendered = 0; silent = 48000; assert(read(1, true, true, 2).buffer == 1); // daemon restart rollback
  now += 4000000; silent += 192000; assert(read(1, true, true, 2).receive == 4);
  assert(monitor.update(now, 1, true, true, 2, 100, Network{now - 3000000, 1, 1}, {}, now, 0) == (View{0, 1, 5}));
  assert(monitor.update(now, 0, true, false, 2, 100, Network{now, 0, 0}, {}, now, 0) == (View{4, 0, 0}));
  assert(monitor.update(now, 0, true, false, 2, 100, Network{now + 1, 0, 0}, {}, now, 0).network == 0);
  std::cout << "PASS: receiver status, silence vs missing data, gap hold, local underrun, source/revision, rollback, stale service, missing source and paused DSP\n";
}
