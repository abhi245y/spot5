#pragma once

#include <stddef.h>  // for size_t
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <vector>

#include "AudioFilesFetcher.h"
#include "BellTask.h"
#include "EventPublisher.h"
#include "PlaybackState.h"
#include "TrackFailure.h"
#include "TrackReference.h"

#include "protobuf/metadata.pb.h"  // for Track, _Track, AudioFile, Episode

namespace bell {
class WrappedSemaphore;
};

namespace cspot {
struct Context;
class AccessKeyFetcher;
class CDNAudioFile;
class PlayPlayKeyFetcher;
}  // namespace cspot

namespace pplay {
class Cipher;
}

namespace cspot {

// Used in got track info event
struct TrackInfo {
  std::string name, album, artist, imageUrl, trackId;
  uint32_t duration, number, discNumber;
  AudioFormat fileFormat = AudioFormat_OGG_VORBIS_96;

  void loadPbTrack(Track* pbTrack, const std::vector<uint8_t>& gid);
  void loadPbEpisode(Episode* pbEpisode, const std::vector<uint8_t>& gid);
};

class QueuedTrack {
 public:
  QueuedTrack(TrackReference& ref, std::shared_ptr<cspot::Context> ctx,
              uint32_t requestedPosition = 0);
  ~QueuedTrack();

  enum class State {
    QUEUED,
    PENDING_META,
    KEY_REQUIRED,
    PENDING_KEY,
    CDN_REQUIRED,
    READY,
    FAILED,
    RATE_LIMITED  // spot5: the key waits for Context::licenseCooldown
  };

  std::shared_ptr<bell::WrappedSemaphore> loadedSemaphore;

  // Current state of the track. spot5: atomic, the decoder waits on it
  std::atomic<State> state = State::QUEUED;
  TrackReference ref;           // Holds GID, URI and Context
  TrackInfo trackInfo;  // Full track information fetched from spotify, name etc

  uint32_t requestedPosition;
  std::string identifier;
  bool loading = false;
  std::atomic <bool> abandonned = false;
  // spot5: the player is silent until this track comes (see keepsAsking).
  std::atomic<bool> wanted = false;
  // spot5: why state became FAILED
  std::atomic<TrackFailure::Reason> failReason = TrackFailure::Reason::DOWNLOAD;

  // Will return nullptr if the track is not ready
  std::shared_ptr<cspot::CDNAudioFile> getAudioFile();

  // spot5: the PlayPlay (content-agnostic) key path, used for all accounts.
  // the legacy Access Point key exchange refuses accounts after the eSDK v1
  // cut-off and stays disabled unless resources are missing, SPOT5_NO_PLAYPLAY
  // is set, or SPOT5_LEGACY_AUDIO_KEY re-enables fallback after playPlayTried.
  const std::vector<uint8_t>& getFileId() const { return fileId; }
  const std::vector<uint8_t>& getTrackId() const { return trackId; }
  AudioFormat getFileFormat() const { return fileFormat; }
  bool usedPlayPlay() const { return playPlayCipher != nullptr; }
  void setAudioKey(std::vector<uint8_t> key) { audioKey = std::move(key); }
  // The cipher from the PlayPlay derivation; when set, it replaces the
  // 16-byte audioKey for decryption (see CDNAudioFile). Defined out of line:
  // unique_ptr needs the complete pplay::Cipher, and most includers of this
  // header only have the forward declaration.
  void setPlayPlayCipher(std::unique_ptr<pplay::Cipher> cipher);
  bool playPlayTried = false;
  bool telemetrySent = false;  // spot5: guarded by TrackQueue::tracksMutex

  struct AudioCandidate {
    AudioFormat format = AudioFormat_OGG_VORBIS_96;
    std::vector<uint8_t> fileId;
  };

  // spot5: lossless selection and per-track fallback chain
  // (FLAC_FLAC_24BIT -> FLAC_FLAC -> legacy 320/160/96).
  bool isLosslessPending() const { return losslessPending; }
  std::string losslessTrackUri() const;
  bool stepApplyLosslessOffers(const AudioFilesFetcher::Result& result);
  bool stepRefuseFlac();
  bool stepFallbackToLegacy(int retryAfterMs = 0);
  void noteStreamFailure();

