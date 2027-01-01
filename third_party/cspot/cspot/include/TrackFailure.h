// spot5: why a track was given up, so the app can say it, and when to stop
// skipping on instead of racing through the queue.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

namespace cspot {
struct TrackFailure {
  // KEY_OUTDATED: the PlayPlay license endpoint refused the key (403) -
  // the client's extracted token is stale for the session; the app should
  // say "check for an update", not blame the account. Appended last: the
  // app/core IPC carries the index (see core_engine.cpp).
  // RATE_LIMITED: Spotify answers 429 and the track is held, not given up;
  // with `repeated` the hold took too long and playback stopped.
  // NO_MEMORY: the system refused what the next track's entry needs. Nothing
  // was asked of the network, and playback stopped. Has no name.
  // LOGIN_REFUSED: would be DOWNLOAD, but Spotify gives no access token for
  // the saved login, so no track can load until the user signs in again.
  enum class Reason {
    KEY_REFUSED,
    UNAVAILABLE,
    DOWNLOAD,
    KEY_OUTDATED,
    RATE_LIMITED,
    NO_MEMORY,
    LOGIN_REFUSED
  };

  Reason reason = Reason::DOWNLOAD;
  std::string name;          // empty when the metadata never came
  bool repeated = false;     // the last of several failures in a row
};

// Failures in a row; a track that gives sound resets it.
struct FailStreak {
  static constexpr int LIMIT = 3;
  int count = 0;

  // Counts one. True when playback must stop: too many, or nothing follows.
  bool add(bool hasNext) { return ++count >= LIMIT || !hasNext; }
  bool repeated() const { return count >= LIMIT; }
  void reset() { count = 0; }
};

// How long the player waits for a track to load. Time held by the license
// cooldown does not count as loading, and has its own, longer limit.
struct LoadWait {
  static constexpr int64_t LIMIT_MS = 20000;
  // The player looks twice a second. A longer step means the console slept or
  // froze the process: nobody waited, and nothing could load meanwhile.
  static constexpr int64_t MAX_STEP_MS = 2000;
  enum class Verdict { WAIT, TIMED_OUT, HELD_TOO_LONG };

  int64_t holdLimitMs;
  int64_t loadingMs = 0;
  int64_t heldMs = 0;  // since the first hold, the retries in between too

  // Counts the ms since the last call; `held` is the track's state now.
  // `needed`: it is silent without this track. While the song before is still
  // heard, a hold costs nothing.
  Verdict add(int64_t ms, bool held, bool needed = true) {
    ms = std::min(ms, MAX_STEP_MS);
    if (needed && (held || heldMs > 0)) {
      heldMs += ms;
    }
    if (held) {
      loadingMs = 0;  // what follows is a fresh license and CDN lookup
      return heldMs >= holdLimitMs ? Verdict::HELD_TOO_LONG : Verdict::WAIT;
    }
    loadingMs += ms;
    return loadingMs >= LIMIT_MS ? Verdict::TIMED_OUT : Verdict::WAIT;
  }
};
}  // namespace cspot
