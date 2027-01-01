#pragma once

#include <atomic>      // or std::atomic
#include <chrono>      // for steady_clock
#include <functional>  // for function
#include <memory>      // for shared_ptr
#include <mutex>       // for mutex
#include <string>      // for string

namespace cspot {
struct Context;

class AccessKeyFetcher {
 public:
  AccessKeyFetcher(std::shared_ptr<cspot::Context> ctx);

  /**
  * @brief Checks if key is expired
  * @returns true when currently held access key is not valid
  */
  bool isExpired();

  /**
  * @brief Fetches a new access key
  * @remark In case the key is expired, this function blocks until a refresh is done.
  * @returns access key
  */
  std::string getAccessKey();

  /**
  * @brief Forces a refresh of the access key
  */
  void updateAccessKey();

  /**
  * @brief The client token (clienttoken.spotify.com) this device sends with
  * login5; other Spotify web APIs ask for it in a "client-token" header.
  * Fetched or refreshed as needed; empty if it could not be obtained.
  */
  std::string getClientToken();

  /**
  * @brief spot5: login5 answered that it does not accept the saved login. The
  * access point can still accept it, so the session looks fine, but nothing
  * loads until the user signs in again.
  */
  bool loginRefused() const;

 private:
  // spot5: weak back-reference breaks the Context <-> AccessKeyFetcher
  // ownership cycle created by Context::createFromBlob().
  std::weak_ptr<cspot::Context> ctx;

  std::atomic<bool> keyPending = false;
  std::atomic<bool> refused = false;
  std::string accessKey;
  long long int expiresAt = 0;  // time to refresh, half the lifetime
  long long int validUntil = 0;
  // spot5: no new try before this, after one that failed
  std::chrono::steady_clock::time_point retryAt{};

  // Client token sent as a header on login5 requests
  std::string clientToken;
  long long int clientTokenExpiresAt = 0;

  // spot5: the queue thread and the telemetry thread share one fetcher; the
  // refreshes (clienttoken + login5) and the members they write are
  // serialized, so two threads can never mint tokens at the same time.
  std::mutex mutex;

  bool isExpiredLocked(const std::shared_ptr<cspot::Context>& context) const;
  bool updateClientTokenLocked(const std::shared_ptr<cspot::Context>& context);
  void updateAccessKeyLocked(const std::shared_ptr<cspot::Context>& context);
};
}  // namespace cspot
