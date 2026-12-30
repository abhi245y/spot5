#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "TrackReference.h"
#include "protobuf/metadata.pb.h"

namespace cspot {

struct Context;

// Minimal fire-and-forget EventSender publisher for spclient
// /gabo-receiver-service/v3/events/. Emits one RawCoreStream event per played
// track; failures log and drop, never retrying or failing playback.
class EventPublisher {
 public:
  struct TrackEvent {
    std::string uri;
    std::string contextUri;
    std::string trackName;
    std::vector<uint8_t> trackGid;
    std::vector<uint8_t> fileId;
    TrackReference::Type type = TrackReference::Type::TRACK;
    AudioFormat fileFormat = AudioFormat_OGG_VORBIS_96;
    uint32_t durationMs = 0;
    bool usedPlayPlay = false;
    bool hasShuffle = false;
    bool shuffle = false;
    bool isSequential = false;
  };

  explicit EventPublisher(std::shared_ptr<Context> ctx);

  // Builds and POSTs one PublishEventsRequest carrying a single RawCoreStream
  // EventEnvelope. Fire-and-forget: catches all errors, logs at debug, drops.
  void publishTrackStart(const TrackEvent& event, const std::string& accessKey,
                         const std::string& clientToken);

 private:
  std::shared_ptr<Context> ctx;
  // Stable 16-byte per-install identifier (derived once from persisted
  // deviceId when present, or random per-run fallback).
  std::vector<uint8_t> installationId;
  // Per-session 16-byte identifiers for ApplicationDesktop.session_id and
  // EventEnvelope.sequence_id.
  std::vector<uint8_t> sessionId;
  std::vector<uint8_t> sequenceId;
  std::atomic<int64_t> sequenceNumber{0};
};

}  // namespace cspot
