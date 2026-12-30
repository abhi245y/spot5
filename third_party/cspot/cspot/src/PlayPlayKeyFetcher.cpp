#include "PlayPlayKeyFetcher.h"

#include <cstdint>  // for uint8_t, uint64_t
#include <cstdio>   // for snprintf
#include <string>
#include <vector>

#include "CSpotContext.h"   // for Context, timeProvider
#include "HTTPClient.h"     // for bell::HTTPClient
#include "Logger.h"         // for CSPOT_LOG
#include "TimeProvider.h"   // for getSyncedTimestamp
#include "Utils.h"                 // for bytesToHexString
#include "pplay/playplay_derive.h"  // p-code derivation + cipher VM

using namespace cspot;

namespace {
// Identity sent with the PlayPlay license request. The endpoint answers a
// stale client with a bare 403 (body 0803): the body token, the App-Platform
// and the app version all have to belong to a client the license service
// still accepts. These come from the desktop client 1.3.12 capture that
// works today; when Spotify rotates them again, refresh this block.
constexpr const char* kPlayPlayUrl =
    "https://spclient.wg.spotify.com/playplay/v1/key/";
constexpr const char* kUserAgent = "Spotify/131202781 Linux/Unknown";
constexpr const char* kAppPlatform = "Linux";
constexpr const char* kAppVersion = "131202781";
constexpr const char* kAcceptLanguage = "en";

// The PlayPlay license token of that client (field 2 of the request).
constexpr uint8_t kCurrentToken[16] = {
    0x02, 0xa8, 0x39, 0x52, 0xe8, 0x28, 0x60, 0xa1,
    0x52, 0x48, 0xff, 0x77, 0xb7, 0xab, 0xa9, 0xbd};

// spotify.stream.PlayPlayLicenseRequest field tags.
constexpr uint8_t kTagVersion = 0x08;        // field 1, varint
constexpr uint8_t kTagToken = 0x12;          // field 2, length-delimited
constexpr uint8_t kTagInteractivity = 0x20;   // field 4, varint
constexpr uint8_t kTagContentType = 0x28;     // field 5, varint
constexpr uint8_t kTagTimestamp = 0x30;      // field 6, varint
constexpr int32_t kPlayPlayVersion = 5;
constexpr int32_t kInteractivityInteractive = 1;
constexpr int32_t kContentTypeAudioTrack = 1;

void putVarint(std::vector<uint8_t>& out, uint64_t value) {
  while (value & ~static_cast<uint64_t>(0x7f)) {
    out.push_back(static_cast<uint8_t>((value & 0x7f) | 0x80));
    value >>= 7;
  }
  out.push_back(static_cast<uint8_t>(value));
}

// Builds the license request body: version, the PlayPlay token, INTERACTIVE,
// AUDIO_TRACK and a timestamp. Mirrors the reference encoder byte for byte.
std::vector<uint8_t> buildLicenseRequest(uint64_t timestampSeconds) {
  std::vector<uint8_t> body;
  std::vector<uint8_t> token(kCurrentToken,
                            kCurrentToken + sizeof(kCurrentToken));
  body.push_back(kTagVersion);
  putVarint(body, kPlayPlayVersion);
  body.push_back(kTagToken);
  putVarint(body, token.size());
  body.insert(body.end(), token.data(), token.data() + token.size());
  body.push_back(kTagInteractivity);
  putVarint(body, kInteractivityInteractive);
  body.push_back(kTagContentType);
  putVarint(body, kContentTypeAudioTrack);
  body.push_back(kTagTimestamp);
  putVarint(body, timestampSeconds);
  return body;
}

// Extracts field 1 (the 16-byte obfuscated_key) from the protobuf reply for
// the debug log; the derivation itself consumes the raw reply.
std::vector<uint8_t> parseObfuscatedKey(const std::vector<uint8_t>& body) {
  std::size_t pos = 0;
  auto varint = [&body, &pos]() -> uint64_t {
    uint64_t result = 0;
    int shift = 0;
    while (pos < body.size() && shift <= 63) {
      const uint8_t b = body[pos++];
      result |= static_cast<uint64_t>(b & 0x7f) << shift;
      if ((b & 0x80) == 0) break;
      shift += 7;
    }
    return result;
  };
  auto takeBytes = [&body, &pos](std::size_t len) {
    const std::size_t start = pos;
    for (std::size_t i = 0; i < len && pos < body.size(); i++) pos++;
    return std::vector<uint8_t>(body.begin() + start,
                               body.begin() + std::min(pos, body.size()));
  };

  std::vector<uint8_t> field1;
  bool haveField1 = false;
  while (pos < body.size()) {
    const uint64_t tag = varint();
    const uint64_t fieldNumber = tag >> 3;
    const uint64_t wireType = tag & 7;
    if (wireType == 0) {
      varint();
    } else if (wireType == 1) {
      takeBytes(8);
    } else if (wireType == 2) {
      auto payload = takeBytes(static_cast<std::size_t>(varint()));
      if (fieldNumber == 1) {
        field1 = std::move(payload);
        haveField1 = true;
      }
    } else if (wireType == 5) {
      takeBytes(4);
    } else {
      break;  // groups and unknown wire types: stop
    }
  }
  if (haveField1 && field1.size() == 16) return field1;
  return {};
}
}  // namespace

