// spot5 - host tests for AudioFilesFetcher (extended-metadata AUDIO_FILES):
//   - decodes the captured Get Lucky reply (offers in wire order, file/album
//     normalization params, audio_id, raw reply capture)
//   - verifies request protobuf encoding and required identity headers
//   - replays reuse fresh offers, expired offers revalidate with their etag
//   - clean empty results on 200 without matching AUDIO_FILES or empty files
//   - truncated and garbage bodies fail cleanly with Outcome::Malformed
//   - HTTP 404 -> NotFound (no retry), 403 -> Network (no retry),
//     429/5xx -> bounded retry, alive() cancellation skips HTTP
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "AccessKeyFetcher.h"
#include "AudioFilesFetcher.h"
#include "BellLogger.h"
#include "CSpotContext.h"
#include "ConstantParameters.h"
#include "Crypto.h"
#include "EventPublisher.h"
#include "HTTPClient.h"
#include "ProductInfo.h"
#include "TimeProvider.h"

namespace cspot {
TimeProvider::TimeProvider() = default;
unsigned long long TimeProvider::getSyncedTimestamp() {
  return 1700000000000ULL;
}
AccessKeyFetcher::AccessKeyFetcher(std::shared_ptr<Context> ctx) : ctx(ctx) {}
EventPublisher::EventPublisher(std::shared_ptr<Context> ctx) : ctx(ctx) {}
}  // namespace cspot

namespace {

constexpr const char* kTrackUri = "spotify:track:69kOkLUCkxIZYexIgSG8rq";

std::shared_ptr<cspot::Context> makeCtx() {
  auto ctx = std::make_shared<cspot::Context>();
  ctx->timeProvider = std::make_shared<cspot::TimeProvider>();
  ctx->config.countryCode = "US";
  ctx->config.clientId = "65b708073fc0480ea92a077233ca87bd";
  return ctx;
}

std::string readBinaryFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  assert(in.good());
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

std::string toHex(const std::vector<uint8_t>& bytes) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(bytes.size() * 2);
  for (uint8_t b : bytes) {
    out += kHex[b >> 4];
    out += kHex[b & 0xf];
  }
  return out;
}

std::string findHeader(const bell::HTTPClient::Headers& headers,
                       const std::string& name) {
  for (const auto& kv : headers) {
    if (kv.first == name) {
      return kv.second;
    }
  }
  return {};
}

// encodes a protobuf length-delimited field.
std::string lpField(uint8_t tag, const std::string& payload) {
  std::string out;
  out.push_back(static_cast<char>(tag));
  uint64_t len = payload.size();
  while (len & ~static_cast<uint64_t>(0x7f)) {
    out.push_back(static_cast<char>((len & 0x7f) | 0x80));
    len >>= 7;
  }
  out.push_back(static_cast<char>(len));
  out += payload;
  return out;
}

// this fixture has no AP session, so catalogue is absent. the Crypto stub
// supplies 16 bytes of 0x42 for task_id.
std::string expectedRequest(const std::string& uri, const std::string& etag) {
  const auto header = lpField(0x0a, "US") + lpField(0x1a, std::string(16, 0x42));
  std::string query("\x08\x05", 2);  // AUDIO_FILES
  if (!etag.empty()) query += lpField(0x12, etag);
  return lpField(0x0a, header) +
         lpField(0x12, lpField(0x0a, uri) + lpField(0x12, query));
}

