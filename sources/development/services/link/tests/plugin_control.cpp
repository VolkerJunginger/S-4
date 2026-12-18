// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/plugin_control.hpp"
#include "../src/receiver_latency.hpp"
#include "../src/network_policy.hpp"
#include <cassert>
#include <iostream>
struct Channel { std::string id, peerName, name; };
int main() {
  char pattern[] = "/tmp/s4-source-control-XXXXXX"; const std::string root = mkdtemp(pattern);
  // A killed writer can leave the old PID-derived temporary name behind.
  const auto atomicTarget=root+"/atomic";
  const auto abandoned=atomicTarget+".new-"+std::to_string(getpid());
  s4link::control::write(abandoned,"interrupted write");
  s4link::control::write(atomicTarget,"complete replacement");
  assert(s4link::control::read(atomicTarget)=="complete replacement");
  assert(s4link::control::read(abandoned)=="interrupted write");
  // A transient catalog publication failure must not stop tempo/audio, and
  // an unchanged channel list must retry persistence after storage recovers.
  const auto failingRoot=root+"/catalog-recovery";
  s4link::control::privateDirectory(failingRoot);
  const auto failingSaved=failingRoot+"/saved";
  s4link::control::write(failingSaved,"S4LINK1\n");
  s4link::control::Catalog recovering(failingSaved,failingRoot);
  unlink(failingSaved.c_str());mkdir(failingSaved.c_str(),0700);
  recovering.update(std::vector<Channel>{{"0x0000000000000001","Live","Main"}});
  assert(!recovering.error.empty());
  assert(s4link::control::decode(s4link::control::read(failingRoot+"/catalog-live")).size()==1);
  rmdir(failingSaved.c_str());
  recovering.update(std::vector<Channel>{{"0x0000000000000001","Live","Main"}});
  assert(recovering.error.empty());
  assert(s4link::control::decode(s4link::control::read(failingSaved)).size()==1);
  if(geteuid()!=0) {
    const auto storage=root+"/readonly-storage";
    s4link::control::privateDirectory(storage);
    const auto saved=storage+"/saved";
    s4link::control::write(saved,"S4LINK1\n");
    s4link::control::Catalog retrying(saved,failingRoot);
    chmod(storage.c_str(),0500);
    retrying.update(std::vector<Channel>{{"0x0000000000000002","Live","Two"}});
    assert(!retrying.error.empty() && s4link::control::read(saved)=="S4LINK1\n");
    chmod(storage.c_str(),0700);
    retrying.update(std::vector<Channel>{{"0x0000000000000002","Live","Two"}});
    assert(retrying.error.empty());
    assert(s4link::control::decode(s4link::control::read(saved)).size()==1);
  }
  const auto persistent = root + "/saved";
  const Channel a{"0x0000000000000001", "Live", "Main"}, b{"0x0000000000000002", "Live", "Track 2"};
  {
    s4link::control::Catalog catalog(persistent, root);
    catalog.update(std::vector<Channel>{a, b});
    auto sources = s4link::control::decode(s4link::control::read(root + "/catalog"));
    assert(sources.size() == 2 && sources[0].id == a.id && sources[1].label == "Live/Track_2");
    catalog.update(std::vector<Channel>{b});
    sources = s4link::control::decode(s4link::control::read(root + "/catalog"));
    assert(!sources[0].online && sources[1].online && sources[0].id == a.id);
    const auto live=s4link::control::decode(s4link::control::read(root+"/catalog-live"));
    assert(live.size()==1 && live[0].id==b.id && live[0].online);

  }
  s4link::control::Catalog restored(persistent, root);
  restored.update(std::vector<Channel>{b, a});
  auto sources = s4link::control::decode(s4link::control::read(root + "/catalog"));
  assert(sources[0].id == a.id && sources[1].id == b.id && sources[0].online);
  for(unsigned i=3;i<40;++i) {
    char id[19];std::snprintf(id,sizeof(id),"0x%016x",i);
    restored.update(std::vector<Channel>{{id,"OP1","Main"}});
    const auto live=s4link::control::decode(s4link::control::read(root+"/catalog-live"));
    assert(live.size()==1 && live[0].id==id); // history capacity cannot hide a new live source
  }
  const auto instance = root + "/0123456789abcdef0123456789abcdef";
  s4link::control::privateDirectory(instance);
  s4link::control::write(instance + "/alive", "123 10000000 2");
  assert(s4link::control::bridgeTracks(root, 10100000) == 2);
  assert(s4link::control::bridgeTracks(root, 10600000) == 0);
  assert(s4link::control::bridgeTracks(root, 9999999) == 0);
  s4link::control::write(instance + "/alive", "123 10000000 0");
  assert(s4link::control::bridgeTracks(root, 10100000) == 15);
  for (const auto* bad : {"123 10000000 5", "123 10000000 2 trailing", "123", "0 10000000 1"}) {
    s4link::control::write(instance + "/alive", bad);
    assert(s4link::control::bridgeTracks(root, 10100000) == 0);
  }
  s4link::control::write(instance + "/request", a.id + " 10000000 1\n");
  assert(s4link::control::requests(root, 11000000).size() == 1);
  assert(s4link::control::requests(root, 11000000)[0].latencyMs == 0); // legacy receiver inherits
  for (auto delay : {10, 15, 20, 100, 250, 500}) {
    s4link::control::write(instance + "/request", a.id + " 10000000 2 " + std::to_string(delay));
    auto requests = s4link::control::requests(root, 11000000);
    assert(requests.size() == 1 && requests[0].latencyMs == unsigned(delay));
  }
  for (const auto* delay : {"9", "501", "-1", "nan", "250 trailing"}) {
    s4link::control::write(instance + "/request", a.id + " 10000000 2 " + delay);
    assert(s4link::control::requests(root, 11000000).empty());
  }
  const unsigned choices[] = {10, 15, 20, 50, 100, 150, 200, 250, 300, 400, 500};
  for (unsigned i = 0; i < 11; ++i) assert(s4link::latencyChoice(i) == choices[i]);
  assert(!s4link::latencyChoice(-1) && s4link::latencyChoice(10) == 500 && !s4link::latencyChoice(11) && !s4link::latencyChoice(NAN));
  s4link::network::Policy policy;
  assert(!policy.update(false, 1, 0));
  assert(policy.update(true, 1, 1000000)); // USB added after Wi-Fi startup
  assert(policy.update(true, 1, 100000000));
  assert(!policy.update(false, 1, 101000000)); // cable lost, fallback
  assert(policy.update(true, 0, 102000000));
  assert(!policy.update(true, 0, 123000000)); // no USB peer, reopen fallback
  assert(!policy.update(true, 1, 140000000)); // retry grace
  assert(policy.update(true, 1, 154000000));
  assert(s4link::control::requests(root, 16000000).empty());
  assert(s4link::control::requests(root, 9999999).empty());
  s4link::control::write(instance + "/request", a.id + " 10000000 0\n");
  assert(s4link::control::requests(root, 11000000).empty());
  assert(s4link::control::decode("S4LINK1\n../../invalid 1 Main\n").empty());
  assert(s4link::control::decode("S4LINK1\n" + a.id + " 1 One\n" + a.id + " 1 Two\n").empty());
  const auto link = root + "/symlink"; symlink(persistent.c_str(), link.c_str());
  assert(s4link::control::read(link).empty());
  std::filesystem::remove_all(root);
  std::cout << "PASS: stable source indices across reorder/restart/missing peers, bounded catalog, request revisions/leases and symlink rejection\n";
}
