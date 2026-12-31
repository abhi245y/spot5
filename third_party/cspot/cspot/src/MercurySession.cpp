#include "MercurySession.h"

#include <string.h>     // for memcpy
#include <memory>       // for shared_ptr
#include <mutex>        // for scoped_lock
#include <stdexcept>    // for runtime_error
#include <type_traits>  // for remove_extent_t, __underlying_type_impl<>:...
#include <utility>      // for pair
#ifndef _WIN32
#include <arpa/inet.h>  // for htons, ntohs, htonl, ntohl
#endif
#include "BellLogger.h"         // for AbstractLogger
#include "BellTask.h"           // for Task
#include "BellUtils.h"          // for BELL_SLEEP_MS
#include "Logger.h"             // for CSPOT_LOG
#include "NanoPBHelper.h"       // for pbPutString, pbDecode, pbEncode
#include "PlainConnection.h"    // for PlainConnection
#include "ProductInfo.h"        // for accountType, losslessCapable
#include "ShannonConnection.h"  // for ShannonConnection
#include "TimeProvider.h"       // for TimeProvider
#include "Utils.h"              // for extract, pack, hton64

using namespace cspot;

MercurySession::MercurySession(std::shared_ptr<TimeProvider> timeProvider)
    : bell::Task("mercury_dispatcher", 4 * 1024, 3, 1) {
  this->timeProvider = timeProvider;
}

MercurySession::~MercurySession() {
  // spot5: stop the receiver before waiting for it. runTask() holds
  // isRunningMutex for the task's whole life and blocks in recvPacket(), so a
  // destructor that only locked the mutex waits forever. disconnect() signals
  // isRunning=false, closes the socket (unblocking the read), then takes the
  // mutex once the task has exited. It is idempotent, so an app that already
  // disconnected is unaffected. The deadlock stayed hidden while the
  // Context <-> EventPublisher ownership cycle kept ~Context from running.
  disconnect();
}

bool MercurySession::startTask() {
  std::unique_lock lock(this->startMutex);
  this->isRunning = true;
  this->taskEntered = false;
  if (!bell::Task::startTask()) {
    this->isRunning = false;
    return false;
  }
  this->startCv.wait(lock, [this]() { return this->taskEntered; });
  return true;
}

void MercurySession::runTask() {
  std::scoped_lock lock(this->isRunningMutex);
  {
    std::scoped_lock startLock(this->startMutex);
    this->taskEntered = true;
  }
  this->startCv.notify_all();
  if (!isRunning) {
    return;
  }

  this->executeEstabilishedCallback = true;
  connected = true;  // the session authenticates before starting this task
  while (isRunning) {
    cspot::Packet packet = {};
    try {
      packet = shanConn->recvPacket();
      CSPOT_LOG(info, "Received packet, command: %d", packet.command);

      if (static_cast<RequestType>(packet.command) == RequestType::PING) {
        timeProvider->syncWithPingPacket(packet.data);

        this->lastPingTimestamp = timeProvider->getSyncedTimestamp();
        this->shanConn->sendPacket(0x49, packet.data);
      } else {
        this->packetQueue.push(packet);
      }
    } catch (const std::runtime_error& e) {
      CSPOT_LOG(error, "Error while receiving packet: %s", e.what());
      connected = false;
      failAllPending();

      if (!isRunning)
        return;

      reconnect();
      continue;
    }
  }
}

void MercurySession::reconnect() {
  std::scoped_lock lock(connectingMutex);
  failAllPending();

  while (isRunning) {
    try {
      this->conn = nullptr;
      this->shanConn = nullptr;

      this->connectWithRandomAp();
      this->authenticate(this->authBlob);

      CSPOT_LOG(info, "Reconnection successful");
      connected = true;

      BELL_SLEEP_MS(100);

      lastPingTimestamp = timeProvider->getSyncedTimestamp();

      this->executeEstabilishedCallback = true;
      break;
    } catch (...) {
      CSPOT_LOG(error, "Cannot reconnect, will retry in 5s");
      BELL_SLEEP_MS(5000);
    }
  }
}