  // spot5: the lossless selection phase shares one deadline: the offers fetch
  // and every FLAC license request run against it, and past it the chain
  // stops asking and the legacy selection carries the track. TrackPlayer
  // waits 20 s for a load, so the phase plus one fresh legacy license budget
  // has to converge inside that.
  static constexpr int kLosslessPhaseBudgetMs = 8000;
  // spot5: the clock starts on the first pass that has an access key - a slow
  // login5 token or a busy queue thread must not eat the phase budget before
  // the first offer request can go out.
  void startLosslessDeadline() {
    if (losslessDeadlineStarted)
      return;
    losslessDeadlineStarted = true;
    losslessDeadline = std::chrono::steady_clock::now() +
                       std::chrono::milliseconds(kLosslessPhaseBudgetMs);
  }
  bool losslessAlive() const {
    return std::chrono::steady_clock::now() < losslessDeadline;
  }
  std::chrono::steady_clock::time_point losslessPhaseEnd() const {
    return losslessDeadline;
  }
  bool waitingForLegacy() const {
    return std::chrono::steady_clock::now() < legacyNotBefore;
  }

  // --- Steps ---
  void stepLoadMetadata(
      Track* pbTrack, Episode* pbEpisode, std::mutex& trackListMutex,
      std::shared_ptr<bell::WrappedSemaphore> updateSemaphore);

  void stepParseMetadata(Track* pbTrack, Episode* pbEpisode);

  void stepLoadAudioFile(
      std::mutex& trackListMutex,
      std::shared_ptr<bell::WrappedSemaphore> updateSemaphore,
      bool playPlayRetired = false);

  void stepLoadCDNUrl(const std::string& accessKey,
                      const std::string& clientToken,
                      std::mutex& trackListMutex);

  void expire();

  // spot5: parks the track, chosen file and all, until the license cooldown
  // is over, and takes it up again. The lossless phase stands still from
  // `since`: a request that was throttled does not use it up either.
  void stepHold(std::chrono::steady_clock::time_point since);
  void stepResume();
  // spot5: the quality was changed after the file was chosen. Start over
  // from the metadata; a parked track has nothing to lose by it.
  bool qualityChanged() const;
  void stepReselect();
  bool wasHeld() const {
    return firstHeldAt.load() != std::chrono::steady_clock::time_point{};
  }
  // Since it was parked the first time.
  int64_t heldMs() const {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - firstHeldAt.load())
        .count();
  }

 private:
  std::shared_ptr<cspot::Context> ctx;

  // Distinguishes this queue entry from any other entry for the same file
  // (same track queued twice, or the same track re-queued by a PREV restart)
  uint32_t instanceSeq;

  uint64_t pendingMercuryRequest = 0;
  uint32_t pendingAudioKeyRequest = 0;

  std::vector<uint8_t> trackId, fileId, audioKey;
  AudioFormat fileFormat = AudioFormat_OGG_VORBIS_96;
  std::unique_ptr<pplay::Cipher> playPlayCipher;  // spot5: PlayPlay path
  std::vector<std::string> cdnUrls;  // spot5: all of them, to fall back on

  // spot5: lossless selection and refusal memory (per track).
  std::vector<AudioCandidate> legacyFiles;
  std::vector<AudioCandidate> flacCandidates;
  bool losslessPending = false;
  bool losslessDeadlineStarted = false;
  std::chrono::steady_clock::time_point losslessDeadline{};
  std::chrono::steady_clock::time_point legacyNotBefore{};
  std::chrono::steady_clock::time_point heldSince{};
  // Atomic: the player and whoever edits the list look at it too.
  std::atomic<std::chrono::steady_clock::time_point> firstHeldAt{
      std::chrono::steady_clock::time_point{}};
  unsigned askedGeneration = 0;  // Context::qualityGeneration then
  bool refusedFlac24Bit = false;
  bool refusedFlac16Bit = false;
  bool countedFlacExhaustion = false;

  bool isFormatRefused(AudioFormat fmt) const;
  void markFormatRefused(AudioFormat fmt);
  void countFlacExhaustion();
  bool selectLegacyCandidate();
  bool selectNextCandidate();
};

class TrackQueue : public bell::Task {
 public:
  TrackQueue(std::shared_ptr<cspot::Context> ctx,
             std::shared_ptr<cspot::PlaybackState> playbackState);
  ~TrackQueue();

