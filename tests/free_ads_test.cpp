// spot5 - Host unit tests for free-account preroll hardening:
//   - Context <-> EventPublisher weak_ptr lifetime (no ownership cycle/leak)
//   - RawCoreStream names both FLAC formats in the track-start event
//   - AdFetch tracking URL validation (SSRF/scheme/host/port/cap) & pod parsing
//   - PrerollPlayer::CancelToken ordering and Teardown no-downgrade invariant
//   - URLParser 2048-char query preservation under BELL_DISABLE_REGEX
//   - PrerollPlayer::consume A2 EndAd matrix (complete, replaced, teardown,
//     stalled-running, stalled-teardown) and low-priority/no-retry key fetch.
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "AccessKeyFetcher.h"
#include "AdFetch.h"
#include "BellLogger.h"
#include "CSpotContext.h"
#include "EventPublisher.h"
#include "HTTPClient.h"
#include "LoginBlob.h"
#include "MercurySession.h"
#include "PlayPlayKeyFetcher.h"
#include "PrerollPlayer.h"
#include "TimeProvider.h"
#include "URLParser.h"
#include "pb_decode.h"
#include "pb_encode.h"
#include "pplay/cvm.h"
#include "protobuf/event_sender.pb.h"
#include "protobuf/storage_resolve.pb.h"

// Minimal stand-ins for symbols referenced by Context/PrerollPlayer/EventPublisher
// without pulling in sockets, mbedTLS, or 47 MB playplay resources.
std::vector<uint8_t> bigNumAdd(std::vector<uint8_t> number, int) {
  return number;
}

namespace pplay {
std::unique_ptr<Cipher> Cipher::create(const uint8_t[kRecordSize],
                                       const CipherResources&) {
  return std::unique_ptr<Cipher>(new Cipher());
}
bool Cipher::decrypt(uint64_t, uint8_t*, size_t) { return true; }
}  // namespace pplay

namespace cspot {

TimeProvider::TimeProvider() = default;
unsigned long long TimeProvider::getSyncedTimestamp() { return 1700000000000ULL; }

AccessKeyFetcher::AccessKeyFetcher(std::shared_ptr<Context> ctx) : ctx(ctx) {}
std::string AccessKeyFetcher::getAccessKey() { return "test-access-token"; }
std::string AccessKeyFetcher::getClientToken() { return "test-client-token"; }

static int gLastMaxRetries = -1;
static bool gLastLowPriority = false;

PlayPlayKeyFetcher::PlayPlayKeyFetcher(std::shared_ptr<Context> ctx)
    : ctx(std::move(ctx)) {}

std::unique_ptr<pplay::Cipher> PlayPlayKeyFetcher::fetchCipher(
    const std::vector<uint8_t>& fileId, const std::string& accessKey,
    const std::string& /*clientToken*/, const std::function<bool()>& alive,
    int maxRetries, bool lowPriority,
    std::chrono::steady_clock::time_point) {
  gLastMaxRetries = maxRetries;
  gLastLowPriority = lowPriority;
  if (fileId.size() != 20 || accessKey.empty() || (alive && !alive())) {
    outcome = Outcome::Network;
    return {};
  }
  uint8_t dummyRecord[pplay::kRecordSize] = {};
  pplay::CipherResources dummyRes{};
  outcome = Outcome::Ok;
  return pplay::Cipher::create(dummyRecord, dummyRes);
}

}  // namespace cspot