void MercurySession::setConnectedHandler(
    ConnectionEstabilishedCallback callback) {
  this->connectionReadyCallback = callback;
}

bool MercurySession::triggerTimeout() {
  if (!isRunning)
    return true;
  auto currentTimestamp = timeProvider->getSyncedTimestamp();

  if (currentTimestamp - this->lastPingTimestamp > PING_TIMEOUT_MS) {
    CSPOT_LOG(debug, "Reconnection required, no ping received");
    return true;
  }

  return false;
}

void MercurySession::unregister(uint64_t sequenceId) {
  std::scoped_lock lock(callbacksMutex);
  auto callback = this->callbacks.find(sequenceId);

  if (callback != this->callbacks.end()) {
    this->callbacks.erase(callback);
  }
}

void MercurySession::unregisterAudioKey(uint32_t sequenceId) {
  std::scoped_lock lock(callbacksMutex);
  auto callback = this->audioKeyCallbacks.find(sequenceId);

  if (callback != this->audioKeyCallbacks.end()) {
    this->audioKeyCallbacks.erase(callback);
  }
}

void MercurySession::disconnect() {
  CSPOT_LOG(info, "Disconnecting mercury session");
  this->isRunning = false;

  // make sure we have a connection or are not reconnecting
  std::unique_lock connlock(connectingMutex);
  if (conn) conn->close();
  connlock.unlock();

  std::scoped_lock lock(this->isRunningMutex);
}

std::string MercurySession::getCountryCode() {
  return this->countryCode;
}

void MercurySession::handlePacket(int waitMs) {
  Packet packet = {};

  this->packetQueue.wtpop(packet, waitMs);

  if (executeEstabilishedCallback && this->connectionReadyCallback != nullptr) {
    executeEstabilishedCallback = false;
    this->connectionReadyCallback();
  }

  switch (static_cast<RequestType>(packet.command)) {
    case RequestType::COUNTRY_CODE_RESPONSE: {
      this->countryCode = std::string();
      this->countryCode.resize(2);
      memcpy(this->countryCode.data(), packet.data.data(), 2);
      CSPOT_LOG(debug, "Received country code %s", this->countryCode.c_str());
      break;
    }
    case RequestType::PRODUCT_INFO: {
      std::scoped_lock lock(accountTypeMutex);
      // spot5: keep the raw XML; the plan probes read fields beyond <type>.
      this->accountTypeXml.assign(
          reinterpret_cast<const char*>(packet.data.data()),
          packet.data.size());
      const std::string_view xmlView(this->accountTypeXml);
      this->accountTypeName = accountType(xmlView);
      this->losslessCapablePlan = losslessCapable(xmlView);
      CSPOT_LOG(info, "Account type: %s (lossless=%s)",
                accountTypeName.empty() ? "unknown" : accountTypeName.c_str(),
                losslessCapablePlan ? "yes" : "no");
      break;
    }
    case RequestType::AUDIO_KEY_FAILURE_RESPONSE:
    case RequestType::AUDIO_KEY_SUCCESS_RESPONSE: {
      // First four bytes mark the sequence id
      auto seqId = ntohl(extract<uint32_t>(packet.data, 0));

      AudioKeyCallback cb;
      {
        std::scoped_lock lock(callbacksMutex);
        auto it = this->audioKeyCallbacks.find(seqId);
        if (it != this->audioKeyCallbacks.end()) {
          cb = std::move(it->second);
          this->audioKeyCallbacks.erase(it);
        }
      }
      if (cb) {
        auto success = static_cast<RequestType>(packet.command) ==
                       RequestType::AUDIO_KEY_SUCCESS_RESPONSE;
        cb(success, packet.data);
      }

      break;
    }
    case RequestType::SEND:
    case RequestType::SUB:
    case RequestType::UNSUB: {
      CSPOT_LOG(debug, "Received mercury packet");

      auto response = this->decodeResponse(packet.data);
      ResponseCallback cb;
      {
        std::scoped_lock lock(callbacksMutex);
        auto it = this->callbacks.find(response.sequenceId);
        if (it != this->callbacks.end()) {
          cb = std::move(it->second);
          this->callbacks.erase(it);
        }
      }
      if (cb) {
        cb(response);
      }
      break;
    }
    case RequestType::SUBRES: {
      auto response = decodeResponse(packet.data);

      auto uri = std::string(response.mercuryHeader.uri);
      ResponseCallback cb;
      {
        std::scoped_lock lock(callbacksMutex);
        auto it = this->subscriptions.find(uri);
        if (it != this->subscriptions.end()) {
          cb = it->second;
        }
      }
      if (cb) {
        cb(response);
      }
      break;
    }
    default:
      break;
  }
}