void testGoldenGetLucky() {
  const std::string golden =
      readBinaryFile("tests/extended-metadata-get-lucky.bin");
  assert(golden.size() == 401);

  std::string seenMethod;
  std::string seenUrl;
  bell::HTTPClient::Headers seenHeaders;
  std::vector<uint8_t> seenBody;
  int calls = 0;

  bell::HTTPClient::handler = [&](const std::string& method,
                                  const std::string& url,
                                  const bell::HTTPClient::Headers& headers,
                                  const std::vector<uint8_t>& body)
      -> bell::HTTPClient::StubReply {
    ++calls;
    seenMethod = method;
    seenUrl = url;
    seenHeaders = headers;
    seenBody = body;
    return {200, golden, golden.size(), {}};
  };

  auto ctx = makeCtx();
  cspot::AudioFilesFetcher fetcher(ctx);
  std::vector<uint8_t> rawOut;
  const auto res = fetcher.fetch(
      kTrackUri, "test-access-token", "test-client-token",
      [] { return true; }, cspot::AudioFilesFetcher::kDefaultMaxRetries,
      &rawOut);

  assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Ok);

  // check request shape and headers.
  assert(seenMethod == "POST");
  assert(
      seenUrl ==
      "https://spclient.wg.spotify.com/extended-metadata/v0/extended-metadata");
  assert(findHeader(seenHeaders, "Authorization") ==
         "Bearer test-access-token");
  assert(findHeader(seenHeaders, "Content-Type") == "application/x-protobuf");
  assert(findHeader(seenHeaders, "Accept") == "application/x-protobuf");
  assert(findHeader(seenHeaders, "User-Agent") == cspot::userAgent);
  assert(findHeader(seenHeaders, "App-Platform") == "Linux");
  assert(findHeader(seenHeaders, "Spotify-App-Version") ==
         std::to_string(cspot::appVersionCode));
  assert(findHeader(seenHeaders, "Client-Token") == "test-client-token");

  assert(std::string(seenBody.begin(), seenBody.end()) ==
         expectedRequest(kTrackUri, ""));
  assert(cspot::productCatalogue("<products><product><type>premium</type>"
                                 "<catalogue>open</catalogue></product>"
                                 "</products>") == "open");
  assert(cspot::productCatalogue("<product><catalogue>broken").empty());

  // check raw reply capture.
  assert(rawOut.size() == golden.size());
  assert(std::string(rawOut.begin(), rawOut.end()) == golden);

  // check the five offers in exact wire order.
  assert(res.offers.size() == 5);
  struct ExpectedOffer {
    int format;
    const char* fileIdHex;
    long long avgBitrate;
  };
  const ExpectedOffer expected[5] = {
      {1, "2f43127d80edc9cd9f12f441e1cb7904b680f9da", 160000},
      {0, "28db898c8cc2c1784ffdf1bacbf42e6b68de9ad8", 96000},
      {16, "efd8984e1fdfda2e49fbd3c1fb09aaf4c8a6488c", 946094},
      {2, "30ee4ddeef73c8979009b8218462cd68fc9e5fdf", 320000},
      {8, "53721f85a336685ce43370eacdce2fc193ee035b", 24001},
  };
  for (std::size_t i = 0; i < 5; ++i) {
    assert(res.offers[i].format == expected[i].format);
    assert(res.offers[i].fileId.size() == 20);
    assert(toHex(res.offers[i].fileId) == expected[i].fileIdHex);
    assert(res.offers[i].averageBitrate == expected[i].avgBitrate);
  }

  // check file-level and album-level normalization defaults.
  assert(res.fileNormalization.has_value());
  assert(std::fabs(res.fileNormalization->loudnessDb - (-10.86f)) < 0.01f);
  assert(std::fabs(res.fileNormalization->truePeakDb - 0.60f) < 0.01f);

  assert(res.albumNormalization.has_value());
  assert(std::fabs(res.albumNormalization->loudnessDb - (-9.28f)) < 0.01f);
  assert(std::fabs(res.albumNormalization->truePeakDb - 0.89f) < 0.01f);

  // check audio_id bytes.
  assert(res.audioId.size() == 16);
  assert(toHex(res.audioId) == "9c7640105b6c4ea5a36b5713f68ac9c4");

  // replay inside the fixture's 86400 s ttl returns the complete result.
  const auto replay = fetcher.fetch(kTrackUri, "tok", "", [] { return true; },
                                    0, &rawOut);
  assert(calls == 1 && rawOut.empty());
  assert(replay.offers.size() == res.offers.size());
  assert(replay.offers[2].fileId == res.offers[2].fileId);
  assert(replay.audioId == res.audioId && replay.fileNormalization &&
         replay.albumNormalization);
}

