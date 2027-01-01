#include "SpircHandler.h"

#include <cstdint>      // for uint8_t
#include <cstdlib>      // for realloc
#include <cstring>      // for strcpy
#include <memory>       // for shared_ptr, make_unique, unique_ptr
#include <type_traits>  // for remove_extent_t
#include <utility>      // for move

#include "BellLogger.h"      // for AbstractLogger
#include "CSpotContext.h"    // for Context::ConfigState, Context (ptr only)
#include "Logger.h"          // for CSPOT_LOG
#include "MercurySession.h"  // for MercurySession, MercurySession::Response
#include "NanoPBHelper.h"    // for pbDecode
#include "Packet.h"          // for cspot
#include "PlaybackState.h"   // for PlaybackState, PlaybackState::State
#include "TrackPlayer.h"     // for TrackPlayer
#include "TrackQueue.h"
#include "TrackReference.h"     // for TrackReference
#include "Utils.h"              // for stringHexToBytes
#include "pb_decode.h"          // for pb_release
#include "protobuf/spirc.pb.h"  // for Frame, State, Frame_fields, MessageTy...

using namespace cspot;

SpircHandler::SpircHandler(std::shared_ptr<cspot::Context> ctx) {
  this->playbackState = std::make_shared<PlaybackState>(ctx);
  this->trackQueue = std::make_shared<cspot::TrackQueue>(ctx, playbackState);

  auto EOFCallback = [this]() {
    std::scoped_lock lock(pauseMutex);
    // spot5: only the player, which calls this, takes a reset back. So one
    // that waits means that this was the end of what played before it.
    if (!trackPlayer->resetPending()) {
      sendEvent(EventType::DEPLETED, playback);
    }
  };

  auto trackLoadedCallback = [this](std::shared_ptr<QueuedTrack> track,
                                    bool) {
    {
      // spot5: paused or not as it is now: a pause may have come since the
      // player looked, and its event must not be undone by this one.
      std::scoped_lock lock(pauseMutex);
      const bool paused = trackPlayer->startsPaused();
      playbackState->setPlaybackState(paused ? PlaybackState::State::Paused
                                             : PlaybackState::State::Playing);
      playbackState->updatePositionMs(track->requestedPosition);

      // Send playback start event, pause/unpause per request
      sendEvent(EventType::PLAYBACK_START, (int)track->requestedPosition);
      sendEvent(EventType::PLAY_PAUSE, paused);
    }
    this->notify();  // last: it waits while the connection is lost
  };

  // spot5: say why a track was given up; after too many, pause.
  auto failedCallback = [this](const TrackFailure& failure,
                               const std::function<bool()>& halt) {
    // Paused first: whoever reads the failure then also sees the pause.
    if (halt) {
      std::scoped_lock lock(pauseMutex);
      // Something else was started, or the list replaced: not about that one.
      if (trackPlayer->resetPending() || !halt()) {
        return false;
      }
      trackPlayer->setStartPaused(true);
      playbackState->setPlaybackState(PlaybackState::State::Paused);
      sendEvent(EventType::PLAY_PAUSE, true);
    }
    sendEvent(EventType::TRACK_FAILED, failure);
    // Last: this waits while the connection to Spotify is lost.
    if (halt) {
      notify();
    }
    return true;
  };

  this->ctx = ctx;
  this->trackPlayer = std::make_shared<TrackPlayer>(
      ctx, trackQueue, EOFCallback, trackLoadedCallback, failedCallback);
  trackPlayer->setHeldCallback(
      [this](bool held) { playbackState->setHeld(held); });
  trackPlayer->setLimitedCallback([this](bool limited) {
    sendEvent(EventType::RATE_LIMITED, limited);
  });

  // Subscribe to mercury on session ready
  ctx->session->setConnectedHandler([this]() { this->subscribeToMercury(); });
}