void MercurySession::failAllPending() {
  Response response = {};
  response.fail = true;

  std::unordered_map<uint64_t, ResponseCallback> pendingCallbacks;
  std::unordered_map<std::string, ResponseCallback> pendingSubscriptions;
  std::unordered_map<uint32_t, AudioKeyCallback> pendingAudioKeys;
  {
    std::scoped_lock lock(callbacksMutex);
    pendingCallbacks = std::move(this->callbacks);
    this->callbacks.clear();
    pendingSubscriptions = std::move(this->subscriptions);
    this->subscriptions.clear();
    pendingAudioKeys = std::move(this->audioKeyCallbacks);
    this->audioKeyCallbacks.clear();
  }

  for (auto& it : pendingCallbacks) {
    if (it.second) it.second(response);
  }
  for (auto& it : pendingSubscriptions) {
    if (it.second) it.second(response);
  }
  for (auto& it : pendingAudioKeys) {
    if (it.second) it.second(false, {});
  }
}

MercurySession::Response MercurySession::decodeResponse(
    const std::vector<uint8_t>& data) {
  Response response = {};
  response.parts = {};

  auto sequenceLength = ntohs(extract<uint16_t>(data, 0));
  response.sequenceId = hton64(extract<uint64_t>(data, 2));

  auto partsNumber = ntohs(extract<uint16_t>(data, 11));

  auto headerSize = ntohs(extract<uint16_t>(data, 13));
  auto headerBytes =
      std::vector<uint8_t>(data.begin() + 15, data.begin() + 15 + headerSize);

  auto pos = 15 + headerSize;
  while (pos < data.size()) {
    auto partSize = ntohs(extract<uint16_t>(data, pos));

    response.parts.push_back(std::vector<uint8_t>(
        data.begin() + pos + 2, data.begin() + pos + 2 + partSize));
    pos += 2 + partSize;
  }

  pbDecode(response.mercuryHeader, Header_fields, headerBytes);
  response.fail = false;

  return response;
}

