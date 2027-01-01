#include "TrackPlayer.h"

#include <algorithm>  // for max
#include <chrono>     // for steady_clock
#include <exception>  // for exception
#include <mutex>      // for mutex, scoped_lock, unique_lock
#include <new>        // for nothrow
#include <string>     // for string
#ifdef _WIN32
#include <thread>     // for the background ad thread on Windows
#else
#include <pthread.h>  // for pthread_create with BELL_TASK_MIN_STACK
#endif
#include <type_traits>  // for remove_extent_t
#include <utility>      // for move
#include <vector>       // for vector, vector<>::value_type

#include "AccessKeyFetcher.h"  // for AccessKeyFetcher::loginRefused
#include "BellLogger.h"        // for AbstractLogger
#include "BellUtils.h"         // for BELL_SLEEP_MS
#include "CSpotContext.h"       // for Context::session (the account type)
#include "Logger.h"            // for CSPOT_LOG
#include "Packet.h"            // for cspot
#include "PrerollPlayer.h"     // for the preroll gate
#include "TrackQueue.h"        // for CDNTrackStream, CDNTrackStream::TrackInfo
#include "WrappedSemaphore.h"  // for WrappedSemaphore

#ifdef BELL_VORBIS_FLOAT
#define VORBIS_SEEK(file, position) \
  (ov_time_seek(file, (double)position / 1000))
#define VORBIS_READ(file, buffer, bufferSize, section) \
  (ov_read(file, buffer, bufferSize, 0, 2, 1, section))
#else
#define VORBIS_SEEK(file, position) (ov_time_seek(file, position))
#define VORBIS_READ(file, buffer, bufferSize, section) \
  (ov_read(file, buffer, bufferSize, section))
#endif

namespace cspot {
struct Context;
struct TrackReference;
}  // namespace cspot

using namespace cspot;

// spot5: a wait that is over brings one more request, and its 429 the next
// wait. That is still the same limit, not one that ended and came back.
static constexpr auto LIMITED_RETRY = std::chrono::seconds(3);

static size_t vorbisReadCb(void* ptr, size_t size, size_t nmemb,
                           TrackPlayer* self) {
  return self->_vorbisRead(ptr, size, nmemb);
}

static int vorbisCloseCb(TrackPlayer* self) {
  return self->_vorbisClose();
}

static int vorbisSeekCb(TrackPlayer* self, int64_t offset, int whence) {

  return self->_vorbisSeek(offset, whence);
}

static long vorbisTellCb(TrackPlayer* self) {
  return self->_vorbisTell();
}

static drflac_uint64 flacMsToFrame(uint64_t ms) {
  return (ms * 44100ULL) / 1000ULL;
}

// spot5: a seek target past the last frame fails forever; the known stream
// length clamps it (a 0 total means unknown - keep the target).
static drflac_uint64 flacClampTarget(const drflac *flac, drflac_uint64 target) {
  if (flac->totalPCMFrameCount > 0 && target > flac->totalPCMFrameCount)
    return flac->totalPCMFrameCount;
  return target;
}

static size_t flacReadCb(void* pUserData, void* pBufferOut,
                         size_t bytesToRead) {
  return static_cast<TrackPlayer*>(pUserData)->_flacRead(pBufferOut,
                                                         bytesToRead);
}

static drflac_bool32 flacSeekCb(void* pUserData, int offset,
                                drflac_seek_origin origin) {
  return static_cast<TrackPlayer*>(pUserData)->_flacSeek(offset, origin);
}

static drflac_bool32 flacTellCb(void* pUserData, drflac_int64* pCursor) {
  return static_cast<TrackPlayer*>(pUserData)->_flacTell(pCursor);
}

struct TrackPlayer::PrerollRunner {
  std::mutex mu;
  bool running = false;
  bool hasPending = false;
  std::shared_ptr<PrerollPlayer> pendingPreroll;
  std::string pendingContext;
  std::string pendingTrack;
  std::shared_ptr<PrerollPlayer::CancelToken> activeToken;