  enum class SkipDirection { NEXT, PREV };

  // Outcome of a "track reached playback" notification
  enum class Reached { IGNORED, CONSUMED_PENDING, ADVANCED };

  std::shared_ptr<bell::WrappedSemaphore> playableSemaphore;
  std::atomic<bool> notifyPending = false;

  void runTask() override;
  void stopTask();

  bool hasTracks();
  bool isFinished();
  // spot5: no track follows `track`, which may not be heard yet.
  bool isLast(const std::shared_ptr<QueuedTrack>& track);
  // spot5: its title; empty if Spotify never sent one.
  std::string nameOf(const std::shared_ptr<QueuedTrack>& track);
  bool skipTrack(SkipDirection dir, bool expectNotify = true);
  // spot5: not `initial`, the list was only edited. What the player waits for
  // or stopped at because of the license cooldown then stays if it is still in
  // its place: an edit is no reason to start the wait over. True when the
  // player has to start over.
  bool updateTracks(uint32_t requestedPosition = 0, bool initial = false);
  // Adds tracks after the current list, without touching what plays now
  // (a device paging in a long context it started itself).
  void appendTracks(const std::vector<TrackReference>& tracks);
  // spot5: the list ends before the track at `end` again (what was appended
  // goes), except for a track that is played or decoded already.
  void cutTracks(size_t end);
  // spot5: once twice `history` tracks lie before the current one, forgets
  // the oldest and leaves `history`: a Spirc frame carries the whole list and
  // has a size limit. Returns how many went.
  size_t trimPlayed(size_t history);
  // spot5: changes whenever a list is loaded or replaced, with its size and
  // the playing index.
  unsigned loads(size_t& size, int& index);
  // How many tracks follow the current one.
  size_t tracksRemaining();
  // Starts the track at `index` of the current list (a queue row picked on
  // this device). Returns false if there is no such track.
  bool jumpTo(size_t index, uint32_t positionMs = 0);
  // spot5: `track` was given up, so the one after it is queued (only a
  // READY track queues the next by itself). False when none follows.
  bool preloadAfter(const std::shared_ptr<QueuedTrack>& track);
  // spot5: playback stopped at `firstFailed`. resumeHalted() starts again
  // there, at `positionMs`, with fresh entries; false when nothing was
  // stopped. halt(nullptr) forgets it (the player started over by another
  // way). seekHalted() is a seek made while it is stopped. False when the
  // track is not in the queue any more: the list was replaced meanwhile.
  bool halt(const std::shared_ptr<QueuedTrack>& firstFailed,
            uint32_t positionMs = 0);
  // haltAfter(): at the track after `last` (nullptr: at the head), which has no
  // entry, see consumeTrack(). False when it has one by now, or when something
  // else was picked or loaded since consumeTrack() gave `selection`.
  bool haltAfter(const std::shared_ptr<QueuedTrack>& last, unsigned selection);
  void seekHalted(uint32_t positionMs);
  bool resumeHalted(uint32_t* positionMs = nullptr);
  // spot5: the player was stopped because another device plays. No licenses
  // are asked for until it takes a track again: the limit is the account's,
  // and that device needs it now. What was loaded ahead is dropped; the list
  // stays.
  void abandonPreloaded();
  // A copy of the list and the playing index (-1 when nothing is loaded).
  std::vector<TrackReference> snapshot(int& index);
  TrackInfo getTrackInfo(std::string_view identifier);
  // spot5: `noRoom` is set when a track is next, but the system refused what its
  // entry needs, now again. Asking later may work. Its value is for haltAfter().
  std::shared_ptr<QueuedTrack> consumeTrack(
      std::shared_ptr<QueuedTrack> prevSong, int& offset,
      std::optional<unsigned>* noRoom = nullptr);

  // spot5: the player took `track` and opened its stream: enqueue its
  // track-start event (telemetryTask publishes it). The event fires here,
  // not at consume time, so a track whose CDN open fails emits nothing.
  void noteTrackStarted(const std::shared_ptr<QueuedTrack>& track);

