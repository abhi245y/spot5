#pragma once

#include <atomic>              // for atomic
#include <condition_variable>  // for condition_variable
#include <cstdint>             // for uint8_t, uint64_t, uint32_t
#include <functional>     // for function
#include <memory>         // for shared_ptr
#include <mutex>          // for mutex
#include <string>         // for string
#include <unordered_map>  // for unordered_map
#include <vector>         // for vector

#include "BellTask.h"             // for Task
#include "Packet.h"               // for Packet
#include "ProductInfo.h"          // for productCatalogue
#include "Queue.h"                // for Queue
#include "Session.h"              // for Session
#include "protobuf/mercury.pb.h"  // for Header

namespace cspot {
class TimeProvider;

class MercurySession : public bell::Task, public cspot::Session {
 public:
  MercurySession(std::shared_ptr<cspot::TimeProvider> timeProvider);
  ~MercurySession();
  typedef std::vector<std::vector<uint8_t>> DataParts;

  struct Response {
    Header mercuryHeader;
    uint8_t flags;
    DataParts parts;
    uint64_t sequenceId;
    bool fail;
  };

  typedef std::function<void(Response&)> ResponseCallback;
  typedef std::function<void(bool, const std::vector<uint8_t>&)>
      AudioKeyCallback;
  typedef std::function<void()> ConnectionEstabilishedCallback;

  enum class RequestType : uint8_t {
    SUB = 0xb3,
    UNSUB = 0xb4,
    SUBRES = 0xb5,
    SEND = 0xb2,
    GET = 0xFF,  // Shitty workaround, it's value is actually same as SEND
    PING = 0x04,
    PONG_ACK = 0x4a,
    AUDIO_CHUNK_REQUEST_COMMAND = 0x08,
    AUDIO_CHUNK_SUCCESS_RESPONSE = 0x09,
    AUDIO_CHUNK_FAILURE_RESPONSE = 0x0A,
    AUDIO_KEY_REQUEST_COMMAND = 0x0C,
    AUDIO_KEY_SUCCESS_RESPONSE = 0x0D,
    AUDIO_KEY_FAILURE_RESPONSE = 0x0E,
    COUNTRY_CODE_RESPONSE = 0x1B,
    PRODUCT_INFO = 0x50,
  };

  std::unordered_map<RequestType, std::string> RequestTypeMap = {
      {RequestType::GET, "GET"},
      {RequestType::SEND, "SEND"},
      {RequestType::SUB, "SUB"},
      {RequestType::UNSUB, "UNSUB"},
  };

  void handlePacket(int waitMs = 200);

  uint64_t executeSubscription(RequestType type, const std::string& uri,
                               ResponseCallback callback,
                               ResponseCallback subscription, DataParts& parts,
                               bool wait = true);
  uint64_t executeSubscription(RequestType type, const std::string& uri,
                               ResponseCallback callback,
                               ResponseCallback subscription) {
    DataParts parts = {};
    return this->executeSubscription(type, uri, callback, subscription, parts);
  }

  uint64_t execute(RequestType type, const std::string& uri,
                   ResponseCallback callback) {
    return this->executeSubscription(type, uri, callback, nullptr);
  }

  uint64_t execute(RequestType type, const std::string& uri,
                   ResponseCallback callback, DataParts& parts) {
    return this->executeSubscription(type, uri, callback, nullptr, parts);
  }

  void unregister(uint64_t sequenceId);

  void unregisterAudioKey(uint32_t sequenceId);

  uint32_t requestAudioKey(const std::vector<uint8_t>& trackId,
                           const std::vector<uint8_t>& fileId,
                           AudioKeyCallback audioCallback);

  std::string getCountryCode();
  // spot5: "premium", "free", ...; empty until (or unless) Spotify says.
  // Guarded: the player thread reads it for the preroll/quality decisions
  // while handlePacket() may replace it when the product-info packet lands.
  std::string getAccountType() {
    std::scoped_lock lock(accountTypeMutex);
    return accountTypeName;
  }

  // spot5: the raw product-info XML the access point sent (packet 0x50),
  // for probes and plan detection beyond the <type> alone. Empty until it
  // lands; same mutex as getAccountType().
  std::string getProductInfoXml() {
    std::scoped_lock lock(accountTypeMutex);
    return accountTypeXml;
  }

  // spot5: the catalogue for extended metadata, not the account type.
  std::string getCatalogue() {
    std::scoped_lock lock(accountTypeMutex);
    return productCatalogue(accountTypeXml);
  }

  // spot5: true when PRODUCT_INFO reports a lossless-capable plan
  // (<audio-quality> >= 2 or PLATINUM_MEMBER); false until it lands or
  // otherwise. Guarded by the same mutex as getAccountType().
  bool getLosslessCapable() {
    std::scoped_lock lock(accountTypeMutex);
    return losslessCapablePlan;
  }

  void disconnect();

  // spot5: wait until runTask() holds isRunningMutex before returning, so
  // an immediate disconnect()/teardown cannot destroy this before the
  // detached thread starts.
  bool startTask();

  void disable() { isRunning = false; }

  // False while the receive loop is reconnecting after a lost connection
  // (it retries every 5 s on its own); lets an app show that state.
  bool isConnected() const { return connected; }

  void setConnectedHandler(ConnectionEstabilishedCallback callback);

  bool triggerTimeout() override;

 private:
  const int PING_TIMEOUT_MS = 2 * 60 * 1000 + 5000;

  std::shared_ptr<cspot::TimeProvider> timeProvider;
  Header tempMercuryHeader = {};
  ConnectionEstabilishedCallback connectionReadyCallback = nullptr;

  bell::Queue<cspot::Packet> packetQueue;

  void runTask() override;
  void reconnect();

  std::mutex callbacksMutex;
  std::unordered_map<uint64_t, ResponseCallback> callbacks;
  std::unordered_map<std::string, ResponseCallback> subscriptions;
  std::unordered_map<uint32_t, AudioKeyCallback> audioKeyCallbacks;

  uint64_t sequenceId = 1;
  uint32_t audioKeySequence = 1;

  unsigned long long timestampDiff;
  unsigned long long lastPingTimestamp = -1;
  std::string countryCode = "";
  std::string accountTypeName;
  std::string accountTypeXml;
  bool losslessCapablePlan = false;
  std::mutex accountTypeMutex;

  std::mutex isRunningMutex, connectingMutex;
  std::mutex startMutex;
  std::condition_variable startCv;
  bool taskEntered = false;
  std::atomic<bool> isRunning = false;
  std::atomic<bool> connected = false;
  std::atomic<bool> executeEstabilishedCallback = false;

  void failAllPending();

  Response decodeResponse(const std::vector<uint8_t>& data);
};
}  // namespace cspot