  static void runWorker(std::shared_ptr<PrerollRunner> self) {
    while (true) {
      std::shared_ptr<PrerollPlayer> preroll;
      std::string contextUri;
      std::string trackUri;
      std::shared_ptr<PrerollPlayer::CancelToken> token;
      {
        std::scoped_lock lock(self->mu);
        if (!self->hasPending) {
          self->activeToken.reset();
          self->running = false;
          return;
        }
        preroll = std::move(self->pendingPreroll);
        contextUri = std::move(self->pendingContext);
        trackUri = std::move(self->pendingTrack);
        self->hasPending = false;
        token = std::make_shared<PrerollPlayer::CancelToken>();
        self->activeToken = token;
      }
      if (preroll) {
        preroll->consume(
            contextUri, trackUri, [token]() { return !token->isCancelled(); },
            [token]() { return token->cancelReason(); });
      }
      {
        std::scoped_lock lock(self->mu);
        if (self->activeToken == token) {
          self->activeToken.reset();
        }
      }
    }
  }

#ifndef _WIN32
  static void* pthreadEntry(void* arg) {
    std::unique_ptr<std::shared_ptr<PrerollRunner>> holder(
        static_cast<std::shared_ptr<PrerollRunner>*>(arg));
    runWorker(std::move(*holder));
    return nullptr;
  }
#endif

  static bool submit(const std::shared_ptr<PrerollRunner>& self,
                     std::shared_ptr<PrerollPlayer> preroll,
                     std::string contextUri, std::string trackUri) {
    bool shouldSpawn = false;
    {
      std::scoped_lock lock(self->mu);
      // Cancel any running predecessor with Replaced so it files a truthful
      // partial skipped EndAd, then coalesce this latest request for the
      // single worker thread.
      if (self->activeToken) {
        self->activeToken->cancel(PrerollPlayer::CancelReason::Replaced);
      }
      self->pendingPreroll = std::move(preroll);
      self->pendingContext = std::move(contextUri);
      self->pendingTrack = std::move(trackUri);
      self->hasPending = true;
      if (!self->running) {
        self->running = true;
        shouldSpawn = true;
      }
    }
    if (!shouldSpawn) {
      return true;
    }

#ifdef _WIN32
    try {
      std::thread([self]() { runWorker(self); }).detach();
      return true;
    } catch (const std::exception& e) {
      CSPOT_LOG(error, "preroll: failed to start worker thread (%s)", e.what());
    }
#else
    auto* arg = new (std::nothrow) std::shared_ptr<PrerollRunner>(self);
    if (arg) {
      pthread_attr_t attr;
      const int initRet = pthread_attr_init(&attr);
      if (initRet != 0) {
        delete arg;
        CSPOT_LOG(error, "preroll: pthread_attr_init failed (%d)", initRet);
      } else {
        int stackRet = 0;
#ifdef BELL_TASK_MIN_STACK
        constexpr size_t kMinStack =
            BELL_TASK_MIN_STACK > 64 * 1024 ? BELL_TASK_MIN_STACK : 64 * 1024;
        stackRet = pthread_attr_setstacksize(&attr, kMinStack);
#endif
        if (stackRet != 0) {
          pthread_attr_destroy(&attr);
          delete arg;
          CSPOT_LOG(error, "preroll: pthread_attr_setstacksize failed (%d)",
                    stackRet);
        } else {
          pthread_t thread{};
          const int ret = pthread_create(&thread, &attr, &pthreadEntry, arg);
          pthread_attr_destroy(&attr);
          if (ret == 0) {
            const int detRet = pthread_detach(thread);
            if (detRet != 0) {
              CSPOT_LOG(error, "preroll: pthread_detach failed (%d)", detRet);
            }
            return true;
          }
          delete arg;
          CSPOT_LOG(error, "preroll: pthread_create failed (%d)", ret);
        }
      }
    }
#endif
    {
      std::scoped_lock lock(self->mu);
      self->running = false;
      self->hasPending = false;
      self->pendingPreroll.reset();
      self->pendingContext.clear();
      self->pendingTrack.clear();
    }
    return false;
  }

  void cancelTeardown() {
    std::scoped_lock lock(mu);
    hasPending = false;
    pendingPreroll.reset();
    pendingContext.clear();
    pendingTrack.clear();
    if (activeToken) {
      activeToken->cancel(PrerollPlayer::CancelReason::Teardown);
    }
  }
};