namespace {

std::shared_ptr<cspot::Context> makeTestContext() {
  auto ctx = std::make_shared<cspot::Context>();
  ctx->timeProvider = std::make_shared<cspot::TimeProvider>();
  ctx->config.deviceId = "test-device-1234";
  ctx->config.clientId = "65b708073fc0480ea92a077233ca87bd";
  ctx->accessKeys = std::make_shared<cspot::AccessKeyFetcher>(ctx);
  ctx->eventPublisher = std::make_shared<cspot::EventPublisher>(ctx);
  return ctx;
}

std::string encodeStorageResolve(const std::vector<std::string>& urls) {
  StorageResolveResponse resp = StorageResolveResponse_init_zero;
  resp.result = StorageResolveResponse_Result_CDN;
  resp.cdnurl_count = static_cast<pb_size_t>(urls.size());
  resp.cdnurl = static_cast<char**>(std::calloc(urls.size(), sizeof(char*)));
  for (size_t i = 0; i < urls.size(); ++i) {
    resp.cdnurl[i] = static_cast<char*>(std::malloc(urls[i].size() + 1));
    std::memcpy(resp.cdnurl[i], urls[i].c_str(), urls[i].size() + 1);
  }
  size_t sz = 0;
  assert(pb_get_encoded_size(&sz, StorageResolveResponse_fields, &resp));
  std::string out(sz, '\0');
  pb_ostream_t stream = pb_ostream_from_buffer(
      reinterpret_cast<pb_byte_t*>(out.data()), out.size());
  assert(pb_encode(&stream, StorageResolveResponse_fields, &resp));
  out.resize(stream.bytes_written);
  pb_release(StorageResolveResponse_fields, &resp);
  return out;
}

struct CapturedEndAd {
  bool valid = false;
  int64_t msPlayed = -1;
  bool skipped = false;
  size_t fileIdLen = 0;
  size_t songIdLen = 0;
};

CapturedEndAd decodeEndAdRequest(const std::vector<uint8_t>& body) {
  CapturedEndAd out;
  PublishEventsRequest req = PublishEventsRequest_init_zero;
  pb_istream_t stream = pb_istream_from_buffer(body.data(), body.size());
  if (!pb_decode(&stream, PublishEventsRequest_fields, &req)) {
    return out;
  }
  if (req.event_count == 1 &&
      std::strcmp(req.event[0].event_name, "EndAd") == 0) {
    for (pb_size_t i = 0; i < req.event[0].event_fragment_count; ++i) {
      const auto& frag = req.event[0].event_fragment[i];
      if (std::strcmp(frag.name, "message") == 0 && frag.data != nullptr) {
        EndAd msg = EndAd_init_zero;
        pb_istream_t ms = pb_istream_from_buffer(frag.data->bytes, frag.data->size);
        if (pb_decode(&ms, EndAd_fields, &msg)) {
          out.valid = true;
          out.msPlayed = msg.has_ms_played ? msg.ms_played : -1;
          out.skipped = msg.has_skipped ? msg.skipped : false;
          out.fileIdLen = msg.has_file_id ? msg.file_id.size : 0;
          out.songIdLen = msg.has_song_id ? msg.song_id.size : 0;
        }
      }
    }
  }
  pb_release(PublishEventsRequest_fields, &req);
  return out;
}

void testFlacTrackStart() {
  auto ctx = makeTestContext();
  cspot::EventPublisher::TrackEvent event;
  event.uri = "spotify:track:69kOkLUCkxIZYexIgSG8rq";
  std::string format;
  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>& body)
      -> bell::HTTPClient::StubReply {
    PublishEventsRequest req = PublishEventsRequest_init_zero;
    auto stream = pb_istream_from_buffer(body.data(), body.size());
    assert(pb_decode(&stream, PublishEventsRequest_fields, &req));
    assert(req.event_count == 1);
    const auto& envelope = req.event[0];
    assert(std::strcmp(envelope.event_name, "RawCoreStream") == 0);
    for (pb_size_t i = 0; i < envelope.event_fragment_count; ++i) {
      const auto& frag = envelope.event_fragment[i];
      if (std::strcmp(frag.name, "message") != 0) continue;
      assert(frag.data);
      RawCoreStream msg = RawCoreStream_init_zero;
      auto payload = pb_istream_from_buffer(frag.data->bytes, frag.data->size);
      assert(pb_decode(&payload, RawCoreStream_fields, &msg));
      assert(msg.has_audio_format);
      format = msg.audio_format;
    }
    pb_release(PublishEventsRequest_fields, &req);
    return {200, "", 0, {}};
  };
  event.fileFormat = AudioFormat_FLAC_FLAC;
  ctx->eventPublisher->publishTrackStart(event, "tok", "ct");
  assert(format == "FLAC_FLAC");
  event.fileFormat = AudioFormat_FLAC_FLAC_24BIT;
  ctx->eventPublisher->publishTrackStart(event, "tok", "ct");
  assert(format == "FLAC_FLAC_24BIT");
  bell::HTTPClient::handler = {};
}

