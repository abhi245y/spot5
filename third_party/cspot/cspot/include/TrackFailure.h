// spot5: why a track was given up, so the app can say it, and when to stop
// skipping on instead of racing through the queue.
#pragma once

#include <string>

namespace cspot {
struct TrackFailure {
  // KEY_OUTDATED: the PlayPlay license endpoint refused the key (403) -
  // the client's extracted token is stale for the session; the app should
  // say "check for an update", not blame the account. Appended last: the
  // app/core IPC carries the index (see core_engine.cpp).
  enum class Reason { KEY_REFUSED, UNAVAILABLE, DOWNLOAD, KEY_OUTDATED };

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
}  // namespace cspot