  /* Atomically validate a "track reached playback" notification against the
   * queue and advance it when appropriate. Validation and advancement must
   * happen under a single tracksMutex hold: a Load/Replace frame can rebuild
   * the queue from the mercury thread at any moment, and a decision taken on
   * a stale snapshot would pop the rebuilt queue one entry early. `current`
   * receives the up-to-date head unless the notification was ignored. An
   * empty identifier skips validation (callers that cannot identify the
   * playing track, e.g. flow mode). */
  Reached notifyTrackReached(std::string_view identifier,
                             std::shared_ptr<QueuedTrack>& current);

 private:
  // spot5: the song that plays and the next one. Each costs a key request when
  // a list starts, and Spotify counts those.
  static const int MAX_TRACKS_PRELOAD = 2;

  std::shared_ptr<cspot::AccessKeyFetcher> accessKeyFetcher;
  std::shared_ptr<cspot::AudioFilesFetcher> audioFilesFetcher;
  std::shared_ptr<cspot::PlayPlayKeyFetcher> playPlayKeyFetcher;
  std::shared_ptr<cspot::EventPublisher> eventPublisher;
  std::shared_ptr<PlaybackState> playbackState;
  std::shared_ptr<cspot::Context> ctx;
  std::shared_ptr<bell::WrappedSemaphore> processSemaphore;

  // spot5: the fire-and-forget track-start events are published on their own
  // thread (telemetryTask): a stalled event-sender must not starve the queue
  // thread's track loading, nor stall stopTask() on a telemetry POST.
  std::shared_ptr<bell::WrappedSemaphore> telemetrySemaphore;
  std::atomic<bool> telemetryRunning = false;
  std::thread telemetryThread;

  std::deque<std::shared_ptr<QueuedTrack>> preloadedTracks;
  std::deque<EventPublisher::TrackEvent> pendingTelemetry;
  std::vector<TrackReference> currentTracks;
  std::mutex tracksMutex, runningMutex;

  // nanopb encode argument: currentTracks plus its guard (see
  // TrackReference::pbEncodeTrackList)
  TrackReference::LockedTrackList pbTracksArg;

  // PB data
  Track pbTrack;
  Episode pbEpisode;

  std::string accessKey;

  int16_t currentTracksIndex = -1;
  int haltedIndex = -1;  // spot5: see halt()
  uint32_t haltedPositionMs = 0;
  // spot5: an entry could not be created; where its track was to start.
  std::optional<uint32_t> missingPositionMs;
  std::atomic<bool> playerGone = false;  // spot5: see abandonPreloaded()
  unsigned loadCount = 0;
  // spot5: changes whenever something else is to be played: a list that is
  // loaded or replaced, a skip, a jump. Not when a song just follows another.
  unsigned selection = 0;
  // spot5: the PlayPlay license endpoint refused the key (403) at least once
  // this session - the token this build carries is stale. Latched on the
  // queue thread; from then on the dead token is not requested again and the
  // legacy AP path carries what it can (old accounts keep playing; newer
  // accounts refuse and the app says "check for an update").
  bool playPlayRetired = false;
  std::weak_ptr<QueuedTrack> consumed;  // spot5: the decoder took it last
  bool consumedSequential = false;      // spot5: true on next-track advance

  std::atomic<bool> isRunning = false;
  std::mutex startMutex;
  std::condition_variable startCv;
  bool taskEntered = false;

  void processTrack(std::shared_ptr<QueuedTrack> track);
  // spot5: whether a license request for the track still makes sense. Asked
  // again right before it goes out (with the license gate's mutex held:
  // nothing may wait for the gate with tracksMutex).
  bool keepsAsking(const std::shared_ptr<QueuedTrack>& track);
  // spot5: a track the player gave up waiting for was picked again: it may
  // load after all. Call with tracksMutex.
  void rearm(const std::shared_ptr<QueuedTrack>& track);
  // spot5: how many entries an edit of the list leaves alone (see
  // updateTracks): up to the one the player took last, if that is held or
  // comes after one that was given up; else 0. Call with tracksMutex.
  size_t heldEntries();
  void enqueueTelemetryUnlocked(const std::shared_ptr<QueuedTrack>& track,
                                bool isSequential);
  // spot5: drains pendingTelemetry on its own thread (see above).
  void telemetryTask();
  // spot5: false also when the entry could not be created, see consumeTrack().
  bool queueNextTrack(int offset = 0, uint32_t positionMs = 0);
  bool skipTrackUnlocked(SkipDirection dir, bool expectNotify);
};
}  // namespace cspot
