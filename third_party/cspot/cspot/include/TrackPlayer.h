#pragma once

#include <atomic>              // for atomic
#include <condition_variable>  // for condition_variable
#include <cstdint>             // for uint8_t, int64_t
#include <ctime>        // for size_t, time
#include <functional>   // for function
#include <memory>       // for shared_ptr, unique_ptr
#include <mutex>        // for mutex
#include <string_view>  // for string_view
#include <vector>       // for vector

#include "BellTask.h"  // for Task
#include "CDNAudioFile.h"
#include "TrackQueue.h"

namespace bell {
class WrappedSemaphore;
}  // namespace bell

#ifdef BELL_VORBIS_FLOAT
#include "vorbis/vorbisfile.h"
#else
#include "ivorbisfile.h"  // for OggVorbis_File, ov_callbacks
#endif

namespace cspot {
class TrackProvider;
class TrackQueue;
class PrerollPlayer;
struct Context;
struct TrackReference;

class TrackPlayer : bell::Task {
 public:
  // Callback types
  typedef std::function<void(std::shared_ptr<QueuedTrack>, bool)>
      TrackLoadedCallback;
  typedef std::function<size_t(uint8_t*, size_t, std::string_view)>
      DataCallback;
  // spot5: the last track of the queue is decoded (not yet heard).
  typedef std::function<void()> EOFCallback;
  // spot5: a track was given up; `halt` says playback must pause.
  typedef std::function<void(const TrackFailure&, bool halt)> FailedCallback;

  TrackPlayer(std::shared_ptr<cspot::Context> ctx,
              std::shared_ptr<cspot::TrackQueue> trackQueue,
              EOFCallback eofCallback, TrackLoadedCallback loadedCallback,
              FailedCallback failedCallback);
  ~TrackPlayer();

  void loadTrackFromRef(TrackReference& ref, size_t playbackMs,
                        bool startAutomatically);
  void setDataCallback(DataCallback callback);
  // spot5: true once everything given to the data callback was played.
  void setDrainedCallback(std::function<bool()> callback) { drained = callback; }

  // CDNTrackStream::TrackInfo getCurrentTrackInfo();
  void seekMs(size_t ms);
  void resetState(bool paused = false);

  // Vorbis codec callbacks
  size_t _vorbisRead(void* ptr, size_t size, size_t nmemb);
  size_t _vorbisClose();
  int _vorbisSeek(int64_t offset, int whence);
  long _vorbisTell();

  void stop();
  void start();

  // spot5: a fresh playback session started (loadContext / Load frame); the
  // next track's gate consumes the preroll when the account is not premium.
  void requestPreroll() { prerollPending = true; }

 private:
  std::shared_ptr<cspot::Context> ctx;
  std::shared_ptr<cspot::TrackQueue> trackQueue;
  std::shared_ptr<cspot::CDNAudioFile> currentTrackStream;

  std::unique_ptr<bell::WrappedSemaphore> playbackSemaphore;

  TrackLoadedCallback trackLoaded;
  DataCallback dataCallback = nullptr;
  std::function<bool()> drained;
  EOFCallback eofCallback;
  FailedCallback failedCallback;

  // Playback control
  std::atomic<bool> currentSongPlaying;
  std::mutex playbackMutex;
  std::mutex dataOutMutex;

  // Vorbis related
  OggVorbis_File vorbisFile;
  ov_callbacks vorbisCallbacks;
  int currentSection;

  std::vector<uint8_t> pcmBuffer = std::vector<uint8_t>(1024);

  bool autoStart = false;

  std::atomic<bool> isRunning = false;
  std::atomic<bool> pendingReset = false;
  std::atomic<bool> inFuture = false;
  // spot5: the current track is decoded; its end may still be playing
  std::atomic<bool> decodedToEnd = false;
  std::atomic<size_t> pendingSeekPositionMs = 0;
  std::atomic<bool> startPaused = false;

  // spot5: the free account's preroll - consumed before the first track's
  // audio. requestPreroll() marks a fresh playback session; the gate in
  // runTask consumes it once, and only for non-premium accounts.
  std::atomic<bool> prerollPending{false};
  std::shared_ptr<PrerollPlayer> prerollPlayer_;

  // spot5: the background preroll's cancellation token. The detached ad thread
  // captures a copy of the token - never raw `this` - so a stop or the
  // player's destruction cancels it by setting the token, with no use-after-
  // free on TrackPlayer. A fresh preroll replaces the token, cancelling the
  // previous thread. prerollCancelMutex guards the swap.
  std::shared_ptr<std::atomic<bool>> prerollCancel_;
  std::mutex prerollCancelMutex;

  // Sets the current preroll's token, aborting its thread at its next alive
  // check. stop() and ~TrackPlayer() call it after runningMutex (runTask has
  // exited); the gate calls it to cancel a predecessor when a fresh preroll
  // spawns. Navigation - resetState() - deliberately does not, so a Next or a
  // seek never cuts a running ad short.
  void cancelPreroll() {
    std::scoped_lock lock(prerollCancelMutex);
    if (prerollCancel_) {
      prerollCancel_->store(true);
    }
  }

  std::mutex runningMutex;
  std::mutex startMutex;
  std::condition_variable startCv;
  bool taskEntered = false;

  void runTask() override;
};
}  // namespace cspot