TrackPlayer::TrackPlayer(std::shared_ptr<cspot::Context> ctx,
                         std::shared_ptr<cspot::TrackQueue> trackQueue,
                         EOFCallback eof, TrackLoadedCallback trackLoaded,
                         FailedCallback failed)
    : bell::Task("cspot_player", 48 * 1024, 5, 1) {
  this->ctx = ctx;
  this->eofCallback = eof;
  this->trackLoaded = trackLoaded;
  this->failedCallback = failed;
  this->trackQueue = trackQueue;
  this->playbackSemaphore = std::make_unique<bell::WrappedSemaphore>(5);
  this->prerollPlayer_ = std::make_shared<PrerollPlayer>(ctx);
  this->prerollRunner_ = std::make_shared<PrerollRunner>();

  // Initialize vorbis callbacks
  vorbisFile = {};
  vorbisCallbacks = {
      (decltype(ov_callbacks::read_func))&vorbisReadCb,
      (decltype(ov_callbacks::seek_func))&vorbisSeekCb,
      (decltype(ov_callbacks::close_func))&vorbisCloseCb,
      (decltype(ov_callbacks::tell_func))&vorbisTellCb,
  };
}

TrackPlayer::~TrackPlayer() {
  isRunning = false;
  resetState();
  std::scoped_lock lock(runningMutex);
  // spot5: runTask has exited (runningMutex is free), so this cancels any
  // still-running background preroll with Teardown - it aborts at its next
  // alive check and emits no EndAd after teardown.
  cancelPrerollTeardown();
}

void TrackPlayer::cancelPrerollTeardown() {
  if (prerollRunner_) {
    prerollRunner_->cancelTeardown();
  }
}

void TrackPlayer::start() {
  std::unique_lock startLock(startMutex);
  if (!isRunning) {
    isRunning = true;
    taskEntered = false;
    if (startTask()) {
      startCv.wait(startLock, [this]() { return taskEntered; });
    } else {
      isRunning = false;
    }
  }
}

void TrackPlayer::stop() {
  isRunning = false;
  resetState();
  std::scoped_lock lock(runningMutex);
  // spot5: after runningMutex, so runTask (and any preroll it submitted) has
  // exited - this cancels that work with Teardown, not a future session's.
  cancelPrerollTeardown();
}

void TrackPlayer::resetState(bool paused) {
  // Mark for reset
  this->pendingReset = true;
  this->currentSongPlaying = false;
  this->startPaused = paused;
  // NOTE: no cancelPreroll() here on purpose. resetState() is also how
  // Next/Prev/Seek/loadContext reset the player, and cancelling here would
  // kill the background preroll on every one of them - including the preroll
  // loadContext had just requested, and a "skippable":false ad on a mere
  // Next. Teardown (stop/~TrackPlayer) and a new preroll's spawn cancel it.

  std::scoped_lock lock(dataOutMutex);
  // spot5: a seek not done yet was meant for what played until now - under
  // the same lock the FLAC seek restore checks and CASes by, so a Next
  // landing mid-restore cannot be undone by it (and vice versa).
  this->pendingSeekPositionMs = 0;

  CSPOT_LOG(info, "Resetting state");
}

void TrackPlayer::seekMs(size_t ms) {
  CSPOT_LOG(info, "Seeking...");
  // spot5: 0 means no seek is waiting
  const size_t position = std::max<size_t>(ms, 1);
  bool reset;
  {
    std::scoped_lock lock(dataOutMutex);  // see commitEnd()
    reset = inFuture || decodedToEnd;
    if (!reset) {
      this->pendingSeekPositionMs = position;
    }
  }
  if (reset) {
    // We're in the middle of the next track, so we need to reset the player in order to seek
    resetState(startPaused);
    this->pendingSeekPositionMs = position;
  }
  trackQueue->seekHalted(ms);  // after the above, see HELD_TOO_LONG
}

bool TrackPlayer::commitEnd() {
  std::scoped_lock lock(dataOutMutex);
  if (pendingSeekPositionMs > 0) {
    return false;
  }
  CSPOT_LOG(info, "EOF");
  decodedToEnd = true;
  return true;
}

