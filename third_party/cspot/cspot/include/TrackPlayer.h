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

#include "dr_flac.h"  // spot5: FLAC decoder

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

  // spot5: FLAC codec callbacks
  size_t _flacRead(void* ptr, size_t bytes);
  drflac_bool32 _flacSeek(int offset, drflac_seek_origin origin);
  drflac_bool32 _flacTell(drflac_int64* cursor);

  void stop();
  void start();

  // spot5: a fresh playback session started (loadContext / Load frame); the
  // next track's gate consumes the preroll when the account is not premium.
  // Monotonic generation counter so a concurrent requestPreroll() cannot be
  // lost when runTask advances its handled generation.
  void requestPreroll() {
    prerollRequestedGen_.fetch_add(1, std::memory_order_acq_rel);
  }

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

  // spot5: the free account's preroll - consumed beside the first track.
  // requestPreroll() increments prerollRequestedGen_; the gate in runTask
  // advances prerollHandledGen_ only when the request is consumed.
  std::atomic<uint64_t> prerollRequestedGen_{0};
  uint64_t prerollHandledGen_{0};
  std::shared_ptr<PrerollPlayer> prerollPlayer_;

  // spot5: serialized single-worker preroll runner. The worker captures a
  // shared_ptr to the runner (never raw `this`), coalesces rapid playlist
  // loads onto at most one background thread with BELL_TASK_MIN_STACK, and
  // tags cancellations with Replaced vs Teardown.
  struct PrerollRunner;
  std::shared_ptr<PrerollRunner> prerollRunner_;

  // Cancels any active or queued preroll with Teardown. stop() and
  // ~TrackPlayer() call it after runningMutex (runTask has exited).
  // Navigation - resetState() - deliberately does not, so Next or seek never
  // cuts a running ad short.
  void cancelPrerollTeardown();

  std::mutex runningMutex;
  std::mutex startMutex;
  std::condition_variable startCv;
  bool taskEntered = false;

  void runTask() override;
};
}  // namespace cspot