void testRevalidation() {
  // 1. zero array ttl expires immediately, even with an etag.
  const auto entity = lpField(0x0a, "\x08\xc8\x01" + lpField(0x12, "v1")) +
                      lpField(0x12, kTrackUri) +
                      lpField(0x1a, lpField(0x12, lpField(0x22, "audio-id")));
  const auto expired = lpField(0x12, "\x10\x05" + lpField(0x1a, entity));
  // 2. a 304 for this entity renews the same result for 60 seconds.
  const auto unchanged = lpField(0x0a, "\x08\xb0\x02") + lpField(0x12, kTrackUri);
  const auto renewed = lpField(0x12, lpField(0x0a, "\x10\x3c") + "\x10\x05" +
                                        lpField(0x1a, unchanged));
  int calls = 0;
  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>& body)
      -> bell::HTTPClient::StubReply {
    ++calls;
    assert(std::string(body.begin(), body.end()) ==
           expectedRequest(kTrackUri, calls == 1 ? "" : "v1"));
    const auto& reply = calls == 1 ? expired : renewed;
    return {200, reply, reply.size(), {}};
  };
  cspot::AudioFilesFetcher fetcher(makeCtx());
  const auto before = Crypto::randomCalls;
  for (int i = 0; i < 3; ++i) {
    const auto res = fetcher.fetch(kTrackUri, "tok", "", [] { return true; });
    assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Ok);
    assert(std::string(res.audioId.begin(), res.audioId.end()) == "audio-id");
    assert(Crypto::randomCalls == before + (i == 0 ? 1 : 2));  // fresh task on revalidation only
  }
  assert(calls == 2);

  // 3. an entity-level 429 inside a successful batch must not be cached as
  //    an empty track, or counted as an unavailable format.
  const std::string other = "spotify:track:0000000000000000000000";
  const auto busy = lpField(0x0a, "\x08\xad\x03") + lpField(0x12, other);
  const auto batch = lpField(0x12, lpField(0x0a, "\x10\x3c") + "\x10\x05" +
                                      lpField(0x1a, busy));
  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    ++calls;
    return {200, batch, batch.size(), {}};
  };
  for (int i = 0; i < 2; ++i) {
    fetcher.fetch(other, "tok", "", [] { return true; });
    assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Network);
  }
  assert(calls == 4);
}

// A long session keeps a limited number of tracks, the newest ones.
void testCacheIsBounded() {
  auto ctx = makeCtx();
  cspot::AudioFilesFetcher fetcher(ctx);
  std::string uri;
  int calls = 0;
  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    ++calls;
    const auto entity = lpField(0x0a, "\x08\xc8\x01") + lpField(0x12, uri) +
                        lpField(0x1a, lpField(0x12, lpField(0x22, "id")));
    const auto reply = lpField(0x12, lpField(0x0a, "\x10\x3c") + "\x10\x05" +
                                         lpField(0x1a, entity));
    return {200, reply, reply.size(), {}};
  };
  const int limit = cspot::AudioFilesFetcher::kMaxCachedOffers;
  const auto ask = [&](int i) {
    uri = "spotify:track:" + std::to_string(i);
    fetcher.fetch(uri, "tok", "", [] { return true; });
    assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Ok);
  };
  for (int i = 0; i < limit + 10; ++i) ask(i);
  assert(ctx->offersCache.size() == cspot::AudioFilesFetcher::kMaxCachedOffers);
  assert(calls == limit + 10);
  ask(limit + 9);  // kept
  assert(calls == limit + 10);
  ask(0);  // the oldest went first
  assert(calls == limit + 11);
}

