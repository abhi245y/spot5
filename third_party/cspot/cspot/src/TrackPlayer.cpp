#include "TrackPlayer.h"

#include <algorithm>  // for max
#include <mutex>        // for mutex, scoped_lock
#include <string>       // for string
#include <thread>       // for the background ad thread
#include <type_traits>  // for remove_extent_t
#include <vector>       // for vector, vector<>::value_type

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
  // spot5: runTask has exited (runningMutex is free), so this cancels a
  // still-running background preroll - it aborts at its next alive check
  // instead of emitting traffic after teardown.
  cancelPreroll();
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
  // spot5: after runningMutex, so runTask (and any preroll it spawned) has
  // exited - this cancels that thread, not a future one.
  cancelPreroll();
}

void TrackPlayer::resetState(bool paused) {
  // Mark for reset
  this->pendingReset = true;
  this->currentSongPlaying = false;
  this->startPaused = paused;
  // spot5: a seek not done yet was meant for what played until now
  this->pendingSeekPositionMs = 0;
  // NOTE: no cancelPreroll() here on purpose. resetState() is also how
  // Next/Prev/Seek/loadContext reset the player, and cancelling here would
  // kill the background preroll on every one of them - including the preroll
  // loadContext had just requested, and a "skippable":false ad on a mere
  // Next. Teardown (stop/~TrackPlayer) and a new preroll's spawn cancel it.

  std::scoped_lock lock(dataOutMutex);

  CSPOT_LOG(info, "Resetting state");
}

void TrackPlayer::seekMs(size_t ms) {
  if (inFuture || decodedToEnd) {
    // We're in the middle of the next track, so we need to reset the player in order to seek
    resetState();
  }

  CSPOT_LOG(info, "Seeking...");
  // spot5: 0 means no seek is waiting
  this->pendingSeekPositionMs = std::max<size_t>(ms, 1);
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

  auto giveUp = [&](TrackFailure::Reason reason) {
    track->abandonned = true;
    if (!firstFailed) {
      firstFailed = track;
    }
    // A seek meant for it is not for the next one.
    pendingSeekPositionMs = 0;
    halted = streak.add(trackQueue->preloadAfter(track));
    if (halted) {
      // The song before may still be heard, for as long as the user pauses it.
      while (drained && !drained() && isRunning && !pendingReset) {
        BELL_SLEEP_MS(50);
      }
      if (pendingReset || !isRunning) {
        return;
      }
      trackQueue->halt(firstFailed);
    }
    failedCallback({reason, trackQueue->nameOf(track), streak.repeated()},
                   halted);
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

    newTrack = trackQueue->consumeTrack(track, trackOffset);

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
      for (int i = 0; i < 40 && isRunning && !pendingReset &&
                      track->state != QueuedTrack::State::READY &&
                      track->state != QueuedTrack::State::FAILED;
           i++) {
        track->loadedSemaphore->twait(500);
      }
      if (pendingReset || !isRunning) {
        continue;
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

    // spot5: the free account's preroll - consumed on a background thread so
    // the music starts immediately instead of waiting the ad out. requestPreroll()
    // marked a fresh playback session; premium goes straight to the music. The
    // ad's own clock (pixels, EndAd) runs to its end off the player thread; a
    // stop or a fresh preroll cancels it through the token. The flag is
    // consumed only when the thread actually spawns, so a stop or reset
    // landing mid-load leaves it set for the fresh session's gate.
    if (prerollPending.load()) {
      const std::string accountType = ctx->session->getAccountType();
      if (accountType.empty() || accountType == "premium") {
        prerollPending = false;
      } else {
        std::shared_ptr<PrerollPlayer> preroll = prerollPlayer_;
        const std::string contextUri = track->ref.context;
        const std::string trackUri = track->ref.uri;
        std::shared_ptr<std::atomic<bool>> cancel;
        {
          std::scoped_lock lock(prerollCancelMutex);
          // spot5: a stop or reset landed while this track was loading - do
          // not spawn a thread teardown would only cancel. prerollPending
          // stays set; the fresh session's gate re-requests.
          if (isRunning.load() && !pendingReset.load()) {
            // Cancel any previous preroll thread and hand this one a fresh
            // token; the thread reads the token, never `this`, so a later
            // reset/stop or the player's destruction cancels it without a
            // use-after-free.
            if (prerollCancel_) {
              prerollCancel_->store(true);
            }
            cancel = std::make_shared<std::atomic<bool>>(false);
            prerollCancel_ = cancel;
          }
        }
        if (cancel) {
          prerollPending = false;  // consumed only when the thread spawns
          std::thread([preroll, cancel, contextUri, trackUri]() {
            preroll->consume(contextUri, trackUri,
                            [cancel]() { return !cancel->load(); });
          }).detach();
        }
      }
    }

    CSPOT_LOG(info, "Got track ID=%s", track->identifier.c_str());

    currentSongPlaying = true;

    {
      std::scoped_lock lock(playbackMutex);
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
          giveUp(TrackFailure::Reason::DOWNLOAD);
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

      // spot5: also when the tracks before this one all failed
      if ((trackOffset == 0 || !announced) && pendingSeekPositionMs == 0) {
        this->trackLoaded(track, startPaused);
        startPaused = false;
      }
      announced = true;

      int32_t r =
          ov_open_callbacks(this, &vorbisFile, NULL, 0, vorbisCallbacks);
      if (r < 0) {
        CSPOT_LOG(error, "Cannot decode the track (%d)", static_cast<int>(r));
        currentSongPlaying = false;
        currentTrackStream = nullptr;
        if (!pendingReset) {
          giveUp(TrackFailure::Reason::DOWNLOAD);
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
      bool gaveUp = false;
      track->loading = true;

      CSPOT_LOG(info, "Playing");

      while (!eof && currentSongPlaying) {
        // Execute seek if needed
        if (pendingSeekPositionMs > 0) {
          uint32_t seekPosition = pendingSeekPositionMs;

          // Reset the pending seek position
          pendingSeekPositionMs = 0;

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
          if (pendingSeekPositionMs == 0) {
            CSPOT_LOG(info, "EOF");
            // and done :)
            eof = true;
          }
        } else {
          streak.reset();
          firstFailed = nullptr;
          if (this->dataCallback != nullptr) {
            auto toWrite = ret;

            while (!eof && currentSongPlaying && !pendingReset && toWrite > 0) {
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

      CSPOT_LOG(info, "Playing done");

      // always move back to LOADING (ensure proper seeking after last track has been loaded)
      currentTrackStream = nullptr;
      track->loading = false;

      if (gaveUp && currentSongPlaying && !pendingReset) {
        giveUp(TrackFailure::Reason::DOWNLOAD);
      }
    }

    if (eof) {
      decodedToEnd = true;
      // spot5: by the decoded track; the one heard can still be another
      if (trackQueue->isLast(track)) {
        endOfQueueReached = true;
        this->eofCallback();
      }
    }
  }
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

void TrackPlayer::setDataCallback(DataCallback callback) {
  this->dataCallback = callback;
}