void TrackPlayer::runTask() {
  std::scoped_lock lock(runningMutex);
  {
    std::scoped_lock startLock(startMutex);
    taskEntered = true;
  }
  startCv.notify_all();
  if (!isRunning) {
    return;
  }

  std::shared_ptr<QueuedTrack> track, newTrack = nullptr;

  int trackOffset = 0;
  bool eof = false;
  bool endOfQueueReached = false;

  // spot5: since the last reset. halted: too many failures, wait for the user.
  FailStreak streak;
  std::shared_ptr<QueuedTrack> firstFailed;
  bool halted = false, announced = false;
  // spot5: see setHeldCallback() and setLimitedCallback()
  bool heldTold = false, limitedTold = false;
  auto tell = [](bool& told, bool now, const auto& callback) {
    if (told != now) {
      told = now;
      if (callback) {
        callback(now);
      }
    }
  };
  auto tellHeld = [&](bool on) { tell(heldTold, on, heldCallback); };
  auto tellLimited = [&](bool on) { tell(limitedTold, on, limitedCallback); };
  // spot5: the song before may still be heard, for as long as the user pauses
  // it. False when something else came up meanwhile.
  auto waitDrained = [&]() {
    while (drained && !drained() && isRunning && !pendingReset) {
      BELL_SLEEP_MS(50);
    }
    return isRunning && !pendingReset;
  };

  auto giveUp = [&](TrackFailure::Reason reason) {
    if (reason == TrackFailure::Reason::DOWNLOAD && ctx->accessKeys &&
        ctx->accessKeys->loginRefused()) {
      reason = TrackFailure::Reason::LOGIN_REFUSED;
    }
    track->abandonned = true;
    tellHeld(false);
    if (!firstFailed) {
      firstFailed = track;
    }
    // A seek meant for it is not for the next one.
    pendingSeekPositionMs = 0;
    const bool stop = streak.add(trackQueue->preloadAfter(track));
    if (stop && !waitDrained()) {
      return;
    }
    const TrackFailure failure{reason, trackQueue->nameOf(track),
                               streak.repeated()};
    if (stop) {
      halted = failedCallback(
          failure, [&]() { return trackQueue->halt(firstFailed); });
    } else {
      failedCallback(failure, nullptr);
    }
  };

  while (isRunning) {
    // Ensure we even have any tracks to play
    if (!this->trackQueue->hasTracks() ||
        (!pendingReset && endOfQueueReached && trackQueue->isFinished())) {
      this->trackQueue->playableSemaphore->twait(300);
      continue;
    }

    if (halted && !pendingReset) {
      this->trackQueue->playableSemaphore->twait(300);
      continue;
    }

    // Last track was interrupted, reset to default
    if (pendingReset) {
      if (halted) {
        trackQueue->halt(nullptr);
      }
      halted = false;
      announced = false;
      tellHeld(false);
      streak.reset();
      firstFailed = nullptr;
      track = nullptr;
      pendingReset = false;
      inFuture = false;
    }

    endOfQueueReached = false;

    // Wait 800ms. If next reset is requested in meantime, restart the queue.
    // Gets rid of excess actions during rapid queueing
    BELL_SLEEP_MS(50);

    if (pendingReset) {
      continue;
    }

    std::optional<unsigned> noRoom;
    newTrack = trackQueue->consumeTrack(track, trackOffset, &noRoom);

    if (noRoom && (!drained || drained())) {
      // spot5: a song is next, and there is no sound left to wait behind. Stop
      // as for any song that cannot be loaded; Play tries again.
      CSPOT_LOG(error, "No room for the next track, pausing");
      tellHeld(false);
      halted = failedCallback(
          {TrackFailure::Reason::NO_MEMORY, "", false},
          [&]() { return trackQueue->haltAfter(track, *noRoom); });
      continue;
    }

    if (newTrack == nullptr) {
      if (trackOffset == -1) {
        // Reset required
        track = nullptr;
      }

      BELL_SLEEP_MS(100);
      continue;
    }

    track = newTrack;

    inFuture = trackOffset > 0;
    decodedToEnd = false;

    if (track->state != QueuedTrack::State::READY) {
      // spot5: wait for a verdict (a slow network tries several addresses)
      LoadWait wait{ctx->licenseCooldown->holdLimitMs};
      auto verdict = LoadWait::Verdict::WAIT;
      auto countedTo = std::chrono::steady_clock::now();
      // While the song before is still heard, a held one is only loaded ahead.
      bool needed = false;
      // The last time Spotify's wait was seen running.
      auto limitedAt = countedTo;
      while (verdict == LoadWait::Verdict::WAIT && isRunning && !pendingReset &&
             track->state != QueuedTrack::State::READY &&
             track->state != QueuedTrack::State::FAILED) {
        const bool held = track->state == QueuedTrack::State::RATE_LIMITED;
        if (held && !needed) {
          needed = !announced || !drained || drained();
          track->wanted = needed;
        }
        // Once the cooldown is over, what it waits for is only the network.
        const bool limited =
            held && needed && ctx->licenseCooldown->remainingMs() > 0;
        if (limited) {
          limitedAt = countedTo;
          tellHeld(true);
        }
        if (startPaused || countedTo - limitedAt > LIMITED_RETRY) {
          tellLimited(false);  // paused: it will not go on by itself
        } else if (limited) {
          tellLimited(true);
        }
        track->loadedSemaphore->twait(500);
        const auto now = std::chrono::steady_clock::now();
        verdict = wait.add(
            std::chrono::duration_cast<std::chrono::milliseconds>(now -
                                                                  countedTo)
                .count(),
            // Parked though the cooldown is over: no token, or no answer.
            // That is a slow network, and gets no longer than one.
            track->state == QueuedTrack::State::RATE_LIMITED &&
                (!needed || ctx->licenseCooldown->remainingMs() > 0),
            needed);
        countedTo = now;
      }
      track->wanted = false;
      tellLimited(false);  // got it, gave up, or something else came up
      if (pendingReset || !isRunning) {
        continue;
      }

      if (verdict == LoadWait::Verdict::HELD_TOO_LONG &&
          track->state != QueuedTrack::State::READY) {
        // spot5: stop here, and Play tries this song again. It did not fail:
        // no skip, and nothing for the streak.
        CSPOT_LOG(error, "Still rate limited after %lld ms, pausing",
                  static_cast<long long>(wait.heldMs));
        track->abandonned = true;  // first: nothing more is asked for
        // After a skip, what is left of the song before does not matter.
        if (announced && !waitDrained()) {
          continue;
        }
        tellHeld(false);
        halted = failedCallback(
            {TrackFailure::Reason::RATE_LIMITED, trackQueue->nameOf(track),
             true},
            [&]() {
              // Where it was to start; a seek that comes from now on finds it
              // there.
              if (!trackQueue->halt(track, track->requestedPosition)) {
                return false;
              }
              if (const auto position = pendingSeekPositionMs.exchange(0)) {
                trackQueue->seekHalted(position);
              }
              return true;
            });
        continue;
      }

      if (track->wasHeld() && !inFuture && pendingSeekPositionMs > 0) {
        // spot5: a seek made during the hold. As the start position it is
        // announced like any other start.
        track->requestedPosition = pendingSeekPositionMs.exchange(0);
      }

      if (track->state != QueuedTrack::State::READY) {
        CSPOT_LOG(error, "Track failed to load (state %d), skipping it",
                  static_cast<int>(track->state.load()));
        // spot5: an explicit refusal transitions state to FAILED with
        // KEY_REFUSED or KEY_OUTDATED; still waiting after 20 s means the
        // network request stalled or timed out.
        giveUp(track->state == QueuedTrack::State::PENDING_KEY ||
                       track->state == QueuedTrack::State::KEY_REQUIRED
                   ? TrackFailure::Reason::DOWNLOAD
                   : track->failReason.load());
        continue;
      }
    }

    // spot5: the free account's preroll - consumed on a serialized background
    // worker so the music starts immediately instead of waiting the ad out.
    // requestPreroll() bumps prerollRequestedGen_; premium clears it, unknown
    // (empty) waits for PRODUCT_INFO, and non-premium submits to the worker.
    // Advancing prerollHandledGen_ to pendingGen (never the latest atomic)
    // ensures a concurrent requestPreroll() during this check is never lost.
    auto tryRunPreroll = [&]() {
      const uint64_t pendingGen =
          prerollRequestedGen_.load(std::memory_order_acquire);
      if (pendingGen == prerollHandledGen_) {
        return;
      }
      const std::string accountType = ctx->session->getAccountType();
      if (accountType == "premium") {
        prerollHandledGen_ = pendingGen;
      } else if (!accountType.empty()) {
        // spot5: if a stop or reset landed while this track was loading, leave
        // prerollHandledGen_ unchanged so the fresh session's gate still runs.
        if (isRunning.load() && !pendingReset.load()) {
          // Preroll is fail-open: advance handled generation even if thread
          // launch fails (already logged) so we never spin-retry on every frame.
          prerollHandledGen_ = pendingGen;
          if (!PrerollRunner::submit(prerollRunner_, prerollPlayer_,
                                     track->ref.context, track->ref.uri)) {
            CSPOT_LOG(info, "preroll: worker launch failed, proceeding fail-open");
          }
        }
      }
    };
    tryRunPreroll();

    CSPOT_LOG(info, "Got track ID=%s", track->identifier.c_str());

    currentSongPlaying = true;

    {
      std::scoped_lock lock(playbackMutex);
      auto failStream = [&]() {
        track->noteStreamFailure();
        giveUp(TrackFailure::Reason::DOWNLOAD);
      };
      try {
        currentTrackStream = track->getAudioFile();
        currentTrackStream->cancelled = [this]() {
          return pendingReset || !isRunning;
        };
        currentTrackStream->openStream();
      } catch (const std::exception& e) {
        CSPOT_LOG(error, "Failed to open audio stream: %s", e.what());
        currentSongPlaying = false;
        currentTrackStream = nullptr;
        if (!pendingReset) {
          failStream();
        }
        continue;
      }
     
      if (pendingReset || !currentSongPlaying) {
        continue;
      }

      // spot5: the stream really opened - the track-start event is
      // enqueued here (telemetryTask publishes it), so a track whose CDN
      // open failed emits nothing.
      trackQueue->noteTrackStarted(track);
      // spot5: tried again after it was given up, and now it opens
      track->abandonned = false;

      // spot5: also when the tracks before this one all failed
      if (trackOffset == 0 || !announced) {
        // A seek made while it loaded is where it starts: without this call
        // the output stays paused.
        if (const auto position = pendingSeekPositionMs.exchange(0)) {
          track->requestedPosition = position;
        }
        this->trackLoaded(track, startPaused);
      }
      announced = true;

      // spot5: FLAC_FLAC (16) and FLAC_FLAC_24BIT (22) decode through dr_flac;
      // everything else keeps the vorbis path unchanged.
      const AudioFormat fileFormat = track->getFileFormat();
      const bool isFlac = (fileFormat == AudioFormat_FLAC_FLAC ||
                           fileFormat == AudioFormat_FLAC_FLAC_24BIT);
      bool gaveUp = false;
      int flacSeekRetries = 0;
      uint64_t lastFlacSeekTarget = 0;

      if (isFlac) {
        drflac* flac = drflac_open(&flacReadCb, &flacSeekCb, &flacTellCb, this,
                                   nullptr);
        if (flac == nullptr) {
          CSPOT_LOG(error, "Cannot decode the FLAC track");
          currentSongPlaying = false;
          currentTrackStream = nullptr;
          if (!pendingReset) {
            failStream();
          }
          continue;
        }
        if (flac->sampleRate != 44100 || flac->channels != 2) {
          CSPOT_LOG(error, "Unsupported FLAC stream (%u Hz, %u ch)",
                    static_cast<unsigned int>(flac->sampleRate),
                    static_cast<unsigned int>(flac->channels));
          drflac_close(flac);
          currentSongPlaying = false;
          currentTrackStream = nullptr;
          if (!pendingReset) {
            failStream();
          }
          continue;
        }

        if (pendingSeekPositionMs > 0) {
          track->requestedPosition = pendingSeekPositionMs;
        }

        if (track->requestedPosition > 0) {
          if (!drflac_seek_to_pcm_frame(
                  flac,
                  flacClampTarget(flac, flacMsToFrame(track->requestedPosition)))) {
            CSPOT_LOG(error, "FLAC seek to %u ms failed (at frame %llu)",
                      track->requestedPosition,
                      static_cast<unsigned long long>(flac->currentPCMFrame));
          }
        }

        eof = false;
        track->loading = true;

        CSPOT_LOG(info, "Playing");

        const drflac_uint64 framesPerRead = pcmBuffer.size() / 4;
        while (!eof && currentSongPlaying) {
          // spot5: if PRODUCT_INFO arrived after this track started playing
          // (e.g. single-track playback right after login), pick up the
          // deferred preroll without waiting for a second track.
          if (prerollRequestedGen_.load(std::memory_order_acquire) !=
              prerollHandledGen_) {
            tryRunPreroll();
          }
          if (pendingSeekPositionMs > 0) {
            // spot5: take the target before seeking - a scrub that lands
            // during the seek must survive it; a failed seek puts it back
            // only while no newer seek has landed, and a new target gets a
            // fresh retry count.
            const uint64_t seekPosition = pendingSeekPositionMs.exchange(0);
            const uint64_t target =
                flacClampTarget(flac, flacMsToFrame(seekPosition));
            if (target != lastFlacSeekTarget) {
              lastFlacSeekTarget = target;
              flacSeekRetries = 0;
            }
            if (drflac_seek_to_pcm_frame(flac, target)) {
              flacSeekRetries = 0;
            } else if (currentTrackStream->failed()) {
              CSPOT_LOG(error,
                        "FLAC seek to %llu ms failed with the stream (at frame %llu)",
                        static_cast<unsigned long long>(seekPosition),
                        static_cast<unsigned long long>(flac->currentPCMFrame));
            } else if (++flacSeekRetries >= 3) {
              CSPOT_LOG(error, "FLAC seek to %llu ms failed (at frame %llu)",
                        static_cast<unsigned long long>(seekPosition),
                        static_cast<unsigned long long>(flac->currentPCMFrame));
              flacSeekRetries = 0; // a later seek gets its own retries
            } else if (!pendingReset && currentSongPlaying) {
              // spot5: check and restore under the same lock resetState
              // clears by, so a Next landing between the two cannot leave
              // the old seek for the new track.
              std::scoped_lock lock(dataOutMutex);
              if (!pendingReset && currentSongPlaying) {
                uint64_t expected = 0;
                pendingSeekPositionMs.compare_exchange_strong(expected,
                                                             seekPosition);
              }
              // Retry before decoding: the decoder is at neither place now.
              continue;
            }
          }

          const drflac_uint64 framesRead = drflac_read_pcm_frames_s16(
              flac, framesPerRead,
              reinterpret_cast<drflac_int16*>(pcmBuffer.data()));

          if (framesRead == 0 && currentTrackStream->failed()) {
            // spot5: a failed download is not the end of the song
            CSPOT_LOG(error, "An error has occured in the FLAC stream");
            gaveUp = true;
            break;
          } else if (framesRead == 0) {
            // spot5: a seek during the last read still counts
            eof = commitEnd();
          } else {
            streak.reset();
            firstFailed = nullptr;
            tellHeld(false);
            if (this->dataCallback != nullptr) {
              const size_t ret = static_cast<size_t>(framesRead) * 4;
              size_t toWrite = ret;

              while (!eof && currentSongPlaying && !pendingReset &&
                     toWrite > 0) {
                size_t written = 0;
                {
                  std::scoped_lock dataOutLock(dataOutMutex);
                  // If reset happened during playback, return
                  if (!currentSongPlaying || pendingReset)
                    break;

                  written = dataCallback(pcmBuffer.data() + (ret - toWrite),
                                         toWrite, track->identifier);
                }
                if (written == 0) {
                  BELL_SLEEP_MS(50);
                }
                toWrite -= written;
              }
            }
          }
        }
        drflac_close(flac);
      } else {
        int32_t r =
            ov_open_callbacks(this, &vorbisFile, NULL, 0, vorbisCallbacks);
        if (r < 0) {
          CSPOT_LOG(error, "Cannot decode the track (%d)", static_cast<int>(r));
          currentSongPlaying = false;
          currentTrackStream = nullptr;
          if (!pendingReset) {
            failStream();
          }
          continue;
        }

        if (pendingSeekPositionMs > 0) {
          track->requestedPosition = pendingSeekPositionMs;
        }

        if (track->requestedPosition > 0) {
          VORBIS_SEEK(&vorbisFile, track->requestedPosition);
        }

        eof = false;
        track->loading = true;

        CSPOT_LOG(info, "Playing");

        while (!eof && currentSongPlaying) {
          // spot5: if PRODUCT_INFO arrived after this track started playing
          // (e.g. single-track playback right after login), pick up the
          // deferred preroll without waiting for a second track.
          if (prerollRequestedGen_.load(std::memory_order_acquire) !=
              prerollHandledGen_) {
            tryRunPreroll();
          }
          // Execute seek if needed
          // spot5: taken in one step, or a seek made right now would be lost
          if (const uint32_t seekPosition = pendingSeekPositionMs.exchange(0)) {
            // Seek to the new position
            VORBIS_SEEK(&vorbisFile, seekPosition);
          }

          long ret = VORBIS_READ(&vorbisFile, (char*)&pcmBuffer[0],
                                 pcmBuffer.size(), &currentSection);

          if (ret <= 0 && (ret < 0 || currentTrackStream->failed())) {
            // spot5: a failed download is not the end of the song
            CSPOT_LOG(error, "An error has occured in the stream %d",
                      static_cast<int>(ret));
            gaveUp = true;
            break;
          } else if (ret == 0) {
            // spot5: a seek during the last read still counts
            eof = commitEnd();
          } else {
            streak.reset();
            firstFailed = nullptr;
            tellHeld(false);
            if (this->dataCallback != nullptr) {
              auto toWrite = ret;

              while (!eof && currentSongPlaying && !pendingReset &&
                     toWrite > 0) {
                int written = 0;
                {
                  std::scoped_lock dataOutLock(dataOutMutex);
                  // If reset happened during playback, return
                  if (!currentSongPlaying || pendingReset)
                    break;

                  written = dataCallback(pcmBuffer.data() + (ret - toWrite),
                                         toWrite, track->identifier);
                }
                if (written == 0) {
                  BELL_SLEEP_MS(50);
                }
                toWrite -= written;
              }
            }
          }
        }
        ov_clear(&vorbisFile);
      }

      CSPOT_LOG(info, "Playing done");

      // always move back to LOADING (ensure proper seeking after last track has been loaded)
      currentTrackStream = nullptr;
      track->loading = false;

      if (gaveUp && currentSongPlaying && !pendingReset) {
        failStream();
      }
    }

    if (eof) {
      // spot5: by the decoded track; the one heard can still be another
      if (trackQueue->isLast(track)) {
        endOfQueueReached = true;
        this->eofCallback();
      }
    }
  }
  tellHeld(false);
}