void SpircHandler::subscribeToMercury() {
  auto responseLambda = [this](MercurySession::Response& res) {
    if (res.fail)
      return;

    sendCmd(MessageType_kMessageTypeHello);
    CSPOT_LOG(debug, "Sent kMessageTypeHello!");

    // Assign country code
    this->ctx->setCountry(this->ctx->session->getCountryCode());
  };
  auto subscriptionLambda = [this](MercurySession::Response& res) {
    if (res.fail)
      return;
    CSPOT_LOG(debug, "Received subscription response");

    this->handleFrame(res.parts[0]);
  };

  ctx->session->executeSubscription(
      MercurySession::RequestType::SUB,
      "hm://remote/user/" + ctx->config.username + "/", responseLambda,
      subscriptionLambda);
}

void SpircHandler::loadTrackFromURI(const std::string& uri) {}

bool SpircHandler::loadContext(const std::string& contextUri,
                               const std::vector<std::string>& trackUris,
                               uint32_t index, bool shuffled) {
  if (index >= trackUris.size()) {
    return false;
  }

  // The same state a Load frame leaves behind (see handleFrame).
  // Note: remoteTracks is also rewritten by every frame decoded on the
  // mercury thread; a frame arriving during these few lines can race this.
  playbackState->remoteTracks.clear();
  for (const auto& uri : trackUris) {
    TrackReference track;
    track.uri = uri;
    track.context = contextUri;
    track.decodeURI();
    playbackState->remoteTracks.push_back(track);
  }
  auto& state = playbackState->innerFrame.state;
  state.context_uri =
      (char*)realloc(state.context_uri, contextUri.size() + 1);
  strcpy(state.context_uri, contextUri.c_str());
  state.has_playing_track_index = true;
  state.playing_track_index = index;
  state.has_shuffle = true;
  state.shuffle = shuffled;

  playbackState->setActive(true);
  playbackState->updatePositionMs(0);
  playbackState->setPlaybackState(PlaybackState::State::Playing);
  // spot5: replace the queue and stop the previous track BEFORE bumping the
  // preroll generation (and before notify()), so an old track reaching READY
  // in the meantime cannot consume the fresh session's preroll.
  trackQueue->updateTracks(0, true);
  startOver();
  trackPlayer->requestPreroll();
  // spot5: only now, or a player that was stopped could still take a song
  // from the queue before.
  trackPlayer->start();
  this->notify();
  return true;
}

std::string SpircHandler::contextUri() {
  const char* uri = playbackState->innerFrame.state.context_uri;
  return uri ? uri : "";
}

void SpircHandler::seekMs(uint32_t position) {
  // The Seek frame's steps (handleFrame), started here.
  {
    std::scoped_lock lock(pauseMutex);
    ++playback;
    this->trackPlayer->seekMs(position);
    playbackState->updatePositionMs(position);
    sendEvent(EventType::SEEK, (int)position);
  }
  notify();  // last: it waits while the connection is lost
}

bool SpircHandler::jumpTo(uint32_t index) {
  if (!trackQueue->jumpTo(index)) {
    return false;
  }
  playbackState->updatePositionMs(0);
  playbackState->setPlaybackState(PlaybackState::State::Playing);
  this->notify();
  startOver();
  return true;
}

void SpircHandler::appendToContext(const std::vector<std::string>& trackUris) {
  const char* context = playbackState->innerFrame.state.context_uri;
  std::vector<TrackReference> tracks;
  for (const auto& uri : trackUris) {
    TrackReference track;
    track.uri = uri;
    track.context = context ? context : "";
    track.decodeURI();
    tracks.push_back(track);
  }
  trackQueue->appendTracks(tracks);
  this->notify();
}

void SpircHandler::cutContext(size_t end) {
  trackQueue->cutTracks(end);
  this->notify();
}

void SpircHandler::notifyAudioEnded(int ended) {
  {
    std::scoped_lock lock(pauseMutex);
    if (ended != playback) {
      return;
    }
    playbackState->updatePositionMs(0);
    startOverLocked(true);
  }
  notify();
}