uint64_t MercurySession::executeSubscription(RequestType method,
                                             const std::string& uri,
                                             ResponseCallback callback,
                                             ResponseCallback subscription,
                                             DataParts& payload, bool wait) {

  // make sure we are not reconnecting or stopped
  std::unique_lock lock(connectingMutex, std::defer_lock);
  // spot5: without `wait` nothing is sent while the connection is lost
  if (wait) {
    lock.lock();
  } else {
    while (!lock.try_lock()) {
      if (!connected || !isRunning) return 0;
      BELL_SLEEP_MS(5);
    }
    if (!connected) return 0;
  }
  if (!isRunning) return 0;

  CSPOT_LOG(debug, "Executing Mercury Request, type %s",
            RequestTypeMap[method].c_str());

  // Encode header
  pbPutString(uri, tempMercuryHeader.uri);
  pbPutString(RequestTypeMap[method], tempMercuryHeader.method);

  tempMercuryHeader.has_method = true;
  tempMercuryHeader.has_uri = true;

  // GET and SEND are actually the same. Therefore the override
  // The difference between them is only in header's method
  if (method == RequestType::GET) {
    method = RequestType::SEND;
  }

  auto headerBytes = pbEncode(Header_fields, &tempMercuryHeader);

  {
    std::scoped_lock cbLock(callbacksMutex);
    if (method == RequestType::SUB) {
      this->subscriptions.insert({uri, subscription});
    }

    this->callbacks.insert({sequenceId, callback});
  }

  // Structure: [Sequence size] [SequenceId] [0x1] [Payloads number]
  // [Header size] [Header] [Payloads (size + data)]

  // Pack sequenceId
  auto sequenceIdBytes = pack<uint64_t>(hton64(this->sequenceId));
  auto sequenceSizeBytes = pack<uint16_t>(htons(sequenceIdBytes.size()));

  sequenceIdBytes.insert(sequenceIdBytes.begin(), sequenceSizeBytes.begin(),
                         sequenceSizeBytes.end());
  sequenceIdBytes.push_back(0x01);

  auto payloadNum = pack<uint16_t>(htons(payload.size() + 1));
  sequenceIdBytes.insert(sequenceIdBytes.end(), payloadNum.begin(),
                         payloadNum.end());

  auto headerSizePayload = pack<uint16_t>(htons(headerBytes.size()));
  sequenceIdBytes.insert(sequenceIdBytes.end(), headerSizePayload.begin(),
                         headerSizePayload.end());
  sequenceIdBytes.insert(sequenceIdBytes.end(), headerBytes.begin(),
                         headerBytes.end());

  // Encode all the payload parts
  for (int x = 0; x < payload.size(); x++) {
    headerSizePayload = pack<uint16_t>(htons(payload[x].size()));
    sequenceIdBytes.insert(sequenceIdBytes.end(), headerSizePayload.begin(),
                           headerSizePayload.end());
    sequenceIdBytes.insert(sequenceIdBytes.end(), payload[x].begin(),
                           payload[x].end());
  }

  // Bump sequence id
  this->sequenceId += 1;

  try {
    this->shanConn->sendPacket(
        static_cast<std::underlying_type<RequestType>::type>(method),
        sequenceIdBytes);
  } catch (...) {
    // @TODO: handle disconnect
  }

  return this->sequenceId - 1;
}

uint32_t MercurySession::requestAudioKey(const std::vector<uint8_t>& trackId,
                                         const std::vector<uint8_t>& fileId,
                                         AudioKeyCallback audioCallback) {
  auto buffer = fileId;

  // make sure we are not reconnecting or stopped
  std::unique_lock lock(connectingMutex);
  if (!isRunning || !connected) {
    lock.unlock();
    if (audioCallback) audioCallback(false, {});
    return 0;
  }

  // Store callback
  const uint32_t seq = this->audioKeySequence;
  {
    std::scoped_lock cbLock(callbacksMutex);
    this->audioKeyCallbacks.insert({seq, audioCallback});
  }

  // Structure: [FILEID] [TRACKID] [4 BYTES SEQUENCE ID] [0x00, 0x00]
  buffer.insert(buffer.end(), trackId.begin(), trackId.end());
  auto audioKeySequenceBuffer = pack<uint32_t>(htonl(seq));
  buffer.insert(buffer.end(), audioKeySequenceBuffer.begin(),
                audioKeySequenceBuffer.end());
  auto suffix = std::vector<uint8_t>({0x00, 0x00});
  buffer.insert(buffer.end(), suffix.begin(), suffix.end());

  // Bump audio key sequence
  this->audioKeySequence += 1;

  // Used for broken connection detection
  // this->lastRequestTimestamp = timeProvider->getSyncedTimestamp();
  try {
    this->shanConn->sendPacket(
        static_cast<uint8_t>(RequestType::AUDIO_KEY_REQUEST_COMMAND), buffer);
  } catch (...) {
    AudioKeyCallback failed;
    {
      std::scoped_lock cbLock(callbacksMutex);
      auto it = this->audioKeyCallbacks.find(seq);
      if (it != this->audioKeyCallbacks.end()) {
        failed = std::move(it->second);
        this->audioKeyCallbacks.erase(it);
      }
    }
    lock.unlock();
    if (failed) failed(false, {});
    return 0;
  }
  return seq;
}