void testContextNoCycle() {
  std::weak_ptr<cspot::Context> weakCtx;
  std::shared_ptr<cspot::EventPublisher> pub;
  {
    auto ctx = makeTestContext();
    weakCtx = ctx;
    pub = ctx->eventPublisher;
  }
  // EventPublisher and AccessKeyFetcher both hold weak_ptr<Context>, so
  // dropping ctx must destroy Context immediately even while `pub` is alive.
  assert(weakCtx.expired());
  // Publishing on an expired context is a safe no-op.
  cspot::EventPublisher::AdEvent ev;
  ev.msPlayed = 100;
  pub->publishEndAd(ev, "tok", "ct");
}

void testUrlParserLongQuery() {
  // Full 2048-char query payload (matching URLParser.cpp's %2048[^#] limit).
  const std::string longParam(2042, 'a');
  const std::string url =
      "https://aet.spotify.com/v2/t?p=" + longParam + "&z=1";
  assert(url.size() - url.find('?') - 1 == 2048);
  bell::URLParser parsed = bell::URLParser::parse(url);
  assert(parsed.schema == "https");
  assert(parsed.host == "aet.spotify.com");
  assert(parsed.port == 443);
  assert(parsed.path == "/v2/t?p=" + longParam + "&z=1");
}

void testCancelTokenOrdering() {
  using Reason = cspot::PrerollPlayer::CancelReason;
  cspot::PrerollPlayer::CancelToken tok;
  assert(!tok.isCancelled());
  assert(tok.cancelReason() == Reason::None);

  // cancel(None) is a no-op and never marks cancelled.
  tok.cancel(Reason::None);
  assert(!tok.isCancelled());
  assert(tok.cancelReason() == Reason::None);

  tok.cancel(Reason::Replaced);
  assert(tok.isCancelled());
  assert(tok.cancelReason() == Reason::Replaced);

  // None cannot downgrade Replaced.
  tok.cancel(Reason::None);
  assert(tok.cancelReason() == Reason::Replaced);

  // Teardown upgrades Replaced, and neither None nor Replaced can downgrade it.
  tok.cancel(Reason::Teardown);
  assert(tok.cancelReason() == Reason::Teardown);
  tok.cancel(Reason::Replaced);
  assert(tok.cancelReason() == Reason::Teardown);
  tok.cancel(Reason::None);
  assert(tok.cancelReason() == Reason::Teardown);
}

