#pragma once

#include <atomic>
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
// The ad is consumed, not heard: its bytes are read and decrypted here and
// dropped, so no ad audio reaches the sink and the ad's clock runs to its end
// without interrupting the music that follows. Fail-open: no ad, a refusal, or
// a dead stream all return 0 and the caller proceeds.
class PrerollPlayer {
 public:
  // Why an in-flight preroll was cancelled. Replaced (a fresh preroll took
  // over) publishes a partial skipped EndAd record; Teardown (stop/logout/
  // destruction) publishes nothing because the player is going away.
  enum class CancelReason : uint8_t { None = 0, Replaced, Teardown };

  // Shared cancellation token passed to the background preroll thread.
  // reason is always written before cancelled with release ordering so any
  // thread observing cancelled (acquire) is guaranteed to observe the reason.
  struct CancelToken {
    std::atomic<bool> cancelled{false};
    std::atomic<CancelReason> reason{CancelReason::None};

    void cancel(CancelReason why) {
      if (why == CancelReason::None) {
        return;
      }
      CancelReason current = reason.load(std::memory_order_acquire);
      while (static_cast<uint8_t>(why) > static_cast<uint8_t>(current) &&
             !reason.compare_exchange_weak(current, why,
                                           std::memory_order_release,
                                           std::memory_order_acquire)) {
      }
      cancelled.store(true, std::memory_order_release);
    }

    bool isCancelled() const {
      return cancelled.load(std::memory_order_acquire);
    }

    CancelReason cancelReason() const {
      return reason.load(std::memory_order_acquire);
    }
  };

  explicit PrerollPlayer(std::shared_ptr<Context> ctx);

  // Consumes the preroll for `trackUri` within `contextUri`. `alive` lets a
  // replacement or shutdown cut the consumption short; `cancelReason` (optional,
  // defaults to None) distinguishes replacement from teardown at EndAd time;
  // `completedOut` (optional) reports whether the full stream and duration
  // completed. Blocks for the ad's duration and returns the consumed
  // milliseconds (0 = no preroll).
  int64_t consume(const std::string& contextUri,
                  const std::string& trackUri,
                  const std::function<bool()>& alive,
                  const std::function<CancelReason()>& cancelReason = {},
                  bool* completedOut = nullptr);

 private:
  std::shared_ptr<Context> ctx;
  std::shared_ptr<class EventPublisher> eventPublisher;
};
}  // namespace cspot
