// SPDX-License-Identifier: GPL-2.0-or-later
#include "Ui.h"
#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <map>
#include <sstream>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#ifdef __linux__
#include <linux/input.h>
#endif

using namespace s4;
using namespace s4::theme;
extern char** environ;
namespace {
volatile sig_atomic_t terminated = 0;
int64_t millis() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
struct Row { std::string key, title, description; };
const std::vector<std::vector<Row>> pages = {
  {{"sync", "LINK Tempo Sync", "Synchronise tempo with Link. LINK Audio works independently. Keep S-4 MIDI Clock In ON."},
   {"network_mode", "Link network", "USB + Wi-Fi connects OP-1 or Move by USB and Ableton by Wi-Fi at the same time."},
   {"usb_role", "USB port", "Host for OP-1 or Move; Computer for Mac. Role changes take effect after restart."},
   {"usb_status", "USB connection", "Connection status of the USB host. USB role changes require a restart."},
   {"usb_restart", "Restart S-4", "Save your project before restarting to apply the USB role."}},
  {{"tempo_source", "Tempo source", "Link: follow session. S-4: publish project tempo. Keep S-4 MIDI Clock In ON for Start/Stop."},
   {"follow", "Start / stop", "Two-way transport without Receiver. S-4 Clock In, Clock Out and Start/Stop must be ON."},
   {"quantum", "Start grid (beats)", "Incoming Link starts wait for this shared beat boundary."},
   {"offset", "Clock offset (ms)", "Positive delays MIDI; negative advances it. Calibrate using recorded onsets."}},
  {{"audio", "LINK Audio", "Share Link Audio over USB or Wi-Fi, independently of tempo sync."},
   {"latency", "Latency (ms)", "Global receive buffer for all tracks and Bridge instances. Default 100 ms."},
   {"send", "Send audio", "Send Main or selected tracks over Link Audio."},
   {"receive_track1", "Receive Track 1", "Bridge or Link Audio source. A Bridge on this track takes priority."},
   {"receive_track2", "Receive Track 2", "Bridge or Link Audio source. Missing selections remain saved."},
   {"receive_track3", "Receive Track 3", "Bridge or Link Audio source. Missing selections remain saved."},
   {"receive_track4", "Receive Track 4", "Bridge or Link Audio source. Missing selections remain saved."}}
};
const char* pageNames[] = {"CONNECTION", "SYNC", "AUDIO"};
// Subprocesses use argument vectors, never shell commands or interpolated names.
// The UI keeps servicing the panel while the controller saves/applies settings.
struct Child {
  pid_t pid = -1; int fd = -1; bool view = false; std::string output;
  bool start(const std::vector<std::string>& args, bool isView) {
    if (pid > 0) return false;
    int pipefd[2]; if (pipe(pipefd)) return false;
    std::vector<char*> argv;
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, pipefd[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, pipefd[1], STDERR_FILENO);
    posix_spawn_file_actions_addclose(&actions, pipefd[0]);
    posix_spawn_file_actions_addclose(&actions, pipefd[1]);
    const auto error = posix_spawn(&pid, argv[0], &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error) { close(pipefd[0]); close(pipefd[1]); pid = -1; return false; }
    close(pipefd[1]); fd = pipefd[0];
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    output.clear(); view = isView; return true;
  }
  void drain() {
    char buffer[2048]; ssize_t n;
    while ((n = read(fd, buffer, sizeof(buffer))) > 0) {
      if (output.size() + size_t(n) > 65536) { kill(pid, SIGKILL); break; }
      output.append(buffer, size_t(n));
    }
  }
  bool poll(int& result) {
    if (pid <= 0) return false;
    drain(); int status{};
    if (waitpid(pid, &status, WNOHANG) != pid) return false;
    drain(); close(fd); fd = -1; pid = -1;
    result = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    return true;
  }
  ~Child() { if (pid > 0) { kill(pid, SIGKILL); waitpid(pid, nullptr, 0); } if (fd >= 0) close(fd); }
};

class App {
  Screen screen_;
  Child child_;
  int page_ = 0, selected_ = 0, option_ = 0;
  bool editing_ = false, quit_ = false, dirty_ = true, keyboardMod_ = false;
  int64_t refreshAt_ = 0, toastUntil_ = 0;
  std::string state_ = "off", peers_ = "0", bpm_ = "—", message_, network_ = "AUTO";
  std::map<std::string, std::pair<std::string,std::string>> fields_;
  std::map<std::string, std::vector<std::pair<std::string,std::string>>> choices_;
  std::vector<std::pair<std::string,std::string>> editingChoices_;
  std::string controller() const {
    const char* dir = getenv("APP_DIR"); return std::string(dir && *dir ? dir : ".") + "/link-ctl";
  }
  std::vector<Row> rows() const {
    auto result=pages[page_];
    const auto pending=fields_.find("usb_restart_needed");
    if(page_==0 && (pending==fields_.end() || pending->second.first!="on"))
      result.erase(std::remove_if(result.begin(),result.end(),[](const auto& r){return r.key=="usb_restart";}),result.end());
    const auto audio=fields_.find("audio");
    if(page_==2 && (audio==fields_.end() || audio->second.first!="on")) result.resize(1);
    return result;
  }
  Row row() const { return rows()[selected_]; }
  void message(const std::string& value) { message_ = value; toastUntil_ = millis() + 4000; dirty_ = true; }
  void parse(const std::string& value) {
    std::istringstream input(value); std::string line;
    fields_.clear(); choices_.clear();
    while (std::getline(input, line)) {
      std::istringstream record(line); std::string kind, key, raw, label;
      if (!std::getline(record, kind, '\t') || !std::getline(record, key, '\t') || !std::getline(record, raw, '\t')) continue;
      std::getline(record, label);
      if (kind == "field") fields_[key] = {raw, label};
      else if (kind == "choice") choices_[key].push_back({raw, label});
      else if (kind == "status" && key == "state") state_ = raw;
      else if (kind == "status" && key == "peers") { peers_ = raw; bpm_ = label; }
      else if (kind == "status" && key == "network") network_ = raw == "usb" ? "USB" : "AUTO";
    }
    selected_=std::clamp(selected_,0,int(rows().size())-1);
    dirty_ = true;
  }
  void activate() {
    if (child_.pid > 0) return;
    if (!editing_) {
      editingChoices_ = choices_[row().key];
      if (editingChoices_.empty()) return;
      option_ = 0;
      const auto current = fields_[row().key].first;
      for (size_t i = 0; i < editingChoices_.size(); ++i) if (editingChoices_[i].first == current) option_ = int(i);
      if (std::none_of(editingChoices_.begin(), editingChoices_.end(), [&](const auto& option) { return option.first == current; })) {
        editingChoices_.push_back(fields_[row().key]); option_ = int(editingChoices_.size()) - 1;
      }
      editing_ = true;
    } else {
      const auto value = editingChoices_[option_].first;
      if (child_.start({"/usr/bin/python3", controller(), "set", row().key, value}, false)) editing_ = false;
      else message("Could not start Link control");
    }
    dirty_ = true;
  }
  void move(int delta) {
    if (editing_) option_ = std::clamp(option_ + delta, 0, int(editingChoices_.size()) - 1);
    else selected_ = std::clamp(selected_ + delta, 0, int(rows().size()) - 1);
    dirty_ = true;
  }
  bool mod() const { return screen_.panel.held(Button::Mod) || keyboardMod_; }
  Labels labels() const {
    if (mod() && !editing_) return {"Prev page", "Next page", "", ""};
    if(editing_)return {"Previous","Next","Done","Cancel"};
    const auto choices=choices_.find(row().key);
    return {"Up","Down",choices!=choices_.end() && !choices->second.empty()?"Change":"","Exit"};
  }
  void button(Button button) {
    if (mod() && !editing_) {
      if (button == Button::Triangle || button == Button::Square) {
        page_ = (page_ + (button == Button::Triangle ? int(pages.size())-1 : 1)) % int(pages.size()); selected_ = 0;
      }
    } else if (button == Button::Triangle) move(-1);
    else if (button == Button::Square) move(1);
    else if (button == Button::Hexagon) activate();
    else if (button == Button::Circle) {
      if (editing_) editing_ = false;
      else if (child_.pid > 0 && !child_.view) message("Finish the open question before leaving");
      else quit_ = true;
    }
    dirty_ = true;
  }
  void input(const InputEvent& e) {
    if (e.is(InputEvent::Turn, Knob::Select)) move(e.delta);
    else if (e.is(InputEvent::KnobDown, Knob::Select)) activate();
    else if (e.type == InputEvent::ButtonDown) button(Button(e.id));
  }
  void key(const KeyEvent& k) {
#ifdef __linux__
    keyboardMod_ = k.shift;
    if (k.code >= KEY_F1 && k.code <= KEY_F4) button(Button(uint8_t(Button::Triangle) + k.code - KEY_F1));
    else if (k.code == KEY_UP) button(Button::Triangle);
    else if (k.code == KEY_DOWN) button(Button::Square);
    else if (k.code == KEY_ENTER || k.code == KEY_KPENTER) button(Button::Hexagon);
    else if (k.code == KEY_ESC) button(Button::Circle);
    keyboardMod_ = false;
#else
    (void)k;
#endif
  }
  void draw(bool present = true) {
    auto& c = screen_.canvas; auto& f = screen_.font;
    c.clear(kBg);
    const bool toast = millis() < toastUntil_;
    const auto right = toast ? f.fit(message_, kSmallPx, 500) : state_ + "  " + network_ + "  " + peers_ + " peers  " + bpm_ + " bpm";
    drawHeader(c, f, "Link", right, toast ? kAmber : state_ == "running" ? kGreen : state_ == "error" ? kRed : kDim);
    c.text(f, 16, kHeaderH + 34, std::string(pageNames[page_]) + "   " + std::to_string(page_ + 1) + " / " + std::to_string(pages.size()), kSmallPx, kDim);
    const auto visible=rows();
    for (size_t i = 0; i < visible.size(); ++i) {
      const auto& r = visible[i]; const int pitch=visible.size()>6?58:70;
      const int y = kHeaderH + 50 + int(i) * pitch;
      bool selected = int(i) == selected_;
      if (selected) c.fillRounded(0, y, Canvas::kW, pitch-8, 4, kHiBg);
      auto fg = selected ? kHiFg : kFg;
      const auto value = selected && editing_ ? "< " + editingChoices_[option_].second + " >" : fields_[r.key].second;
      c.text(f, 16, y + 40, r.title, kItemPx - 2, fg, 410);
      const auto fitted = f.fit(value, kSmallPx + 2, 450);
      c.text(f, Canvas::kW - 16 - f.width(fitted, kSmallPx + 2), y + 40, fitted, kSmallPx + 2, fg);
    }
    c.text(f, 8, kFooterY - 18, f.fit(row().description, kSmallPx - 2, Canvas::kW - 16), kSmallPx - 2, kDim);
    drawFooter(c, f, labels());
    if (present) { screen_.footerLeds(labels(), mod()); screen_.present(); }
  }
public:
  int preview(const std::string& path, const std::string& font, int page, const std::string& fixture) {
    std::string error;
    if (!screen_.font.load(font, &error) || page < 0 || size_t(page) >= pages.size()) { fprintf(stderr, "%s\n", error.c_str()); return 1; }
    std::ifstream input(fixture); std::ostringstream data; data << input.rdbuf();
    parse(data.str()); page_ = page; draw(false);
    std::ofstream output(path, std::ios::binary);
    output << "P6\n" << Canvas::kW << ' ' << Canvas::kH << "\n255\n";
    const auto pixels = screen_.canvas.pixels();
    for (int i = 0; i < Canvas::kW * Canvas::kH; ++i) {
      const auto pixel = pixels[i]; const char rgbBytes[] = {char(pixel >> 16), char(pixel >> 8), char(pixel)};
      output.write(rgbBytes, 3);
    }
    return output ? 0 : 1;
  }
  int run() {
    std::string error;
    if (!screen_.open(&error)) { fprintf(stderr, "link-ui: %s\n", error.c_str()); return 1; }
    bool previousMod = false;
    while (!quit_ && !terminated) {
      InputEvent e; while (screen_.panel.poll(e)) input(e);
      std::vector<KeyEvent> keys; screen_.keyboard.poll(keys); for (const auto& k : keys) key(k);
      int result;
      if (child_.poll(result)) {
        if (result) message(child_.output);
        else if (child_.view) parse(child_.output);
        else { message(child_.output); refreshAt_ = 0; }
      }
      if (!editing_ && child_.pid <= 0 && millis() >= refreshAt_) {
        child_.start({"/usr/bin/python3", controller(), "view"}, true); refreshAt_ = millis() + 1000;
      }
      if (mod() != previousMod) { previousMod = mod(); dirty_ = true; }
      if (toastUntil_ && millis() >= toastUntil_) { toastUntil_ = 0; dirty_ = true; }
      if (dirty_) { dirty_ = false; draw(); }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    screen_.close(); return 0;
  }
};
} // namespace
int main(int argc, char** argv) {
  if (argc == 2 && std::string(argv[1]) == "--preflight") { puts("Link UI loader preflight PASS (no display opened)"); return 0; }
  if (argc == 6 && std::string(argv[1]) == "--preview") return App().preview(argv[2], argv[3], std::atoi(argv[4]), argv[5]);
  std::signal(SIGTERM, [](int) { terminated = 1; }); std::signal(SIGINT, [](int) { terminated = 1; }); return App().run();
}
