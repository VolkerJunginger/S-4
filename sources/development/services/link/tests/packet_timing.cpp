// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/packet_timing.hpp"
#include <cassert>
#include <iostream>
#include <thread>
int main() {
  s4link::timing::Packets timing;
  timing.observe(100040000, 100000000, 100003000, 100100000, 50000);
  timing.observe(100051000, 100000000, 100003000, 100100000, 50000); // partial late
  timing.observe(100060000, 100000000, 100003000, 100100000, 50000); // whole packet late
  timing.observe(100040000, 100000000, 100003000, 100030000, 50000); // invalid inspection clock
  const auto json = timing.json();
  assert(json.find("\"valid_packets\":3") != std::string::npos);
  assert(json.find("\"late_at_begin\":2") != std::string::npos);
  assert(json.find("\"late_for_entire_packet\":1") != std::string::npos);
  assert(json.find("\"invalid_mapping\":1") != std::string::npos);
  assert(json.find("\"max_us\":60000") != std::string::npos);
  s4link::timing::Histogram histogram;
  histogram.add(-1000000); histogram.add(2000000);
  assert(histogram.json().find("\"above_range\":1") != std::string::npos);
  assert(histogram.json().find("\"below_range\":1") != std::string::npos);
  std::thread writer([&] { for (int i = 0; i < 10000; ++i) histogram.add(i); });
  for (int i = 0; i < 100; ++i) assert(!histogram.json().empty());
  writer.join();
  std::cout << "PASS: bounded atomic timing histogram, partial/full deadline misses, invalid mapping and concurrent status reads\n";
}