void SpircHandler::notifyAudioReachedPlayback(std::string_view identifier) {
  std::shared_ptr<QueuedTrack> currentTrack;

  /* Validation and queue advancement happen as one atomic operation inside
   * TrackQueue: a Load/Replace frame can rebuild the queue from the mercury
   * thread at any moment, and a stale notification (e.g. from a stream that
   * predates the rebuild) must neither consume the pending notify nor pop the
   * queue one track early - that desyncs playback with no way to resync.
   * Callers that cannot identify the playing track (flow mode) pass an empty
   * identifier and keep the legacy behavior. */
  switch (trackQueue->notifyTrackReached(identifier, currentTrack)) {
    case TrackQueue::Reached::IGNORED:
      return;
    case TrackQueue::Reached::CONSUMED_PENDING:
      playbackState->updatePositionMs(currentTrack->requestedPosition);

      // Reset position in queued track
      currentTrack->requestedPosition = 0;
      break;
    case TrackQueue::Reached::ADVANCED:
      playbackState->updatePositionMs(0);
      break;
  }

  this->notify();

  sendEvent(EventType::TRACK_INFO, currentTrack->trackInfo);
}

void SpircHandler::updatePositionMs(uint32_t position) {
  playbackState->updatePositionMs(position);
  notify();
}

void SpircHandler::disconnect() {
  this->ctx->session->disable();
  this->trackQueue->stopTask();
  this->trackPlayer->stop();
  this->ctx->session->disconnect();
}

void SpircHandler::handleFrame(std::vector<uint8_t>& data) {
  // Decode received spirc frame
  playbackState->decodeRemoteFrame(data);

  switch (playbackState->remoteFrame.typ) {
    case MessageType_kMessageTypeNotify: {
      CSPOT_LOG(debug, "Notify frame");

      // Pause the playback if another player took control
      if (playbackState->isActive() &&
          playbackState->remoteFrame.device_state.is_active) {
        CSPOT_LOG(debug, "Another player took control, pausing playback");
        playbackState->setActive(false);

        this->trackPlayer->stop();
        trackQueue->abandonPreloaded();
        sendEvent(EventType::DISC);
      }
      break;
    }
    case MessageType_kMessageTypeSeek: {
      seekMs(playbackState->remoteFrame.position);
      break;
    }
    case MessageType_kMessageTypeVolume:
      playbackState->setVolume(playbackState->remoteFrame.volume);
      this->notify();
      sendEvent(EventType::VOLUME, (int)playbackState->remoteFrame.volume);
      break;
    case MessageType_kMessageTypePause:
      setPause(true);
      break;
    case MessageType_kMessageTypePlay:
      setPause(false);
      break;
    case MessageType_kMessageTypeNext:
      if (nextSong()) {
        sendEvent(EventType::NEXT);
      }
      break;
    case MessageType_kMessageTypePrev:
      if (previousSong()) {
        sendEvent(EventType::PREV);
      }
      break;
    case MessageType_kMessageTypeLoad: {
      CSPOT_LOG(debug, "Load frame %d!", playbackState->remoteTracks.size());

      if (playbackState->remoteTracks.size() == 0) {
        CSPOT_LOG(info, "No tracks in frame, stopping playback");
        break;
      }

      playbackState->setActive(true);

      playbackState->updatePositionMs(playbackState->remoteFrame.position);
      playbackState->setPlaybackState(PlaybackState::State::Playing);

      playbackState->syncWithRemote();

      // Update track list in case we have a new one
      trackQueue->updateTracks(playbackState->remoteFrame.state.position_ms,
                               true);

      // spot5: stop the previous track before bumping the preroll generation
      // (and before notify()), so an old track reaching READY cannot steal it.
      startOver();
      trackPlayer->requestPreroll();
      trackPlayer->start();  // spot5: last, see loadContext()

      this->notify();
      break;
    }
    case MessageType_kMessageTypeReplace: {
      CSPOT_LOG(debug, "Got replace frame %d",
                playbackState->remoteTracks.size());

      // spot5: if the song stays, so does a pause, and the sender may have
      // counted on through a pause or a hold.
      int index = -1;
      const auto tracks = trackQueue->snapshot(index);
      const auto& remote = playbackState->remoteFrame.state;
      const bool same =
          index >= 0 && static_cast<size_t>(index) < tracks.size() &&
          remote.playing_track_index < playbackState->remoteTracks.size() &&
          tracks[index].gid ==
              playbackState->remoteTracks[remote.playing_track_index].gid;
      const bool paused = same && trackPlayer->startsPaused();

      playbackState->syncWithRemote();

      // 1st track is the current one, but update the position
      bool cleared = trackQueue->updateTracks(
          paused || (same && playbackState->isHeld())
              ? playbackState->positionNow()
              : remote.position_ms + playbackState->sinceMeasuredMs(),
          false);

      this->notify();

      // need to re-load all if streaming track is completed
      if (cleared) {
        sendEvent(EventType::FLUSH);
        startOver(paused);
      }
      break;
    }
    case MessageType_kMessageTypeShuffle: {
      CSPOT_LOG(debug, "Got shuffle frame");
      this->notify();
      break;
    }
    case MessageType_kMessageTypeRepeat: {
      CSPOT_LOG(debug, "Got repeat frame");
      this->notify();
      break;
    }
    default:
      break;
  }
}