void testAdFetchValidationAndCap() {
  const std::string fileHex = "0123456789abcdef0123456789abcdef01234567";
  const std::string podJson = R"({
    "next_request": "30",
    "pod": {
      "stream": [
        {"dummy": true, "id": "aaaa", "audio": [{"mimetype": "audio/ogg", "media_file": ")" +
      fileHex + R"(", "duration_sec": 15}]},
        {"id": "bbbb", "audio": [{"mimetype": "audio/mpeg", "media_file": "https://cdn.example.com/a.mp3", "duration_sec": 15}]},
        {
          "id": "00112233445566778899aabbccddeeff",
          "metadata": {"advertiser": "Spot", "title": "House"},
          "audio": [
            {"mimetype": "audio/ogg", "media_file": ")" +
      fileHex + R"(", "duration_sec": 1},
            {"mimetype": "audio/mpeg", "media_file": "http://insecure.example.com/a.mp3", "duration_sec": 1}
          ],
          "tracking_events": {
            "started": [
              "http://aet.spotify.com/v2/t?bad=http",
              "https://127.0.0.1/elf",
              "https://127.1/elf",
              "https://0177.0.0.1/elf",
              "https://0x7f.0.0.1/elf",
              "https://[::1]/elf",
              "https://localhost/elf",
              "https://localhost.localdomain/elf",
              "https://ps5.local/elf",
              "https://router.home.arpa/elf",
              "https://api.internal/elf",
              "https://box.lan/elf",
              "https://-bad.example.com/elf",
              "https://aet.spotify.com@127.0.0.1/elf",
              "https://aet.spotify.com:9021/elf",
              "https://aet.spotify.com/t\r\nX-Inject:1",
              "https://aet.spotify.com:443/v2/t?ok=0",
              "https://aet.spotify.com/v2/t?ok=1",
              "https://aet.spotify.com/v2/t?ok=2",
              "https://aet.spotify.com/v2/t?ok=3",
              "https://aet.spotify.com/v2/t?ok=4",
              "https://aet.spotify.com/v2/t?ok=5",
              "https://aet.spotify.com/v2/t?ok=6",
              "https://aet.spotify.com/v2/t?ok=7",
              "https://aet.spotify.com/v2/t?ok=8",
              "https://aet.spotify.com/v2/t?ok=9"
            ],
            "ended": ["https://aet.spotify.com/v2/t?ev=ended"]
          }
        }
      ]
    }
  })";

  bell::HTTPClient::handler = [&](const std::string& method,
                                  const std::string& url,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&) {
    assert(method == "POST");
    assert(url == "https://spclient.wg.spotify.com/ad-logic/prefetch");
    return bell::HTTPClient::StubReply{200, podJson, podJson.size(), {}};
  };

  auto ctx = makeTestContext();
  cspot::AdFetch fetcher(ctx);
  cspot::AdFetch::State st;
  st.contextUri = "spotify:playlist:test";
  st.currentTrackUri = "spotify:track:test";
  const auto res = fetcher.fetch(st);
  assert(res.outcome == cspot::AdFetch::Outcome::Ok);
  assert(res.ad.has_value());
  assert(res.ad->id == "00112233445566778899aabbccddeeff");
  assert(res.ad->mp3Url.empty());  // http:// mp3 rejected
  assert(res.ad->trackingEvents.started.size() == 8);  // capped at 8 valid URLs
  for (const auto& u : res.ad->trackingEvents.started) {
    assert(u.find("?ok=") != std::string::npos);
  }
  assert(res.ad->trackingEvents.ended.size() == 1);

  // URLParser component length caps (512 path, 2048 query): exact limit passes,
  // +1 over the limit is rejected so signatures are never silently truncated.
  assert(cspot::AdFetch::isSafeHttpsUrl("https://aet.spotify.com/" +
                                        std::string(512, 'p')));
  assert(!cspot::AdFetch::isSafeHttpsUrl("https://aet.spotify.com/" +
                                         std::string(513, 'p')));
  assert(cspot::AdFetch::isSafeHttpsUrl("https://aet.spotify.com/v2/t?" +
                                        std::string(2048, 'q')));
  assert(!cspot::AdFetch::isSafeHttpsUrl("https://aet.spotify.com/v2/t?" +
                                         std::string(2049, 'q')));
}

struct ScenarioResult {
  int64_t consumedMs = 0;
  bool completed = false;
  std::vector<std::string> pixels;
  std::vector<CapturedEndAd> endAds;
  bool sawInsecureCdn = false;
};