size_t TrackPlayer::_vorbisRead(void* ptr, size_t size, size_t nmemb) {
  if (this->currentTrackStream == nullptr) {
    return 0;
  }
  return this->currentTrackStream->readBytes((uint8_t*)ptr, nmemb * size);
}

size_t TrackPlayer::_vorbisClose() {
  return 0;
}

int TrackPlayer::_vorbisSeek(int64_t offset, int whence) {
  if (this->currentTrackStream == nullptr) {
    return 0;
  }
  switch (whence) {
    case 0:
      this->currentTrackStream->seek(offset);  // Spotify header offset
      break;
    case 1:
      this->currentTrackStream->seek(this->currentTrackStream->getPosition() +
                                     offset);
      break;
    case 2:
      this->currentTrackStream->seek(this->currentTrackStream->getSize() +
                                     offset);
      break;
  }

  return 0;
}

long TrackPlayer::_vorbisTell() {
  if (this->currentTrackStream == nullptr) {
    return 0;
  }
  return this->currentTrackStream->getPosition();
}

size_t TrackPlayer::_flacRead(void* ptr, size_t bytes) {
  if (this->currentTrackStream == nullptr || ptr == nullptr) {
    return 0;
  }
  // dr_flac treats any short read as end-of-stream, so loop across
  // CDNAudioFile's header, chunk, and footer boundaries until filled or eof.
  auto* dst = static_cast<uint8_t*>(ptr);
  size_t total = 0;
  while (total < bytes) {
    const size_t n =
        this->currentTrackStream->readBytes(dst + total, bytes - total);
    if (n == 0) {
      break;
    }
    total += n;
  }
  return total;
}