void SpircHandler::setRemoteVolume(int volume) {
  playbackState->setVolume(volume);
  notify();
}

void SpircHandler::notify() {
  this->sendCmd(MessageType_kMessageTypeNotify);
}

void SpircHandler::startOver(bool paused) {
  std::scoped_lock lock(pauseMutex);
  startOverLocked(paused);
}

void SpircHandler::startOverLocked(bool paused) {
  ++playback;
  trackPlayer->resetState(paused);
  // spot5: now, not when there is sound: until then a press of Pause would be
  // taken for Play. Another device plays: nothing starts here.
  if (playbackState->isActive()) {
    sendEvent(EventType::STARTING, paused);
  }
}

bool SpircHandler::skipSong(TrackQueue::SkipDirection dir) {
  bool skipped = trackQueue->skipTrack(dir);
  if (skipped) {
    // spot5: nothing of the new song was heard yet, however long it takes
    playbackState->updatePositionMs(0);
  }

  // Reset track state
  startOver(!skipped);

  // send NEXT or PREV event only when successful
  return skipped;
}

bool SpircHandler::nextSong() {
  return skipSong(TrackQueue::SkipDirection::NEXT);
}

bool SpircHandler::previousSong() {
  return skipSong(TrackQueue::SkipDirection::PREV);
}

std::shared_ptr<TrackPlayer> SpircHandler::getTrackPlayer() {
  return this->trackPlayer;
}

void SpircHandler::sendCmd(MessageType typ) {
  // Serialize current player state
  auto encodedFrame = playbackState->encodeCurrentFrame(typ);

  auto responseLambda = [=](MercurySession::Response& res) {
  };
  auto parts = MercurySession::DataParts({encodedFrame});
  // spot5: not waiting for a lost connection, or whoever pauses or quits would
  // wait too. Hello brings the state when it is back (subscribeToMercury).
  ctx->session->executeSubscription(
      MercurySession::RequestType::SEND,
      "hm://remote/user/" + ctx->config.username + "/", responseLambda, nullptr,
      parts, false);
}
void SpircHandler::setEventHandler(EventHandler handler) {
  this->eventHandler = handler;
}

void SpircHandler::setPause(bool isPaused) {
  {
    std::scoped_lock lock(pauseMutex);
    trackPlayer->setStartPaused(isPaused);
    if (isPaused) {
      CSPOT_LOG(debug, "External pause command");
      playbackState->setPlaybackState(PlaybackState::State::Paused);
    } else {
      CSPOT_LOG(debug, "External play command");

      playbackState->setPlaybackState(PlaybackState::State::Playing);
    }
    // spot5: the event first; notify() waits while the connection is lost
    sendEvent(EventType::PLAY_PAUSE, isPaused);
  }
  notify();
  // spot5: Play after playback stopped on failures tries again
  uint32_t position = 0;
  if (!isPaused && trackQueue->resumeHalted(&position)) {
    playbackState->updatePositionMs(position);
    notify();
    startOver();
  }
}

void SpircHandler::sendEvent(EventType type) {
  auto event = std::make_unique<Event>();
  event->eventType = type;
  event->data = {};
  eventHandler(std::move(event));
}

void SpircHandler::sendEvent(EventType type, EventData data) {
  auto event = std::make_unique<Event>();
  event->eventType = type;
  event->data = data;
  eventHandler(std::move(event));
}