ScenarioResult runPrerollScenario(
    const std::function<void(const std::string& url,
                             cspot::PrerollPlayer::CancelToken& token)>&
        onPixel,
    const std::function<bool(size_t cdnCallCount,
                             cspot::PrerollPlayer::CancelToken& token)>&
        onCdn = nullptr) {
  ScenarioResult out;
  const std::string fileHex = "0123456789abcdef0123456789abcdef01234567";
  const std::string podJson = R"({
    "pod": {
      "stream": [{
        "id": "00112233445566778899aabbccddeeff",
        "audio": [{"mimetype": "audio/ogg", "media_file": ")" +
      fileHex + R"(", "duration_sec": 1}],
        "tracking_events": {
          "started": ["https://aet.spotify.com/v2/t?ev=started"],
          "muted": ["https://aet.spotify.com/v2/t?ev=muted"],
          "first_quartile": [
            "https://aet.spotify.com/v2/t?ev=q1a",
            "https://aet.spotify.com/v2/t?ev=q1b"
          ],
          "midpoint": ["https://aet.spotify.com/v2/t?ev=mid"],
          "third_quartile": ["https://aet.spotify.com/v2/t?ev=q3"],
          "ended": ["https://aet.spotify.com/v2/t?ev=ended"]
        }
      }]
    }
  })";
  // Include an http:// and a loopback https:// URL before the valid CDN URL
  // to verify storage-resolve uses AdFetch::isSafeHttpsUrl filtering.
  const std::string srBytes = encodeStorageResolve(
      {"http://insecure.example.com/ad.ogg", "https://127.0.0.1/ad.ogg",
       "https://cdn.example.com/ad.ogg"});

  cspot::PrerollPlayer::CancelToken token;
  constexpr size_t kTotalAudioBytes = 128 * 1024;
  size_t cdnCalls = 0;

  bell::HTTPClient::handler = [&](const std::string& method,
                                  const std::string& url,
                                  const bell::HTTPClient::Headers& headers,
                                  const std::vector<uint8_t>& body)
      -> bell::HTTPClient::StubReply {
    if (url.find("/ad-logic/prefetch") != std::string::npos) {
      return {200, podJson, podJson.size(), {}};
    }
    if (url.find("/storage-resolve/") != std::string::npos) {
      return {200, srBytes, srBytes.size(), {}};
    }
    if (url.find("http://insecure.example.com") != std::string::npos ||
        url.find("https://127.0.0.1") != std::string::npos) {
      out.sawInsecureCdn = true;
      return {500, "", 0, {}};
    }
    if (url.find("https://cdn.example.com/ad.ogg") != std::string::npos) {
      ++cdnCalls;
      if (onCdn && !onCdn(cdnCalls, token)) {
        return {500, "", 0, {}};
      }
      std::string range;
      for (const auto& kv : headers) {
        if (kv.first == "Range") range = kv.second;
      }
      size_t len = 128;
      const size_t dash = range.find('-');
      if (dash == 0) {
        len = std::stoul(range.substr(1));
      } else if (dash != std::string::npos) {
        const size_t from = std::stoul(range.substr(0, dash));
        const size_t to = std::stoul(range.substr(dash + 1));
        const size_t clampedTo = std::min(to, kTotalAudioBytes - 1);
        len = clampedTo >= from ? clampedTo - from + 1 : 0;
      }
      return {206, std::string(len, 'O'), kTotalAudioBytes, {}};
    }
    if (url.find("https://aet.spotify.com/v2/t") != std::string::npos) {
      out.pixels.push_back(url);
      if (onPixel) onPixel(url, token);
      return {200, "", 0, {}};
    }
    if (url.find("/gabo-receiver-service/v3/events/") != std::string::npos) {
      assert(method == "POST");
      out.endAds.push_back(decodeEndAdRequest(body));
      return {200, "", 0, {}};
    }
    return {404, "", 0, {}};
  };

  auto ctx = makeTestContext();
  cspot::PrerollPlayer preroll(ctx);
  out.consumedMs = preroll.consume(
      "spotify:playlist:test", "spotify:track:test",
      [&token]() { return !token.isCancelled(); },
      [&token]() { return token.cancelReason(); }, &out.completed);
  return out;
}

