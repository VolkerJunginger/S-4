// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <map>
#include <memory>
#include <mutex>
#include <functional>
#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

namespace s4link {
// Link 4.1.1 MainProcessor::receiveAudioBuffer dispatches to the first SDK
// source matching a channel ID. Own exactly one SDK Source per channel and
// fan out its buffers to independent production receiver queues. All locks,
// subscription changes and destruction stay off the JACK process thread.
class ReceiveHub : public std::enable_shared_from_this<ReceiveHub> {
  using Buffer = ableton::LinkAudioSource::BufferHandle;
  struct Target { std::function<void(Buffer)> callback; };
  struct Feed {
    std::mutex mutex;
    std::vector<Target*> targets;
    std::unique_ptr<ableton::LinkAudioSource> source;
  };
  std::map<std::string, std::unique_ptr<Feed>> feeds_;
  void remove(const std::string& id, Target* target) {
    auto found = feeds_.find(id); if (found == feeds_.end()) return;
    bool empty;
    {
      std::lock_guard<std::mutex> guard(found->second->mutex);
      auto& targets = found->second->targets;
      targets.erase(std::remove(targets.begin(), targets.end(), target), targets.end()); empty = targets.empty();
    }
    // Never hold Feed::mutex while the SDK waits for an in-flight callback.
    if (empty) feeds_.erase(found);
  }
public:
  class Subscription {
    friend class ReceiveHub;
    std::shared_ptr<ReceiveHub> hub_;
    std::string id_;
    std::unique_ptr<Target> target_;
  public:
    Subscription(std::shared_ptr<ReceiveHub> hub, std::string id, std::function<void(Buffer)> callback)
      : hub_(std::move(hub)), id_(std::move(id)), target_(std::make_unique<Target>(Target{std::move(callback)})) {}
    ~Subscription() { hub_->remove(id_, target_.get()); }
  };
  std::unique_ptr<Subscription> subscribe(ableton::LinkAudio& link, const ableton::LinkAudio::Channel& channel, std::function<void(Buffer)> callback) {
    std::ostringstream stream; stream << channel.id; const auto id = stream.str();
    auto subscription = std::make_unique<Subscription>(shared_from_this(), id, std::move(callback));
    auto& feed = feeds_[id]; if (!feed) feed = std::make_unique<Feed>();
    { std::lock_guard<std::mutex> guard(feed->mutex); feed->targets.push_back(subscription->target_.get()); }
    if (!feed->source) {
      auto* pointer = feed.get();
      feed->source = std::make_unique<ableton::LinkAudioSource>(link, channel.id, [pointer](Buffer buffer) {
        std::lock_guard<std::mutex> guard(pointer->mutex);
        for (auto* target : pointer->targets) target->callback(buffer);
      });
    }
    return subscription;
  }
};
}
