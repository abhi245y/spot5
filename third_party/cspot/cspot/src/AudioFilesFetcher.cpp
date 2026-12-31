#include "AudioFilesFetcher.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "BellUtils.h"
#include "CSpotContext.h"
#include "ConstantParameters.h"
#include "Crypto.h"
#include "HTTPClient.h"
#include "Logger.h"
#include "TimeProvider.h"

using namespace cspot;

namespace {
constexpr const char* kExtendedMetadataUrl =
    "https://spclient.wg.spotify.com/extended-metadata/v0/extended-metadata";

// bounded retries on transient statuses (429 / 5xx).
constexpr int kDefaultRetryWaitMs = 1000;
constexpr int kMaxRetryWaitMs = 8000;
constexpr int kRetryBudgetMs = 10000;

// BatchedEntityRequest -> EntityRequest -> ExtensionQuery field tags.
constexpr uint8_t kTagHeader = 0x0a;
constexpr uint8_t kTagCountry = 0x0a;
constexpr uint8_t kTagCatalogue = 0x12;
constexpr uint8_t kTagTaskId = 0x1a;
constexpr uint8_t kTagEntityRequest = 0x12;  // field 2, length-delimited
constexpr uint8_t kTagEntityUri = 0x0a;      // field 1, length-delimited
constexpr uint8_t kTagQuery = 0x12;          // field 2, length-delimited
constexpr uint8_t kTagExtensionKind = 0x08;  // field 1, varint
constexpr uint8_t kTagEtag = 0x12;
constexpr uint64_t kExtensionKindAudioFiles = 5;

constexpr std::string_view kAudioFilesTypeSuffix =
    "AudioFilesExtensionResponse";

bool isRetryableStatus(int status) {
  return status == 429 || (status >= 500 && status < 600);
}

// days since 1970-01-01 in the gregorian calendar.
int64_t daysFromCivil(int64_t year, unsigned month, unsigned day) {
  year -= month <= 2 ? 1 : 0;
  const int64_t era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned mp = month > 2 ? month - 3 : month + 9;
  const unsigned doy = (153 * mp + 2) / 5 + day - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

// parses Retry-After (integer seconds or IMF-fixdate) into milliseconds,
// capped at kMaxRetryWaitMs; returns 0 when absent, invalid, or non-positive.
int parseRetryAfterMs(std::string_view value, uint64_t nowSeconds) {
  while (!value.empty() &&
         (value.front() == ' ' || value.front() == '\t' ||
          value.front() == '\r' || value.front() == '\n')) {
    value.remove_prefix(1);
  }
  while (!value.empty() &&
         (value.back() == ' ' || value.back() == '\t' ||
          value.back() == '\r' || value.back() == '\n')) {
    value.remove_suffix(1);
  }
  if (value.empty()) {
    return 0;
  }

  // delay-seconds form (e.g. "3").
  bool allDigits = true;
  int64_t seconds = 0;
  for (char c : value) {
    if (c < '0' || c > '9') {
      allDigits = false;
      break;
    }
    if (seconds < kMaxRetryWaitMs / 1000) {
      seconds = seconds * 10 + (c - '0');
    }
  }
  if (allDigits) {
    if (seconds <= 0) return 0;
    return static_cast<int>(
        std::min<int64_t>(seconds * 1000, kMaxRetryWaitMs));
  }

  if (nowSeconds == 0) {
    return 0;
  }

  // HTTP-date form (IMF-fixdate, e.g. "Wed, 21 Oct 2015 07:28:00 GMT").
  std::string text(value);
  int day = 0, year = 0, hour = 0, minute = 0, second = 0;
  char mon[4] = {};
  char tz[4] = {};
  if (std::sscanf(text.c_str(), "%*[^,], %d %3s %d %d:%d:%d %3s", &day, mon,
                  &year, &hour, &minute, &second, tz) != 7) {
    return 0;
  }
  if (std::strcmp(tz, "GMT") != 0 && std::strcmp(tz, "UTC") != 0) {
    return 0;
  }
  static constexpr const char* kMonths[12] = {
      "Jan", "Feb", "Mar", "Apr", "May", "Jun",
      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  unsigned month = 0;
  for (unsigned i = 0; i < 12; ++i) {
    if (std::strcmp(mon, kMonths[i]) == 0) {
      month = i + 1;
      break;
    }
  }
  if (month == 0 || year < 1970 || year > 9999 || day < 1 || day > 31 ||
      hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 ||
      second > 60) {
    return 0;
  }
  const int64_t targetSeconds =
      daysFromCivil(year, month, static_cast<unsigned>(day)) * 86400 +
      static_cast<int64_t>(hour) * 3600 +
      static_cast<int64_t>(minute) * 60 + second;
  const int64_t now = static_cast<int64_t>(nowSeconds);
  if (targetSeconds <= now) {
    return 0;
  }
  const int64_t deltaSeconds = targetSeconds - now;
  if (deltaSeconds >= kMaxRetryWaitMs / 1000) {
    return kMaxRetryWaitMs;
  }
  return static_cast<int>(deltaSeconds * 1000);
}

void putVarint(std::vector<uint8_t>& out, uint64_t value) {
  while (value & ~static_cast<uint64_t>(0x7f)) {
    out.push_back(static_cast<uint8_t>((value & 0x7f) | 0x80));
    value >>= 7;
  }
  out.push_back(static_cast<uint8_t>(value));
}

void putLengthDelimited(std::vector<uint8_t>& out, uint8_t tag,
                        const uint8_t* data, std::size_t len) {
  out.push_back(tag);
  putVarint(out, len);
  out.insert(out.end(), data, data + len);
}

void putString(std::vector<uint8_t>& out, uint8_t tag, std::string_view value) {
  if (!value.empty()) {
    putLengthDelimited(out, tag, reinterpret_cast<const uint8_t*>(value.data()),
                       value.size());
  }
}

// builds a BatchedEntityRequest asking for extension_kind = AUDIO_FILES (5)
// for a single track URI. omit country and catalogue until the AP sends them.
std::vector<uint8_t> buildRequest(Context* ctx, const std::string& trackUri,
                                  const std::string& etag) {
  std::vector<uint8_t> header;
  if (ctx) {
    putString(header, kTagCountry, ctx->country());
    if (ctx->session) {
      putString(header, kTagCatalogue, ctx->session->getCatalogue());
    }
  }
  const auto taskId = Crypto().generateVectorWithRandomData(16);
  putLengthDelimited(header, kTagTaskId, taskId.data(), taskId.size());

  std::vector<uint8_t> extQuery;
  extQuery.push_back(kTagExtensionKind);
  putVarint(extQuery, kExtensionKindAudioFiles);
  putString(extQuery, kTagEtag, etag);

  std::vector<uint8_t> entity;
  putString(entity, kTagEntityUri, trackUri);
  putLengthDelimited(entity, kTagQuery, extQuery.data(), extQuery.size());

  std::vector<uint8_t> body;
  putLengthDelimited(body, kTagHeader, header.data(), header.size());
  putLengthDelimited(body, kTagEntityRequest, entity.data(), entity.size());
  return body;
}

// minimal strict protobuf wire reader; returns false on any truncation,
// overflow, illegal field number, or unsupported wire type.
struct Wire {
  const uint8_t* p;
  std::size_t n;
  std::size_t pos = 0;

  Wire(const void* data, std::size_t size)
      : p(static_cast<const uint8_t*>(data)), n(size) {}
  explicit Wire(const std::vector<uint8_t>& v) : p(v.data()), n(v.size()) {}
  explicit Wire(std::string_view v)
      : p(reinterpret_cast<const uint8_t*>(v.data())), n(v.size()) {}

  bool eof() const { return pos == n; }

  bool varint(uint64_t& out) {
    uint64_t value = 0;
    for (int shift = 0; pos < n && shift < 64; shift += 7) {
      const uint8_t b = p[pos++];
      if (shift == 63 && (b & 0xfe) != 0) {
        return false;
      }
      value |= static_cast<uint64_t>(b & 0x7f) << shift;
      if ((b & 0x80) == 0) {
        out = value;
        return true;
      }
    }
    return false;
  }

  bool tag(uint32_t& field, uint32_t& type) {
    uint64_t t = 0;
    if (!varint(t)) {
      return false;
    }
    const uint64_t f = t >> 3;
    const uint32_t wt = static_cast<uint32_t>(t & 7);
    if (f == 0 || f > 0x1fffffffULL) {
      return false;
    }
    if (wt != 0 && wt != 1 && wt != 2 && wt != 5) {
      return false;
    }
    field = static_cast<uint32_t>(f);
    type = wt;
    return true;
  }

  bool lengthDelimited(std::string_view& out) {
    uint64_t len = 0;
    if (!varint(len) || len > n - pos) {
      return false;
    }
    out = std::string_view(reinterpret_cast<const char*>(p + pos),
                           static_cast<std::size_t>(len));
    pos += static_cast<std::size_t>(len);
    return true;
  }

  bool fixed32(uint32_t& out) {
    if (4 > n - pos) {
      return false;
    }
    out = static_cast<uint32_t>(p[pos]) |
          (static_cast<uint32_t>(p[pos + 1]) << 8) |
          (static_cast<uint32_t>(p[pos + 2]) << 16) |
          (static_cast<uint32_t>(p[pos + 3]) << 24);
    pos += 4;
    return true;
  }

  bool fixedFloat(float& out) {
    uint32_t bits = 0;
    if (!fixed32(bits)) {
      return false;
    }
    std::memcpy(&out, &bits, sizeof(out));
    return true;
  }

  bool skip(uint32_t type) {
    uint64_t v = 0;
    std::string_view s;
    uint32_t f32 = 0;
    switch (type) {
      case 0:
        return varint(v);
      case 1:
        if (8 > n - pos) {
          return false;
        }
        pos += 8;
        return true;
      case 2:
        return lengthDelimited(s);
      case 5:
        return fixed32(f32);
      default:
        return false;
    }
  }
};

bool endsWith(std::string_view text, std::string_view suffix) {
  return text.size() >= suffix.size() &&
         text.substr(text.size() - suffix.size()) == suffix;
}

bool parseNormalization(std::string_view bytes,
                        AudioFilesFetcher::NormalizationParams& out) {
  Wire w(bytes);
  while (!w.eof()) {
    uint32_t f = 0, t = 0;
    if (!w.tag(f, t)) return false;
    if (f == 1 && t == 5) {
      if (!w.fixedFloat(out.loudnessDb)) return false;
    } else if (f == 2 && t == 5) {
      if (!w.fixedFloat(out.truePeakDb)) return false;
    } else {
      if (!w.skip(t)) return false;
    }
  }
  return true;
}

bool parseAudioFile(std::string_view bytes, AudioFilesFetcher::Offer& offer,
                    bool& hasFormat) {
  Wire w(bytes);
  while (!w.eof()) {
    uint32_t f = 0, t = 0;
    if (!w.tag(f, t)) return false;
    if (f == 1 && t == 2) {  // file_id
      std::string_view id;
      if (!w.lengthDelimited(id)) return false;
      offer.fileId.assign(reinterpret_cast<const uint8_t*>(id.data()),
                          reinterpret_cast<const uint8_t*>(id.data()) +
                              id.size());
    } else if (f == 2 && t == 0) {  // format
      uint64_t v = 0;
      if (!w.varint(v)) return false;
      offer.format = static_cast<int>(v);
      hasFormat = true;
    } else {
      if (!w.skip(t)) return false;
    }
  }
  return true;
}

bool parseExtendedAudioFile(std::string_view bytes,
                            AudioFilesFetcher::Offer& offer, bool& hasFormat) {
  Wire w(bytes);
  while (!w.eof()) {
    uint32_t f = 0, t = 0;
    if (!w.tag(f, t)) return false;
    if (f == 1 && t == 2) {  // metadata.AudioFile
      std::string_view af;
      if (!w.lengthDelimited(af)) return false;
      if (!parseAudioFile(af, offer, hasFormat)) return false;
    } else if (f == 4 && t == 0) {  // average_bitrate
      uint64_t v = 0;
      if (!w.varint(v)) return false;
      offer.averageBitrate = static_cast<long long>(v);
    } else {
      if (!w.skip(t)) return false;
    }
  }
  return true;
}

bool parseAudioFilesPayload(std::string_view bytes,
                            AudioFilesFetcher::Result& out) {
  Wire w(bytes);
  while (!w.eof()) {
    uint32_t f = 0, t = 0;
    if (!w.tag(f, t)) return false;
    if (f == 1 && t == 2) {  // repeated ExtendedAudioFile files
      std::string_view eaf;
      if (!w.lengthDelimited(eaf)) return false;
      AudioFilesFetcher::Offer offer;
      bool hasFormat = false;
      if (!parseExtendedAudioFile(eaf, offer, hasFormat)) return false;
      if (offer.fileId.size() == 20 && hasFormat) {
        out.offers.push_back(std::move(offer));
      }
    } else if (f == 2 && t == 2) {  // default_file_normalization_params
      std::string_view np;
      if (!w.lengthDelimited(np)) return false;
      AudioFilesFetcher::NormalizationParams params;
      if (!parseNormalization(np, params)) return false;
      out.fileNormalization = params;
    } else if (f == 3 && t == 2) {  // default_album_normalization_params
      std::string_view np;
      if (!w.lengthDelimited(np)) return false;
      AudioFilesFetcher::NormalizationParams params;
      if (!parseNormalization(np, params)) return false;
      out.albumNormalization = params;
    } else if (f == 4 && t == 2) {  // audio_id
      std::string_view aid;
      if (!w.lengthDelimited(aid)) return false;
      out.audioId.assign(reinterpret_cast<const uint8_t*>(aid.data()),
                         reinterpret_cast<const uint8_t*>(aid.data()) +
                             aid.size());
    } else {
      if (!w.skip(t)) return false;
    }
  }
  return true;
}

// spot5: the ttl belongs to the AUDIO_FILES array, the etag to the matching
// track. keep both tied to the entity whose offers we decoded.
struct ReplyHeader {
  uint64_t statusCode = 0;
  std::string_view etag;
  std::chrono::seconds ttl{0};
};

bool parseEntityExtensionData(std::string_view bytes,
                              const std::string& trackUri,
                              AudioFilesFetcher::Result& out,
                              ReplyHeader& header) {
  Wire w(bytes);
  std::string_view uriSeen;
  std::string_view typeUrl;
  std::string_view anyValue;
  std::string_view etag;
  uint64_t statusCode = 200;

  while (!w.eof()) {
    uint32_t f = 0, t = 0;
    if (!w.tag(f, t)) return false;
    if (f == 1 && t == 2) {  // EntityExtensionDataHeader
      std::string_view hdr;
      if (!w.lengthDelimited(hdr)) return false;
      Wire hw(hdr);
      while (!hw.eof()) {
        uint32_t hf = 0, ht = 0;
        if (!hw.tag(hf, ht)) return false;
        if (hf == 1 && ht == 0) {  // status_code
          if (!hw.varint(statusCode)) return false;
        } else if (hf == 2 && ht == 2) {  // etag
          if (!hw.lengthDelimited(etag)) return false;
        } else {
          if (!hw.skip(ht)) return false;
        }
      }
    } else if (f == 2 && t == 2) {  // entity_uri
      if (!w.lengthDelimited(uriSeen)) return false;
    } else if (f == 3 && t == 2) {  // google.protobuf.Any
      std::string_view anyMsg;
      if (!w.lengthDelimited(anyMsg)) return false;
      Wire aw(anyMsg);
      while (!aw.eof()) {
        uint32_t af = 0, at = 0;
        if (!aw.tag(af, at)) return false;
        if (af == 1 && at == 2) {  // type_url
          if (!aw.lengthDelimited(typeUrl)) return false;
        } else if (af == 2 && at == 2) {  // value
          if (!aw.lengthDelimited(anyValue)) return false;
        } else {
          if (!aw.skip(at)) return false;
        }
      }
    } else {
      if (!w.skip(t)) return false;
    }
  }

  if (!trackUri.empty() && !uriSeen.empty() && uriSeen != trackUri) {
    return true;
  }
  header.statusCode = statusCode;
  header.etag = etag;
  if (anyValue.empty()) {
    return true;
  }
  if (!typeUrl.empty() && !endsWith(typeUrl, kAudioFilesTypeSuffix)) {
    return false;
  }
  return parseAudioFilesPayload(anyValue, out);
}

bool parseEntityArray(std::string_view bytes, const std::string& trackUri,
                      AudioFilesFetcher::Result& out, ReplyHeader& header) {
  Wire w(bytes);
  uint64_t kind = 0;
  bool hasKind = false;
  uint64_t ttl = 0;
  std::vector<std::string_view> entities;

  while (!w.eof()) {
    uint32_t f = 0, t = 0;
    if (!w.tag(f, t)) return false;
    if (f == 1 && t == 2) {  // EntityExtensionDataArrayHeader
      std::string_view hdr;
      if (!w.lengthDelimited(hdr)) return false;
      Wire hw(hdr);
      while (!hw.eof()) {
        uint32_t hf = 0, ht = 0;
        if (!hw.tag(hf, ht)) return false;
        if (hf == 2 && ht == 0) {  // cache_ttl_in_seconds (int64)
          if (!hw.varint(ttl)) return false;
        } else if (!hw.skip(ht)) {
          return false;
        }
      }
    } else if (f == 2 && t == 0) {  // extension_kind
      if (!w.varint(kind)) return false;
      hasKind = true;
    } else if (f == 3 && t == 2) {  // repeated EntityExtensionData
      std::string_view ed;
      if (!w.lengthDelimited(ed)) return false;
      entities.push_back(ed);
    } else {
      if (!w.skip(t)) return false;
    }
  }

  if (hasKind && kind == kExtensionKindAudioFiles) {
    ReplyHeader arrayHeader;
    if (ttl <= INT64_MAX) arrayHeader.ttl = std::chrono::seconds(ttl);
    for (std::string_view ed : entities) {
      if (!parseEntityExtensionData(ed, trackUri, out, arrayHeader)) {
        return false;
      }
    }
    if (arrayHeader.statusCode) header = arrayHeader;
  }
  return true;
}

bool parseResponse(const std::vector<uint8_t>& body,
                   const std::string& trackUri, AudioFilesFetcher::Result& out,
                   ReplyHeader& header) {
  Wire w(body);
  while (!w.eof()) {
    uint32_t f = 0, t = 0;
    if (!w.tag(f, t)) return false;
    if (f == 2 && t == 2) {  // repeated EntityExtensionDataArray
      std::string_view arr;
      if (!w.lengthDelimited(arr)) return false;
      if (!parseEntityArray(arr, trackUri, out, header)) {
        return false;
      }
    } else {
      if (!w.skip(t)) return false;
    }
  }
  return true;
}
}  // namespace

AudioFilesFetcher::AudioFilesFetcher(std::shared_ptr<Context> ctx)
    : ctx(std::move(ctx)) {}

const char* AudioFilesFetcher::outcomeName(Outcome value) {
  switch (value) {
    case Outcome::Ok:
      return "Ok";
    case Outcome::NotFound:
      return "NotFound";
    case Outcome::Network:
      return "Network";
    case Outcome::Malformed:
      return "Malformed";
  }
  return "Unknown";
}

AudioFilesFetcher::Result AudioFilesFetcher::fetch(
    const std::string& trackUri, const std::string& accessKey,
    const std::string& clientToken, const std::function<bool()>& alive,
    int maxRetries, std::vector<uint8_t>* rawBodyOut,
    std::chrono::steady_clock::time_point deadline) {
  if (rawBodyOut) {
    rawBodyOut->clear();
  }
  if (trackUri.empty() || accessKey.empty()) {
    outcome = Outcome::Malformed;
    return {};
  }
  if (alive && !alive()) {
    outcome = Outcome::Network;
    return {};
  }

  using Clock = std::chrono::steady_clock;
  std::string etag;
  {
    std::scoped_lock lock(ctx->offersCacheMutex);
    const auto it = ctx->offersCache.find(trackUri);
    if (it != ctx->offersCache.end()) {
      const auto& entry = it->second;
      const auto age = std::chrono::duration_cast<std::chrono::seconds>(
          Clock::now() - entry.storedAt);
      if (age < entry.ttl) {
        outcome = Outcome::Ok;
        return entry.result;
      }
      etag = entry.etag;
    }
  }

  const int effectiveMaxRetries = std::max(0, maxRetries);

  bell::HTTPClient::Headers headers = {
      {"Authorization", "Bearer " + accessKey},
      {"Content-Type", "application/x-protobuf"},
      {"Accept", "application/x-protobuf"},
      {"User-Agent", cspot::userAgent},
      {"App-Platform", cspot::linuxSystemName},
      {"Spotify-App-Version", std::to_string(cspot::appVersionCode)},
  };
  if (!clientToken.empty()) {
    headers.push_back({"Client-Token", clientToken});
  }

  // retries belong to the same task. a later revalidation gets a new id.
  const auto body = buildRequest(ctx.get(), trackUri, etag);
  std::vector<uint8_t> reply;
  const auto budgetStart = std::chrono::steady_clock::now();
  for (int attempt = 0; attempt <= effectiveMaxRetries; ++attempt) {
    if (attempt > 0 && alive && !alive()) {
      CSPOT_LOG(info, "extended-metadata audio-files request cancelled");
      outcome = Outcome::Network;
      return {};
    }

    int status = 0;
    int waitMs = 0;
    bool retry = false;
    try {
      auto response = bell::HTTPClient::post(kExtendedMetadataUrl, headers,
                                             body, deadline);
      status = response->statusCode();
      if (status == 200) {
        reply = response->bytes();
        break;
      }
      if (attempt < effectiveMaxRetries && isRetryableStatus(status)) {
        const uint64_t nowSeconds =
            (ctx && ctx->timeProvider)
                ? static_cast<uint64_t>(
                      ctx->timeProvider->getSyncedTimestamp()) /
                      1000
                : 0;
        const int retryAfterMs =
            parseRetryAfterMs(response->header("retry-after"), nowSeconds);
        const int fallbackMs = kDefaultRetryWaitMs << attempt;
        waitMs = std::min(retryAfterMs > 0 ? retryAfterMs : fallbackMs,
                          kMaxRetryWaitMs);
        retry = true;
      } else {
        // log HTTP status and response size only; keep raw response bytes out
        // of console logs.
        const auto text = response->body();
        CSPOT_LOG(info,
                  "extended-metadata audio-files failed: HTTP %d (%zu bytes)",
                  status, text.size());
        outcome = status == 404 ? Outcome::NotFound : Outcome::Network;
        return {};
      }
    } catch (const std::exception& e) {
      CSPOT_LOG(error, "extended-metadata audio-files errored: %s", e.what());
      outcome = Outcome::Network;
      return {};
    }

    if (retry) {
      const int budgetLeftMs =
          kRetryBudgetMs -
          static_cast<int>(
              std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - budgetStart)
                  .count());
      if (budgetLeftMs <= 0) {
        CSPOT_LOG(info,
                  "extended-metadata audio-files: %d ms retry budget "
                  "exhausted, giving up",
                  kRetryBudgetMs);
        outcome = Outcome::Network;
        return {};
      }
      waitMs = std::min(waitMs, budgetLeftMs);
      CSPOT_LOG(info,
                "extended-metadata audio-files returned HTTP %d, retrying in "
                "%d ms (%d/%d)",
                status, waitMs, attempt + 1, effectiveMaxRetries);
      int sleptMs = 0;
      while (sleptMs < waitMs) {
        if (alive && !alive()) {
          CSPOT_LOG(info,
                    "extended-metadata audio-files cancelled while waiting");
          outcome = Outcome::Network;
          return {};
        }
        const int sliceMs = std::min(100, waitMs - sleptMs);
        BELL_SLEEP_MS(sliceMs);
        sleptMs += sliceMs;
      }
    }
  }

  if (rawBodyOut) {
    *rawBodyOut = reply;
  }

  Result result;
  ReplyHeader header;
  if (!parseResponse(reply, trackUri, result, header)) {
    CSPOT_LOG(error,
              "extended-metadata audio-files reply is malformed (%zu bytes)",
              reply.size());
    outcome = Outcome::Malformed;
    return {};
  }
  // spot5: a transient error inside a 200 batch is not an empty offer list.
  if (header.statusCode && header.statusCode != 200 && header.statusCode != 304) {
    outcome = header.statusCode == 404 ? Outcome::NotFound : Outcome::Network;
    return {};
  }

  // spot5: a 304 inside the batch renews the cached offers. never reuse an
  // expired result on a failed request or a different entity's response.
  if (header.statusCode == 304 || header.statusCode == 200) {
    std::scoped_lock lock(ctx->offersCacheMutex);
    if (header.statusCode == 304) {
      const auto it = ctx->offersCache.find(trackUri);
      if (etag.empty() || it == ctx->offersCache.end() ||
          it->second.etag != etag) {
        outcome = Outcome::Malformed;
        return {};
      }
      result = it->second.result;
      if (header.etag.empty()) header.etag = etag;
    }
    if (header.ttl.count() > 0 || !header.etag.empty()) {
      // Bounded, or a day of background play would keep every track.
      auto& cache = ctx->offersCache;
      if (cache.size() >= kMaxCachedOffers && !cache.count(trackUri)) {
        cache.erase(std::min_element(
            cache.begin(), cache.end(), [](const auto& a, const auto& b) {
              return a.second.storedAt < b.second.storedAt;
            }));
      }
      cache[trackUri] = {result, std::string(header.etag),
                                    Clock::now(), header.ttl};
    } else {
      ctx->offersCache.erase(trackUri);
    }
  }

  outcome = Outcome::Ok;
  return result;
}