void testPrerollMatrix() {
  using Reason = cspot::PrerollPlayer::CancelReason;

  // A. Full healthy completion.
  {
    auto res = runPrerollScenario(nullptr);
    assert(cspot::gLastMaxRetries == 0 && cspot::gLastLowPriority);
    assert(!res.sawInsecureCdn);
    assert(res.completed);
    assert(res.consumedMs == 1000);
    assert(res.pixels.size() == 7);  // started, muted, q1a, q1b, mid, q3, ended
    assert(res.pixels.back().find("ev=ended") != std::string::npos);
    assert(res.endAds.size() == 1);
    assert(res.endAds[0].valid);
    assert(!res.endAds[0].skipped);
    assert(res.endAds[0].msPlayed == 1000);
    assert(res.endAds[0].fileIdLen == 20);
    assert(res.endAds[0].songIdLen == 16);
  }

  // B. Replaced mid-ad -> partial skipped EndAd published, no ended pixel,
  //    remaining pixel in q1 list suppressed by alive() check.
  {
    auto res = runPrerollScenario([](const std::string& url, auto& token) {
      if (url.find("ev=q1a") != std::string::npos) {
        token.cancel(Reason::Replaced);
      }
    });
    assert(!res.completed);
    assert(res.endAds.size() == 1);
    assert(res.endAds[0].valid);
    assert(res.endAds[0].skipped);
    assert(res.endAds[0].msPlayed > 0 && res.endAds[0].msPlayed < 1000);
    for (const auto& p : res.pixels) {
      assert(p.find("ev=q1b") == std::string::npos);
      assert(p.find("ev=ended") == std::string::npos);
    }
  }

  // C. Teardown mid-ad -> NO EndAd published.
  {
    auto res = runPrerollScenario([](const std::string& url, auto& token) {
      if (url.find("ev=q1a") != std::string::npos) {
        token.cancel(Reason::Teardown);
      }
    });
    assert(!res.completed);
    assert(res.endAds.empty());
    for (const auto& p : res.pixels) {
      assert(p.find("ev=q1b") == std::string::npos);
      assert(p.find("ev=ended") == std::string::npos);
    }
  }

  // D. Stalled pixel past durationMs + tail grace -> NOT falsely complete,
  //    no further quartiles/ended pixels, truthful partial skipped EndAd
  //    (since reason != Teardown).
  {
    auto res = runPrerollScenario([](const std::string& url, auto&) {
      if (url.find("ev=q1a") != std::string::npos) {
        std::this_thread::sleep_for(std::chrono::milliseconds(3000));
      }
    });
    assert(!res.completed);
    assert(res.endAds.size() == 1);
    assert(res.endAds[0].valid);
    assert(res.endAds[0].skipped);
    assert(res.endAds[0].msPlayed > 0 && res.endAds[0].msPlayed < 500);
    for (const auto& p : res.pixels) {
      assert(p.find("ev=mid") == std::string::npos);
      assert(p.find("ev=q3") == std::string::npos);
      assert(p.find("ev=ended") == std::string::npos);
    }
  }

  // E. Stalled AND torn down -> NOT complete, NO EndAd published.
  {
    auto res = runPrerollScenario([](const std::string& url, auto& token) {
      if (url.find("ev=q1a") != std::string::npos) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1100));
        token.cancel(Reason::Teardown);
      }
    });
    assert(!res.completed);
    assert(res.endAds.empty());
  }

  // F. Teardown during q3 pixel right at/past durationMs -> must NOT latch
  //    completed=true and must NOT publish EndAd.
  {
    auto res = runPrerollScenario([](const std::string& url, auto& token) {
      if (url.find("ev=q3") != std::string::npos) {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        token.cancel(Reason::Teardown);
      }
    });
    assert(!res.completed);
    assert(res.endAds.empty());
    for (const auto& p : res.pixels) {
      assert(p.find("ev=ended") == std::string::npos);
    }
  }

  // G. Mid-stream CDN error after openStream() (calls 1=header, 2=footer,
  //    3+=chunk fails) -> NOT complete, truthful partial skipped EndAd.
  {
    auto res = runPrerollScenario(
        nullptr, [](size_t cdnCalls, auto&) { return cdnCalls <= 2; });
    assert(!res.completed);
    assert(res.endAds.size() == 1);
    assert(res.endAds[0].valid);
    assert(res.endAds[0].skipped);
    assert(res.endAds[0].msPlayed < 1000);
    for (const auto& p : res.pixels) {
      assert(p.find("ev=ended") == std::string::npos);
    }
  }

  // H. Overdue blocking final read crossing durationMs + kTailGraceMs ->
  //    re-measured clock classifies it incomplete, not complete.
  {
    auto res = runPrerollScenario(
        nullptr, [](size_t cdnCalls, auto&) {
          if (cdnCalls == 3) {
            std::this_thread::sleep_for(std::chrono::milliseconds(3200));
          }
          return true;
        });
    assert(!res.completed);
    assert(res.endAds.size() == 1);
    assert(res.endAds[0].valid);
    assert(res.endAds[0].skipped);
    for (const auto& p : res.pixels) {
      assert(p.find("ev=ended") == std::string::npos);
    }
  }
}

}  // namespace

int main() {
  bell::setDefaultLogger();
  testContextNoCycle();
  testFlacTrackStart();
  testUrlParserLongQuery();
  testCancelTokenOrdering();
  testAdFetchValidationAndCap();
  testPrerollMatrix();
  std::puts("free_ads: ok");
  return 0;
}