PlayPlayKeyFetcher::PlayPlayKeyFetcher(std::shared_ptr<Context> ctx)
    : ctx(std::move(ctx)) {}

std::unique_ptr<pplay::Cipher> PlayPlayKeyFetcher::fetchCipher(
    const std::vector<uint8_t>& fileId, const std::string& accessKey) {
  if (fileId.size() != 20 || accessKey.empty()) {
    return {};
  }

  const uint64_t timestampSeconds =
      static_cast<uint64_t>(ctx->timeProvider->getSyncedTimestamp()) / 1000;
  const std::vector<uint8_t> body = buildLicenseRequest(timestampSeconds);
  const std::string url =
      std::string(kPlayPlayUrl) + bytesToHexString(fileId);

  bell::HTTPClient::Headers headers = {
      {"Authorization", "Bearer " + accessKey},
      {"Content-Type", "application/x-www-form-urlencoded"},
      {"Accept", "application/x-protobuf"},
      {"User-Agent", kUserAgent},
      {"App-Platform", kAppPlatform},
      {"Spotify-App-Version", kAppVersion},
      {"X-Client-Id", ctx->config.clientId},
      {"Time-Zone", "UTC"},
      {"Accept-Language", kAcceptLanguage},
      {"Sec-Fetch-Site", "same-origin"},
      {"Sec-Fetch-Mode", "no-cors"},
      {"Sec-Fetch-Dest", "empty"},
      {"Priority", "u=4, i"},
      {"Origin", "https://spclient.wg.spotify.com"},
  };

  std::vector<uint8_t> reply;
  try {
    auto response = bell::HTTPClient::post(url, headers, body);
    const int status = response->statusCode();
    if (status != 200) {
      // The reply text says why (stale token, wrong platform, ...).
      auto text = response->body();
      CSPOT_LOG(info, "PlayPlay key request failed: HTTP %d: %.*s", status,
                static_cast<int>(std::min<std::size_t>(text.size(), 160)),
                text.data());
      return {};
    }
    reply = response->bytes();
  } catch (const std::exception& e) {
    CSPOT_LOG(error, "PlayPlay key request errored: %s", e.what());
    return {};
  }

  // The derivation consumes the raw reply: field 1 (obfuscated key) and
  // field 2 (companion) together form the 24 bytes the p-code expects.
  if (reply.size() != 24) {
    CSPOT_LOG(error, "PlayPlay reply is not the expected 24 bytes (%d)",
              static_cast<int>(reply.size()));
    return {};
  }
  const auto obfuscated = parseObfuscatedKey(reply);
  if (obfuscated.size() == 16) {
    std::string ob;
    for (uint8_t b : obfuscated) {
      char t[3];
      snprintf(t, 3, "%02x", b);
      ob += t;
    }
    CSPOT_LOG(info, "PlayPlay obfuscated key: %s", ob.c_str());
  }

  uint8_t record[pplay::kRecordSize];
  if (!pplay::deriveRecord(reply.data(), record)) {
    CSPOT_LOG(error, "PlayPlay derivation produced no record");
    return {};
  }
  CSPOT_LOG(info, "PlayPlay record: %s", pplay::recordHex(record).c_str());
  auto cipher = pplay::createCipher(record);
  if (!cipher) {
    CSPOT_LOG(error, "PlayPlay cipher creation failed");
  }
  return cipher;
}