drflac_bool32 TrackPlayer::_flacSeek(int offset, drflac_seek_origin origin) {
  if (this->currentTrackStream == nullptr ||
      this->currentTrackStream->failed()) {
    return DRFLAC_FALSE;
  }
  const int64_t size =
      static_cast<int64_t>(this->currentTrackStream->getSize());
  int64_t target = 0;
  switch (origin) {
    case DRFLAC_SEEK_SET:
      target = static_cast<int64_t>(offset);
      break;
    case DRFLAC_SEEK_CUR:
      target = static_cast<int64_t>(this->currentTrackStream->getPosition()) +
               static_cast<int64_t>(offset);
      break;
    case DRFLAC_SEEK_END:
      target = size + static_cast<int64_t>(offset);
      break;
    default:
      return DRFLAC_FALSE;
  }
  if (target < 0 || target > size) {
    return DRFLAC_FALSE;
  }
  this->currentTrackStream->seek(static_cast<size_t>(target));
  return DRFLAC_TRUE;
}

drflac_bool32 TrackPlayer::_flacTell(drflac_int64* cursor) {
  if (this->currentTrackStream == nullptr || cursor == nullptr) {
    return DRFLAC_FALSE;
  }
  *cursor = static_cast<drflac_int64>(this->currentTrackStream->getPosition());
  return DRFLAC_TRUE;
}

void TrackPlayer::setDataCallback(DataCallback callback) {
  this->dataCallback = callback;
}
