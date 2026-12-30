#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace cspot {
struct Context;

// Consumes the preroll ad a free account gets before the first track: it
// fetches the pod through AdFetch, resolves the ad's ogg through the license
// path and storage-resolve, reads it at real-time pace, fires the ad's
// measurement pixels, and publishes the EndAd event.
//
// The ad is consumed, not heard: the bytes are read and decrypted here while
// the player's output loop keeps the sink fed with silence, so the ad's clock
// runs to its end without interrupting the music that follows. Fail-open: no
// ad, a refusal, or a dead stream all return 0 and the caller proceeds.
class PrerollPlayer {
 public:
  explicit PrerollPlayer(std::shared_ptr<Context> ctx);

  // Consumes the preroll for `trackUri` within `contextUri`. `alive` lets a
  // shutdown cut the consumption short. Blocks for the ad's duration and
  // returns the consumed milliseconds (0 = no preroll).
  int64_t consume(const std::string& contextUri,
                 const std::string& trackUri,
                 const std::function<bool()>& alive);

 private:
  std::shared_ptr<Context> ctx;
  std::shared_ptr<class EventPublisher> eventPublisher;
};
}  // namespace cspot