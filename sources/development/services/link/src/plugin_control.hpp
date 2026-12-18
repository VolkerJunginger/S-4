// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "plugin_bus.hpp"
#include <filesystem>
#include "atomic_file.hpp"
#include <sstream>
#include <vector>
#include <cctype>

namespace s4link::control {
inline constexpr const char* directory = "/tmp/esc-s4-link-control-v1";
inline constexpr size_t maxSources = 32, maxInstances = 8;
struct Source { std::string id, label; bool online = false; };
inline bool idValid(const std::string& id) {
  return id.size() == 18 && id.substr(0, 2) == "0x" &&
    std::all_of(id.begin() + 2, id.end(), [](unsigned char c) { return std::isxdigit(c); });
}
inline bool tokenValid(const std::string& token) {
  return token.size() == 32 && std::all_of(token.begin(), token.end(), [](unsigned char c) { return std::isxdigit(c); });
}
inline std::string label(const std::string& peer, const std::string& channel) {
  std::string out = peer + "/" + channel;
  for (auto& c : out) if (static_cast<unsigned char>(c) <= 32 || c == ';' || c == ',' || c == '\\' || c == '$') c = '_';
  if (out.size() > 80) out.resize(80);
  return out.empty() ? "Unnamed" : out;
}
inline void privateDirectory(const std::string& name) {
  if (mkdir(name.c_str(), 0700) && errno != EEXIST) throw std::runtime_error("Cannot create Link plugin control directory");
  struct stat st{};
  if (lstat(name.c_str(), &st) || !S_ISDIR(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 077))
    throw std::runtime_error("Unsafe Link plugin control directory");
}
inline std::string read(const std::string& name, size_t limit = 8192) {
  int fd = open(name.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0) return {};
  struct stat st{};
  if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 077) || st.st_size < 0 || uint64_t(st.st_size) > limit) { close(fd); return {}; }
  std::string result(size_t(st.st_size), '\0'); size_t pos = 0;
  while (pos < result.size()) { auto n = ::read(fd, result.data() + pos, result.size() - pos); if (n <= 0) break; pos += size_t(n); }
  close(fd); result.resize(pos); return result;
}
inline void write(const std::string& name, const std::string& value) {
  // Same-directory atomic publication with private mode, partial-write/EINTR
  // handling and unique temporary names (also safe after a crashed writer).
  writeAtomicFile(name, value);
}
inline std::vector<Source> decode(const std::string& text) {
  std::istringstream input(text); std::string version;
  if (!std::getline(input, version) || version != "S4LINK1") return {};
  std::vector<Source> result; std::string line;
  while (std::getline(input, line)) {
    std::istringstream row(line); Source source; int online = 0; std::string extra;
    if (!(row >> source.id >> online >> source.label) || row >> extra || !idValid(source.id) ||
        (online != 0 && online != 1) || source.label.size() > 80 || result.size() == maxSources ||
        std::any_of(result.begin(), result.end(), [&](const Source& s) { return s.id == source.id; })) return {};
    source.online = online; result.push_back(source);
  }
  return result;
}
inline std::string encode(const std::vector<Source>& sources) {
  std::string result = "S4LINK1\n";
  for (const auto& source : sources) result += source.id + " " + (source.online ? "1 " : "0 ") + source.label + "\n";
  return result;
}
// Persist indices without reusing disappeared IDs. A saved Source knob therefore
// cannot select an unrelated channel after discovery reordering or a restart.
class Catalog {
  std::vector<Source> sources_;
  std::string persistent_, root_;
public:
  std::string error;
  Catalog(std::string persistent, std::string root = directory) : persistent_(std::move(persistent)), root_(std::move(root)) {
    privateDirectory(root_); sources_ = decode(read(persistent_));
  }
  template<class Channels> void update(const Channels& channels) {
    error.clear();
    const auto publish = [&](const std::string& path, const std::string& text) {
      // Discovery/status storage is optional. Retry each file independently
      // from its actual bytes, even if the in-memory channel list is unchanged.
      try { if (read(path) != text) write(path, text); }
      catch (const std::exception& e) { if (error.empty()) error = e.what(); }
    };
    // A compact, nonpersistent browser for receivers with explicit Apply.
    // Legacy numeric catalogs retain their original indices for saved projects.
    std::vector<Source> live;
    for (const auto& channel : channels) {
      std::ostringstream id; id << channel.id;
      if (!idValid(id.str()) || live.size() == maxSources ||
          std::any_of(live.begin(),live.end(),[&](const Source& v){return v.id==id.str();})) continue;
      live.push_back({id.str(),label(channel.peerName,channel.name),true});
    }
    std::sort(live.begin(),live.end(),[](const Source& a,const Source& b){return a.id<b.id;});
    const auto browser=encode(live);
    publish(root_+"/catalog-live",browser);
    for (auto& source : sources_) source.online = false;
    for (const auto& channel : channels) {
      std::ostringstream id; id << channel.id; if (!idValid(id.str())) continue;
      auto found = std::find_if(sources_.begin(), sources_.end(), [&](const Source& s) { return s.id == id.str(); });
      if (found == sources_.end()) {
        if (sources_.size() == maxSources) continue;
        sources_.push_back({id.str(), label(channel.peerName, channel.name), true});
      } else { found->label = label(channel.peerName, channel.name); found->online = true; }
    }
    const auto current = encode(sources_);
    publish(persistent_, current);
    publish(root_ + "/catalog", current);
  }
};
// A Bridge owns its track even with Source Off. Missing/invalid track identity
// conservatively suppresses direct reception until the host supplies it.
inline unsigned bridgeTracks(const std::string& root, uint64_t now) {
  unsigned mask = 0;
  for (const auto& item : std::filesystem::directory_iterator(root)) {
    if (!tokenValid(item.path().filename().string())) continue;
    struct stat st{};
    if (lstat(item.path().c_str(), &st) || !S_ISDIR(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 077)) continue;
    std::istringstream input(read(item.path().string() + "/alive", 96));
    long pid = 0; uint64_t heartbeat = 0; unsigned track = 0; std::string extra;
    if (!(input >> pid >> heartbeat >> track) || input >> extra || pid <= 0 || track > 4 ||
        heartbeat > now || now - heartbeat > 500000) continue;
    mask |= track ? 1u << (track - 1) : 15u;
  }
  return mask;
}
struct Request { std::string token, id; uint64_t heartbeat = 0, revision = 0; unsigned latencyMs = 0; };
inline std::vector<Request> requests(const std::string& root, uint64_t now) {
  std::vector<Request> result;
  for (const auto& item : std::filesystem::directory_iterator(root)) {
    const auto token = item.path().filename().string();
    if (!tokenValid(token)) continue;
    struct stat st{};
    if (lstat(item.path().c_str(), &st) || !S_ISDIR(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 077)) continue;
    const auto text = read(item.path().string() + "/request", 128);
    Request request; request.token = token; std::string extra; std::istringstream input(text);
    if (!(input >> request.id >> request.heartbeat >> request.revision) || !request.revision || !idValid(request.id) ||
        request.heartbeat > now || now - request.heartbeat > 5000000) continue;
    // Three fields are the 0.2.0 plugin protocol: inherit Launcher latency.
    // New receivers send their own bounded, integer millisecond value.
    if (input >> extra) {
      if (extra.size() > 3 || !std::all_of(extra.begin(), extra.end(), [](unsigned char c) { return std::isdigit(c); })) continue;
      request.latencyMs = unsigned(std::stoul(extra));
      if (request.latencyMs < 10 || request.latencyMs > 500 || input >> extra) continue;
    }
    result.push_back(request);
  }
  std::sort(result.begin(), result.end(), [](const Request& a, const Request& b) { return a.token < b.token; });
  if (result.size() > maxInstances) result.resize(maxInstances);
  return result;
}
} // namespace s4link::control
