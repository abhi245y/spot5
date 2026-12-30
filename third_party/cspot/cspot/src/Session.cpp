#include "Session.h"

#include <limits.h>     // for CHAR_BIT
#include <cstdint>      // for uint8_t
#include <functional>   // for __base
#include <memory>       // for shared_ptr, unique_ptr, make_unique
#include <random>       // for default_random_engine, independent_bi...
#include <stdexcept>    // for runtime_error
#include <type_traits>  // for remove_extent_t
#include <utility>      // for move

#include "ApResolve.h"          // for ApResolve, cspot
#include "AuthChallenges.h"     // for AuthChallenges
#include "BellLogger.h"         // for AbstractLogger
#include "Logger.h"             // for CSPOT_LOG
#include "LoginBlob.h"          // for LoginBlob
#include "Packet.h"             // for Packet
#include "PlainConnection.h"    // for PlainConnection, timeoutCallback
#include "ShannonConnection.h"  // for ShannonConnection

#include "NanoPBHelper.h"  // for pbPutString, pbEncode, pbDecode
#include "pb_decode.h"
#include "protobuf/authentication.pb.h"

using random_bytes_engine =
    std::independent_bits_engine<std::default_random_engine, CHAR_BIT, uint8_t>;

using namespace cspot;

Session::Session() {
  this->challenges = std::make_unique<cspot::AuthChallenges>();
}

Session::~Session() {}

void Session::connect(std::unique_ptr<cspot::PlainConnection> connection) {
  this->conn = std::move(connection);
  conn->timeoutHandler = [this]() {
    return this->triggerTimeout();
  };
  auto helloPacket = this->conn->sendPrefixPacket(
      {0x00, 0x04}, this->challenges->prepareClientHello());
  auto apResponse = this->conn->recvPacket();
  CSPOT_LOG(info, "Received APHello response");

  auto solvedHello = this->challenges->solveApHello(helloPacket, apResponse);

  conn->sendPrefixPacket({}, solvedHello);
  CSPOT_LOG(debug, "Received shannon keys");

  // Generates the public and priv key
  this->shanConn = std::make_shared<ShannonConnection>();

  // Init shanno-encrypted connection
  this->shanConn->wrapConnection(this->conn, challenges->shanSendKey,
                                 challenges->shanRecvKey);
}

void Session::connectWithRandomAp() {
  auto apResolver = std::make_unique<ApResolve>("");
  const auto addresses = apResolver->fetchApAddresses();

  // spot5: the next access point when one cannot be reached
  for (size_t i = 0; i < addresses.size(); i++) {
    try {
      auto conn = std::make_unique<cspot::PlainConnection>();
      conn->timeoutHandler = [this]() {
        return this->triggerTimeout();
      };

      CSPOT_LOG(info, "Connecting with AP <%s>", addresses[i].c_str());
      conn->connect(addresses[i]);
      this->connect(std::move(conn));
      return;
    } catch (const std::exception& e) {
      CSPOT_LOG(error, "Access point <%s> failed: %s", addresses[i].c_str(),
                e.what());
      if (i + 1 == addresses.size()) {
        throw;
      }
    }
  }
  throw std::runtime_error("Spotify named no access point");
}

std::vector<uint8_t> Session::authenticate(std::shared_ptr<LoginBlob> blob) {
  // save auth blob for reconnection purposes
  authBlob = blob;
  // Use the blob's device id so AP auth matches clienttoken, login5, SPIRC,
  // and zeroconf across the session (and across reconnects).
  deviceId = blob->getDeviceId();
  // prepare authentication request proto
  auto data = challenges->prepareAuthPacket(blob->authData, blob->authType,
                                            deviceId, blob->username);

  // Send login request
  this->shanConn->sendPacket(LOGIN_REQUEST_COMMAND, data);

  auto packet = this->shanConn->recvPacket();
  switch (packet.command) {
    case AUTH_SUCCESSFUL_COMMAND: {
      APWelcome welcome;
      CSPOT_LOG(debug, "Authorization successful");
      pbDecode(welcome, APWelcome_fields, packet.data);
      std::vector<uint8_t> reusable(
          welcome.reusable_auth_credentials.bytes,
          welcome.reusable_auth_credentials.bytes +
              welcome.reusable_auth_credentials.size);
      // spot5: an access token dies within the hour and names no user. Keep
      // what Spotify gave for it instead, for reconnecting and for saving.
      if (blob->authType == AuthenticationType_AUTHENTICATION_SPOTIFY_TOKEN) {
        if (reusable.empty() || welcome.canonical_username[0] == '\0') {
          return {};
        }
        blob->username = welcome.canonical_username;
        blob->authType = welcome.reusable_auth_credentials_type;
        blob->authData = reusable;
      }
      return reusable;
    }
    case AUTH_DECLINED_COMMAND: {
      CSPOT_LOG(error, "Authorization declined");
      break;
    }
    default:
      CSPOT_LOG(error, "Unknown auth fail code %d", packet.command);
  }

  return std::vector<uint8_t>(0);
}

void Session::close() {
  this->conn->close();
}