void testEmptyCleanResults() {
  auto ctx = makeCtx();
  cspot::AudioFilesFetcher fetcher(ctx);

  // 1. empty 200 body -> clean empty result.
  bell::HTTPClient::handler = [](const std::string&, const std::string&,
                                 const bell::HTTPClient::Headers&,
                                 const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply { return {200, "", 0, {}}; };
  auto res = fetcher.fetch(kTrackUri, "tok", "", [] { return true; });
  assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Ok);
  assert(res.offers.empty());
  assert(!res.fileNormalization.has_value());
  assert(!res.albumNormalization.has_value());
  assert(res.audioId.empty());

  // 2. 200 with a different extension_kind (kind 10, no AUDIO_FILES entry).
  const std::string otherKindBody =
      lpField(0x12, std::string("\x10\x0a", 2));
  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    return {200, otherKindBody, otherKindBody.size(), {}};
  };
  res = fetcher.fetch(kTrackUri, "tok", "", [] { return true; });
  assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Ok);
  assert(res.offers.empty());

  // 3. 200 with AUDIO_FILES entry for a different URI.
  const std::string otherUriEntity =
      lpField(0x12, "spotify:track:0000000000000000000000");
  const std::string otherUriBody = lpField(
      0x12, std::string("\x10\x05", 2) + lpField(0x1a, otherUriEntity));
  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    return {200, otherUriBody, otherUriBody.size(), {}};
  };
  res = fetcher.fetch(kTrackUri, "tok", "", [] { return true; });
  assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Ok);
  assert(res.offers.empty());

  // 4. 200 with AUDIO_FILES entry for our URI and an empty files list.
  const std::string emptyAny = lpField(
      0x0a,
      "type.googleapis.com/spotify.extendedmetadata.audiofiles."
      "AudioFilesExtensionResponse");
  const std::string okHeader = std::string("\x08\xc8\x01", 3);  // status 200
  const std::string emptyFilesEntity =
      lpField(0x0a, okHeader) + lpField(0x12, kTrackUri) +
      lpField(0x1a, emptyAny);
  const std::string emptyFilesBody = lpField(
      0x12, std::string("\x10\x05", 2) + lpField(0x1a, emptyFilesEntity));
  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    return {200, emptyFilesBody, emptyFilesBody.size(), {}};
  };
  res = fetcher.fetch(kTrackUri, "tok", "", [] { return true; });
  assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Ok);
  assert(res.offers.empty());
}

void testTruncatedAndGarbageBodies() {
  struct NullLogger : bell::AbstractLogger {
    void debug(std::string, int, std::string, const char*, ...) override {}
    void error(std::string, int, std::string, const char*, ...) override {}
    void info(std::string, int, std::string, const char*, ...) override {}
  };
  NullLogger quiet;
  auto* prevLogger = bell::bellGlobalLogger;
  bell::bellGlobalLogger = &quiet;

  const std::string golden =
      readBinaryFile("tests/extended-metadata-get-lucky.bin");
  auto ctx = makeCtx();
  cspot::AudioFilesFetcher fetcher(ctx);

  // every truncated prefix of the golden fixture must fail cleanly.
  for (std::size_t len = 1; len < golden.size(); ++len) {
    const std::string truncated = golden.substr(0, len);
    bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                    const bell::HTTPClient::Headers&,
                                    const std::vector<uint8_t>&)
        -> bell::HTTPClient::StubReply {
      return {200, truncated, truncated.size(), {}};
    };
    const auto res = fetcher.fetch(kTrackUri, "tok", "", [] { return true; });
    assert(fetcher.lastOutcome() ==
           cspot::AudioFilesFetcher::Outcome::Malformed);
    assert(res.offers.empty());
  }

  // garbage payloads: HTML, ASCII, zero bytes, unterminated varint, invalid
  // wire types, huge length varint overflow, and inner-truncated payload.
  const std::string innerTruncatedPayload =
      std::string("\x12\x03\x0d\x01\x02", 5);  // truncated fixed32 float
  const std::string innerTruncatedAny = lpField(0x12, innerTruncatedPayload);
  const std::string innerTruncatedEntity =
      lpField(0x12, kTrackUri) + lpField(0x1a, innerTruncatedAny);
  const std::string innerTruncatedBody = lpField(
      0x12, std::string("\x10\x05", 2) + lpField(0x1a, innerTruncatedEntity));

  const std::vector<std::string> garbageBodies = {
      "<html><body>502 Bad Gateway</body></html>",
      "not a protobuf reply at all",
      std::string("\x00\x00\x00\x00", 4),
      std::string("\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff", 11),
      std::string("\x0b\x01\x02", 3),  // wire type 3 (group)
      std::string("\x0e\x01\x02", 3),  // wire type 6
      std::string("\x12\xff\xff\xff\xff\xff\xff\xff\xff\x7f", 10),  // huge len
      innerTruncatedBody,
  };
  for (const std::string& bad : garbageBodies) {
    bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                    const bell::HTTPClient::Headers&,
                                    const std::vector<uint8_t>&)
        -> bell::HTTPClient::StubReply {
      return {200, bad, bad.size(), {}};
    };
    const auto res = fetcher.fetch(kTrackUri, "tok", "", [] { return true; });
    assert(fetcher.lastOutcome() ==
           cspot::AudioFilesFetcher::Outcome::Malformed);
    assert(res.offers.empty());
  }

  bell::bellGlobalLogger = prevLogger;
}

void testStatusesRetriesAndCancellation() {
  const std::string golden =
      readBinaryFile("tests/extended-metadata-get-lucky.bin");
  auto ctx = makeCtx();
  cspot::AudioFilesFetcher fetcher(ctx);

  // HTTP 404 fails once with Outcome::NotFound (no retry).
  int calls = 0;
  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    ++calls;
    return {404, "not found", 9, {}};
  };
  auto res = fetcher.fetch(kTrackUri, "tok", "ct", [] { return true; });
  assert(calls == 1);
  assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::NotFound);
  assert(res.offers.empty());

  // entity-level status_code 404 inside HTTP 200 -> Outcome::NotFound.
  const std::string notFoundHeader = std::string("\x08\x94\x03", 3);  // 404
  const std::string notFoundEntity =
      lpField(0x0a, notFoundHeader) + lpField(0x12, kTrackUri);
  const std::string notFoundBody = lpField(
      0x12, std::string("\x10\x05", 2) + lpField(0x1a, notFoundEntity));
  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    return {200, notFoundBody, notFoundBody.size(), {}};
  };
  res = fetcher.fetch(kTrackUri, "tok", "ct", [] { return true; });
  assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::NotFound);
  assert(res.offers.empty());

  // HTTP 403 fails once with Outcome::Network (no retry).
  calls = 0;
  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    ++calls;
    return {403, "forbidden", 9, {}};
  };
  res = fetcher.fetch(kTrackUri, "tok", "ct", [] { return true; });
  assert(calls == 1);
  assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Network);
  assert(res.offers.empty());

  // HTTP 503 retries once with the same task id.
  calls = 0;
  const auto before = Crypto::randomCalls;
  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    ++calls;
    if (calls == 1) {
      return {503, "busy", 4, {{"Retry-After", "1"}}};
    }
    return {200, golden, golden.size(), {}};
  };
  res = fetcher.fetch(kTrackUri, "tok", "ct", [] { return true; }, 1);
  assert(calls == 2);
  assert(Crypto::randomCalls == before + 1);
  assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Ok);
  assert(res.offers.size() == 5);

  // HTTP 429 on an uncached URI with maxRetries=0 fails without retrying.
  calls = 0;
  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    ++calls;
    return {429, "slow down", 9, {}};
  };
  const std::string otherUri = "spotify:track:0000000000000000000000";
  res = fetcher.fetch(otherUri, "tok", "ct", [] { return true; }, 0);
  assert(calls == 1);
  assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Network);
  assert(res.offers.empty());

  // alive() == false cancels even a cache hit.
  calls = 0;
  res = fetcher.fetch(kTrackUri, "tok", "ct", [] { return false; });
  assert(calls == 0);
  assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Network);

  // invalid inputs fail cleanly with Outcome::Malformed and zero HTTP calls.
  res = fetcher.fetch("", "tok", "ct", [] { return true; });
  assert(calls == 0);
  assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Malformed);
  res = fetcher.fetch(kTrackUri, "", "ct", [] { return true; });
  assert(calls == 0);
  assert(fetcher.lastOutcome() == cspot::AudioFilesFetcher::Outcome::Malformed);
}

}  // namespace

int main() {
  bell::setDefaultLogger();
  testGoldenGetLucky();
  testRevalidation();
  testCacheIsBounded();
  testEmptyCleanResults();
  testTruncatedAndGarbageBodies();
  testStatusesRetriesAndCancellation();
  std::puts("audio_files: ok");
  return 0;
}
