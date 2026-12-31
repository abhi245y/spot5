// poc_main.cpp - the one-track proof for the PlayPlay key path.
//
// Logs in with Spot5's stored credentials, queues a single track through
// cspot's own TrackQueue (so the PlayPlay-first wiring in processTrack is
// what runs), waits for the track to become READY, then reads and decrypts
// the first bytes from the CDN and checks for the OGG magic.
//
//   poc [creds.json] [track-uri] [x509-bundle] [client-id]
//
// Research mode (--dump-context): after auth, one GET of
// context-resolve/v1/{uri} (the browser's queue call) with the body saved
// to --out and a summary printed - what a free account's queue looks like
// on the wire, ads included.
//
//   poc --dump-context [--out file] [creds.json] [playlist-uri] [bundle]
//
// Research mode (--ad): after auth, prove the preroll path end to end -
// fetch one ad through AdFetch, verify its ogg through the license path and
// CDNAudioFile, fire the measurement pixels, and consume it through
// PrerollPlayer (what the player's gate calls).
//
//   poc --ad [creds.json] [track-or-playlist-uri] [bundle] [client-id]
//
// Research mode (--profile): after auth, the two requests of the user's own
// page (service/browser: fetch_profile_page). Prints HTTP codes and the SHAPE
// of the replies (member names, types, array lengths) - never a value.
//
//   poc --profile [creds.json] [unused] [bundle]
//
// Exit codes: 0 the whole path verified, 1 login failed, 2 ad/audio failed.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "AccessKeyFetcher.h"
#include "AdFetch.h"
#include "AudioFilesFetcher.h"
#include "BellLogger.h"
#include "CDNAudioFile.h"
#include "CSpotContext.h"
#include "LoginBlob.h"
#include "PlaybackState.h"
#include "PlayPlayKeyFetcher.h"
#include "PrerollPlayer.h"
#include "pplay/playplay_derive.h"
#include "TrackQueue.h"
#include "TrackReference.h"
#include "Utils.h"
#include "URLParser.h"
#include "X509Bundle.h"
#include "ConstantParameters.h"
#include "dr_flac.h"  // spot5: the lossless proof decodes with it
#include "pb_decode.h"
#include "protobuf/storage_resolve.pb.h"

#include <nlohmann/json.hpp>

static std::string readFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw std::runtime_error("cannot open " + path);
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

static bool writeFile(const std::string& path, const std::string& data) {
  std::ofstream out(path, std::ios::binary);
  if (!out) {
    std::printf("== failed to open %s for writing ==\n", path.c_str());
    return false;
  }
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
  out.flush();
  if (!out) {
    std::printf("== failed to write %s ==\n", path.c_str());
    return false;
  }
  return true;
}

static std::pair<bool, std::string> mercuryGet(cspot::MercurySession& session,
                                               const std::string& uri,
                                               int maxPolls) {
  struct State {
    std::mutex mu;
    std::atomic<bool> done{false};
    bool failed = false;
    std::string collected;
  };
  auto state = std::make_shared<State>();
  const uint64_t seq = session.execute(
      cspot::MercurySession::RequestType::GET, uri,
      [state](cspot::MercurySession::Response& res) {
        {
          std::scoped_lock lock(state->mu);
          state->failed = res.fail;
          if (!res.fail) {
            for (auto& part : res.parts) {
              state->collected.insert(state->collected.end(), part.begin(),
                                      part.end());
            }
          }
        }
        state->done.store(true, std::memory_order_release);
      });
  if (seq == 0) {
    return {false, {}};
  }
  for (int i = 0; i < maxPolls && !state->done.load(std::memory_order_acquire);
       i++) {
    session.handlePacket(100);
  }
  const bool done = state->done.load(std::memory_order_acquire);
  if (!done) {
    session.unregister(seq);
  }
  std::scoped_lock lock(state->mu);
  return {done && !state->failed, state->collected};
}

namespace probe {

inline const char* formatName(int format) {
  switch (format) {
    case 0:
      return "OGG_VORBIS_96";
    case 1:
      return "OGG_VORBIS_160";
    case 2:
      return "OGG_VORBIS_320";
    case 3:
      return "MP3_256";
    case 4:
      return "MP3_320";
    case 5:
      return "MP3_160";
    case 6:
      return "MP3_96";
    case 7:
      return "MP3_160_ENC";
    case 8:
      return "AAC_24";
    case 9:
      return "AAC_48";
    case 16:
      return "FLAC_FLAC (lossless)";
    case 18:
      return "XHE_AAC_24";
    case 19:
      return "XHE_AAC_16";
    case 20:
      return "XHE_AAC_12";
    case 22:
      return "FLAC_FLAC_24BIT (lossless)";
    default:
      return "?";
  }
}

}  // namespace probe

// Member names, types and array lengths; strings only say which kind of
// picture address they are. An array shows its first entry.
static void printShape(const nlohmann::json& value, const std::string& name,
                       int depth) {
  const std::string pad(static_cast<size_t>(depth) * 2, ' ');
  std::printf("%s%s: %s", pad.c_str(), name.c_str(), value.type_name());
  if (value.is_array()) {
    std::printf("[%zu]\n", value.size());
    if (!value.empty() && depth < 16)
      printShape(value.front(), "[0]", depth + 1);
    return;
  }
  if (value.is_string()) {
    const std::string text = value.get<std::string>();
    for (const char* kind : {"https:", "spotify:image:", "spotify:mosaic:"})
      if (text.rfind(kind, 0) == 0)
        std::printf(" (%s)", kind);
  }
  std::printf("\n");
  if (value.is_object() && depth < 16)
    for (const auto& [key, member] : value.items()) {
      // A key that looks like data (a URI, an id) is not a member name.
      const bool data = key.size() > 40 || key.find(':') != std::string::npos;
      printShape(member, data ? "<key>" : key, depth + 1);
    }
}

static void printReply(const char* what, int status, const std::string& body) {
  std::printf("== %s -> HTTP %d ==\n", what, status);
  const auto json = nlohmann::json::parse(body, nullptr, false);
  if (json.is_discarded())
    std::printf("not JSON, %zu bytes\n", body.size());
  else
    printShape(json, "reply", 0);
}

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  bell::setDefaultLogger();

  bool printTokens = false;
  bool dumpContext = false;
  bool probe = false;
  bool adMode = false;
  bool profileMode = false;
  bool audioFilesMode = false;
  bool flacProof = false;
  bool losslessProof = false;
  int formatOverride = -1;
  std::string outPath;
  std::vector<std::string> positional;
  for (int i = 1; i < argc; i++) {
    if (std::string(argv[i]) == "--print-tokens") {
      printTokens = true;
    } else if (std::string(argv[i]) == "--dump-context") {
      dumpContext = true;
    } else if (std::string(argv[i]) == "--probe") {
      probe = true;
    } else if (std::string(argv[i]) == "--profile") {
      profileMode = true;
    } else if (std::string(argv[i]) == "--ad") {
      adMode = true;
    } else if (std::string(argv[i]) == "--audio-files") {
      audioFilesMode = true;
    } else if (std::string(argv[i]) == "--flac-proof") {
      flacProof = true;
      audioFilesMode = true;
    } else if (std::string(argv[i]) == "--lossless-proof") {
      losslessProof = true;
      audioFilesMode = true;
    } else if (std::string(argv[i]) == "--out" && i + 1 < argc) {
      outPath = argv[++i];
    } else if (std::string(argv[i]) == "--format" && i + 1 < argc) {
      formatOverride = std::atoi(argv[++i]);
    } else {
      positional.push_back(argv[i]);
    }
  }

  const std::string credsPath =
      positional.size() > 0 ? positional[0]
                            : (adMode ? "poc/free-creds.json"
                                      : "poc/cspot-creds.json");
  const std::string trackUri =
      positional.size() > 1 ? positional[1]
                            : "spotify:track:69kOkLUCkxIZYexIgSG8rq";
  const std::string bundlePath = positional.size() > 2 ? positional[2] : "";
  // What Spot5 uses when config.json has no client_id (config.hpp).
  const std::string clientId =
      positional.size() > 3 ? positional[3]
                           : "65b708073fc0480ea92a077233ca87bd";

  try {
    if (!bundlePath.empty()) {
      auto data = readFile(bundlePath);
      bell::X509Bundle::init(reinterpret_cast<const uint8_t*>(data.data()),
                            data.size());
    }

    // The PlayPlay derivation resources; SPOT5_PPLAY_DIR points at them
    // (default: assets/playplay under the working directory).
    const char* pplayDir = std::getenv("SPOT5_PPLAY_DIR");
    if (!pplay::initResources(pplayDir ? pplayDir : "assets/playplay")) {
      std::printf("== PlayPlay resources unavailable; the legacy audio key "
                  "path stays on ==\n");
    }

    auto blob = std::make_shared<cspot::LoginBlob>("poc");
    blob->loadJson(readFile(credsPath));

    auto ctx = cspot::Context::createFromBlob(blob);
    ctx->config.clientId = clientId;
    if (formatOverride >= 0) {
      // Quality probe: run the track at this AudioFormat (0=96, 1=160, 2=320
      // for the legacy OGG path; 16/22 for the lossless FLAC path).
      ctx->config.audioFormat = static_cast<AudioFormat>(formatOverride);
      std::printf("== audioFormat override: %d ==\n", formatOverride);
    }

    // --- auth: the same steps LocalEngine::start runs ---
    std::printf("== connecting ==\n");
    ctx->session->connectWithRandomAp();
    auto authData = ctx->session->authenticate(blob);
    if (authData.empty()) {
      std::printf("== AUTH FAILED ==\n");
      return 1;
    }
    ctx->config.authData = authData;
    ctx->config.username = blob->username;
    std::printf("== auth OK: %s ==\n",
                profileMode ? "-" : blob->username.c_str());

    ctx->session->startTask();

    if (profileMode) {
      cspot::AccessKeyFetcher keys(ctx);
      const std::string token = keys.getAccessKey();
      const std::string client = keys.getClientToken();
      if (token.empty() || client.empty()) {
        std::printf("== no access key or client token ==\n");
        return 1;
      }
      // The headers and requests of service/browser.
      auto view = bell::HTTPClient::get(
          "https://spclient.wg.spotify.com/user-profile-view/v3/profile/" +
              bell::URLParser::urlEncode(blob->username) +
              "?playlist_limit=10&artist_limit=10",
          {{"Authorization", "Bearer " + token},
           {"User-Agent", cspot::userAgent},
           {"App-Platform", "WebPlayer"},
           {"Spotify-App-Version", std::to_string(cspot::appVersionCode)},
           {"client-token", client},
           {"Accept", "application/json"}});
      printReply("user-profile-view", view->statusCode(),
                 std::string(view->body()));
      if (view->statusCode() == 429)
        return 2;
      std::this_thread::sleep_for(std::chrono::milliseconds(300));

      // library::top_variables() and library::kUserTopContent.
      const nlohmann::json input = {{"offset", 0},
                                    {"limit", 10},
                                    {"sortBy", "AFFINITY"},
                                    {"timeRange", "SHORT_TERM"}};
      const std::string body =
          nlohmann::json(
              {{"operationName", "userTopContent"},
               {"variables",
                {{"includeTopArtists", true},
                 {"topArtistsInput", input},
                 {"includeTopTracks", true},
                 {"topTracksInput", input}}},
               {"extensions",
                {{"persistedQuery",
                  {{"version", 1},
                   {"sha256Hash",
                    "49ee15704de4a7fdeac65a02db20604aa11e46f02e809c55d9a89f6db9"
                    "754356"}}}}}})
              .dump();
      auto top = bell::HTTPClient::post(
          "https://api-partner.spotify.com/pathfinder/v1/query",
          {{"Authorization", "Bearer " + token},
           {"User-Agent", cspot::userAgent},
           {"client-token", client},
           {"app-platform", "WebPlayer"},
           {"Content-Type", "application/json"},
           {"Accept", "application/json"}},
          std::vector<uint8_t>(body.begin(), body.end()));
      printReply("pathfinder userTopContent", top->statusCode(),
                 std::string(top->body()));
      return view->statusCode() == 200 && top->statusCode() == 200 ? 0 : 2;
    }

    // The lossless probe (--audio-files): what audio offers does the backend
    // list for this account through the extended-metadata service the desktop
    // uses - and does the PlayPlay license the FLAC ones?
    if (audioFilesMode) {
      const std::string uri = positional.size() > 1
                                 ? positional[1]
                                 : "spotify:track:69kOkLUCkxIZYexIgSG8rq";

      // The access point's raw product info: what plan fields ride in it?
      for (int i = 0; i < 20; i++) {
        const std::string xml = ctx->session->getProductInfoXml();
        if (!xml.empty()) {
          std::printf("== product info XML: %s ==\n", xml.c_str());
          break;
        }
        ctx->session->handlePacket(300);
      }

      // The web API's view of the account.
      {
        cspot::AccessKeyFetcher meKeys(ctx);
        std::string token;
        for (int i = 0; i < 10; i++) {
          token = meKeys.getAccessKey();
          if (!token.empty())
            break;
          std::this_thread::sleep_for(std::chrono::seconds(2));
        }
        if (!token.empty()) {
          auto me = bell::HTTPClient::get(
              "https://api.spotify.com/v1/me",
              bell::HTTPClient::Headers{
                  {"Authorization", "Bearer " + token},
                  {"User-Agent", cspot::userAgent}});
          std::printf("== /v1/me -> HTTP %d: %.600s ==\n",
                      me->statusCode(), std::string(me->body()).c_str());
        }
      }

      cspot::AccessKeyFetcher keys(ctx);
      std::string token, client;
      for (int i = 0; i < 10; i++) {
        token = keys.getAccessKey();
        client = keys.getClientToken();
        if (!token.empty() && !client.empty())
          break;
        std::this_thread::sleep_for(std::chrono::seconds(2));
      }
      if (token.empty()) {
        std::printf("== no access key ==\n");
        return 1;
      }

      cspot::AudioFilesFetcher fetcher(ctx);
      std::vector<uint8_t> rawReply;
      auto res = fetcher.fetch(
          uri, token, client, []() { return true; },
          cspot::AudioFilesFetcher::kDefaultMaxRetries,
          outPath.empty() ? nullptr : &rawReply);
      if (!outPath.empty() && !rawReply.empty()) {
        // --out saves the raw reply: the test golden for AudioFilesFetcher.
        if (!writeFile(outPath,
                       std::string(rawReply.begin(), rawReply.end())))
          return 3;
        std::printf("== saved to %s (%zu bytes) ==\n", outPath.c_str(),
                    rawReply.size());
      }
      if (fetcher.lastOutcome() != cspot::AudioFilesFetcher::Outcome::Ok) {
        std::printf("== extended-metadata failed: %s ==\n",
                    cspot::AudioFilesFetcher::outcomeName(
                        fetcher.lastOutcome()));
        return 2;
      }

      // the offers, sorted by format, and the license test for the FLAC ones.
      std::sort(res.offers.begin(), res.offers.end(),
                [](const cspot::AudioFilesFetcher::Offer& a,
                   const cspot::AudioFilesFetcher::Offer& b) {
                  return a.format < b.format;
                });
      for (const auto& offer : res.offers) {
        const std::string hex = bytesToHexString(offer.fileId);
        std::printf("== offer: %-28s id=%s avg_bitrate=%lld ==\n",
                    probe::formatName(offer.format), hex.c_str(),
                    offer.averageBitrate);
      }
      if (res.fileNormalization) {
        std::printf("== normalization: loudness=%.2f dB, true_peak=%.2f dB ==\n",
                    res.fileNormalization->loudnessDb,
                    res.fileNormalization->truePeakDb);
      }
      if (res.albumNormalization) {
        std::printf("== normalization: loudness=%.2f dB, true_peak=%.2f dB ==\n",
                    res.albumNormalization->loudnessDb,
                    res.albumNormalization->truePeakDb);
      }

      for (const auto& offer : res.offers) {
        if (offer.format != 16 && offer.format != 22)
          continue;
        if (offer.fileId.size() != 20)
          continue;
        const std::string hex = bytesToHexString(offer.fileId);
        cspot::PlayPlayKeyFetcher pplayFetcher(ctx);
        auto cipher = pplayFetcher.fetchCipher(
            offer.fileId, keys.getAccessKey(), keys.getClientToken(),
            []() { return true; });
        std::printf("== license %s (%s): %s (outcome %d) ==\n",
                    hex.substr(0, 8).c_str(),
                    probe::formatName(offer.format),
                    cipher ? "granted" : "REFUSED",
                    (int)pplayFetcher.lastOutcome());
        if (!cipher)
          break;  // one refusal answers the entitlement question
      }

      // --flac-proof: download the best FLAC offer through the real path
      // (license -> storage-resolve -> CDNAudioFile + cipher) and inspect it:
      // where "fLaC" sits, STREAMINFO's rate/channels/depth, whether a seek
      // table rides in the head or the tail, and a full save for later tests.
      if (flacProof) {
        const cspot::AudioFilesFetcher::Offer* flacOffer = nullptr;
        for (const auto& offer : res.offers) {
          if (offer.format != 22 && offer.format != 16)
            continue;
          if (!flacOffer || offer.format > flacOffer->format)
            flacOffer = &offer;
        }
        if (!flacOffer || flacOffer->fileId.size() != 20) {
          std::printf("== flac-proof: no FLAC offer ==\n");
          return 3;
        }
        cspot::PlayPlayKeyFetcher pplayFetcher(ctx);
        auto cipher = pplayFetcher.fetchCipher(
            flacOffer->fileId, keys.getAccessKey(), keys.getClientToken(),
            []() { return true; });
        if (!cipher) {
          std::printf("== flac-proof: license refused for %s ==\n",
                      probe::formatName(flacOffer->format));
          return 3;
        }
        // storage-resolve v2 for the FLAC format, like the queue does.
        std::vector<std::string> cdnUrls;
        {
          bell::HTTPClient::Headers sh = {
              {"Authorization", "Bearer " + keys.getAccessKey()},
              {"User-Agent", cspot::userAgent},
              {"App-Platform", "Linux"},
              {"Spotify-App-Version", std::to_string(cspot::appVersionCode)}};
          const std::string ct = keys.getClientToken();
          if (!ct.empty())
            sh.push_back({"Client-Token", ct});
          auto sr = bell::HTTPClient::get(
              "https://spclient.wg.spotify.com/storage-resolve/v2/files/"
              "audio/interactive/" +
                  std::to_string(flacOffer->format) + "/" +
                  bytesToHexString(flacOffer->fileId),
              sh);
          if (sr->statusCode() == 200) {
            std::vector<uint8_t> body = sr->bytes();
            StorageResolveResponse response = StorageResolveResponse_init_zero;
            struct ResponseGuard {
              StorageResolveResponse& msg;
              ~ResponseGuard() { pb_release(StorageResolveResponse_fields, &msg); }
            } responseGuard{response};
            pb_istream_t stream =
                pb_istream_from_buffer(body.data(), body.size());
            if (pb_decode(&stream, StorageResolveResponse_fields, &response) &&
                response.result == StorageResolveResponse_Result_CDN) {
              for (pb_size_t i = 0; i < response.cdnurl_count &&
                                     cdnUrls.size() < 8;
                   i++) {
                if (response.cdnurl[i] != nullptr &&
                    cspot::AdFetch::isSafeHttpsUrl(response.cdnurl[i]))
                  cdnUrls.emplace_back(response.cdnurl[i]);
              }
            }
          }
        }
        std::printf("== flac-proof: %zu cdn urls, file id %s ==\n",
                    cdnUrls.size(), bytesToHexString(flacOffer->fileId).c_str());
        if (cdnUrls.empty())
          return 3;

        cspot::CDNAudioFile audio(cdnUrls, {}, std::move(cipher));
        audio.openStream();
        std::printf("== flac-proof: stream size %zu bytes ==\n",
                    audio.getSize());

        // Head scan: where does "fLaC" sit, and what do the metadata blocks
        // say? (The 167-byte wrapper question answered here.)
        std::vector<uint8_t> head(1024 * 1024);
        size_t hn = audio.readBytes(head.data(), head.size());
        size_t flacOff = hn;
        for (size_t k = 0; k + 4 <= hn; k++) {
          if (head[k] == 'f' && head[k + 1] == 'L' && head[k + 2] == 'a' &&
              head[k + 3] == 'C') {
            flacOff = k;
            break;
          }
        }
        // No magic in the head? Scan the whole file for it (and for OggS).
        size_t flacAt = SIZE_MAX, oggAt = SIZE_MAX;
        if (flacOff == hn) {
          audio.seek(0);
          std::vector<uint8_t> chunk(262144);
          size_t filePos = 0;
          while (filePos < audio.getSize()) {
            const auto got = audio.readBytes(chunk.data(), chunk.size());
            if (got == 0)
              break;
            for (size_t k = 0; k + 4 <= got; k++) {
              const bool isFlac = chunk[k] == 'f' && chunk[k + 1] == 'L' &&
                                 chunk[k + 2] == 'a' && chunk[k + 3] == 'C';
              const bool isOgg = chunk[k] == 'O' && chunk[k + 1] == 'g' &&
                                chunk[k + 2] == 'g' && chunk[k + 3] == 'S';
              if (isFlac && flacAt == SIZE_MAX)
                flacAt = filePos + k;
              if (isOgg && oggAt == SIZE_MAX)
                oggAt = filePos + k;
            }
            if (flacAt != SIZE_MAX && oggAt != SIZE_MAX)
              break;
            filePos += got;
          }
          std::printf("== flac-proof: full scan: fLaC at %zu, OggS at %zu "
                      "(file %zu bytes) ==\n",
                      flacAt, oggAt, audio.getSize());
          if (flacAt == SIZE_MAX) {
            std::printf("== flac-proof: NO fLaC anywhere; head hexdump ==\n");
            for (size_t k = 0; k < 512 && k < hn; k += 16) {
              std::printf("   %04zx: ", k);
              for (size_t j = k; j < k + 16 && j < hn; j++)
                std::printf("%02x ", head[j]);
              for (size_t j = k; j < k + 16; j++) {
                if (j >= hn)
                  break;
                const uint8_t c = head[j];
                std::printf("%c", (c >= 0x20 && c < 0x7f) ? c : '.');
              }
              std::printf("\n");
            }
            return 3;
          }
          // The magic lives further in: re-read from there for the analysis.
          audio.seek(flacAt);
          std::vector<uint8_t> at(8192);
          hn = audio.readBytes(at.data(), at.size());
          head = std::move(at);
          flacOff = 0;
        }
        std::printf("== flac-proof: fLaC at stream offset %zu ==\n", flacOff);

        // Walk the metadata blocks from fLaC+4.
        const uint8_t* blocks = head.data() + flacOff + 4;
        const size_t blocksEnd = head.data() + hn - blocks;
        size_t pos = 0;
        bool last = false;
        int blockCount = 0;
        while (!last && pos + 4 <= blocksEnd && blockCount < 32) {
          const uint8_t hdr = blocks[pos];
          const int type = hdr & 0x7f;
          last = (hdr & 0x80) != 0;
          const size_t len = (static_cast<size_t>(blocks[pos + 1]) << 16) |
                             (static_cast<size_t>(blocks[pos + 2]) << 8) |
                             blocks[pos + 3];
          if (pos + 4 + len > blocksEnd) {
            std::printf("== flac-proof: block %d truncated at %zu ==\n", type,
                        pos);
            break;
          }
          if (type == 0 && len >= 18) {  // STREAMINFO
            // min/max blocksize (2+2), min/max framesize (3+3), then the
            // 20+3+5-bit rate/channels/depth field. RFC 9639 stores the
            // channel and bit counts minus one.
            const uint8_t* si = blocks + pos + 4;
            const unsigned rate = (static_cast<unsigned>(si[10]) << 12) |
                                 (static_cast<unsigned>(si[11]) << 4) |
                                 (si[12] >> 4);
            const int channels = ((si[12] >> 1) & 7) + 1;
            const int depth = (((si[12] & 1) << 4) | (si[13] >> 4)) + 1;
            std::printf("== flac-proof: STREAMINFO rate=%u Hz channels=%d "
                        "depth=%d bit, blocks so far=%d ==\n",
                        rate, channels, depth, blockCount);
          } else if (type == 3) {  // SEEKTABLE
            std::printf("== flac-proof: SEEKTABLE at stream offset %zu, "
                        "%zu bytes (%zu seek points) ==\n",
                        flacOff + 4 + pos, len, len / 18);
          } else {
            std::printf("== flac-proof: metadata block type %d, %zu bytes ==\n",
                        type, len);
          }
          pos += 4 + len;
          blockCount++;
        }
        if (!last)
          std::printf("== flac-proof: metadata continues past the head "
                      "buffer (last block not seen) ==\n");

        // A mid-stream read, to be sure the whole stream decrypts.
        audio.seek(audio.getSize() / 2);
        std::vector<uint8_t> mid(4096);
        const auto mn = audio.readBytes(mid.data(), mid.size());
        std::printf("== flac-proof: mid-track read %zu bytes (sanity) ==\n",
                    mn);

        // The full save for later tests (--out).
        if (!outPath.empty()) {
          audio.seek(0);
          std::ofstream out(outPath, std::ios::binary);
          std::vector<uint8_t> chunk(262144);
          size_t total = 0;
          while (out) {
            const auto got = audio.readBytes(chunk.data(), chunk.size());
            if (got == 0)
              break;
            out.write(reinterpret_cast<const char*>(chunk.data()),
                     static_cast<std::streamsize>(got));
            total += got;
          }
          std::printf("== flac-proof: saved %zu bytes to %s ==\n", total,
                      outPath.c_str());
        }
        return 0;
      }

      // --lossless-proof: decode the first seconds of the FLAC through the
      // real path - offers -> license -> storage-resolve -> CDNAudioFile +
      // cipher -> dr_flac - and report what came out. The audio half of the
      // proof; --flac-proof is the layout half.
      if (losslessProof) {
        const cspot::AudioFilesFetcher::Offer* flacOffer = nullptr;
        for (const auto& offer : res.offers) {
          if (offer.format != 22 && offer.format != 16)
            continue;
          if (!flacOffer || offer.format > flacOffer->format)
            flacOffer = &offer;
        }
        if (!flacOffer || flacOffer->fileId.size() != 20) {
          std::printf("== lossless-proof: no FLAC offer ==\n");
          return 3;
        }
        cspot::PlayPlayKeyFetcher pplayFetcher(ctx);
        auto cipher = pplayFetcher.fetchCipher(
            flacOffer->fileId, keys.getAccessKey(), keys.getClientToken(),
            []() { return true; });
        if (!cipher) {
          std::printf("== lossless-proof: license refused ==\n");
          return 3;
        }
        std::vector<std::string> cdnUrls;
        {
          bell::HTTPClient::Headers sh = {
              {"Authorization", "Bearer " + keys.getAccessKey()},
              {"User-Agent", cspot::userAgent},
              {"App-Platform", "Linux"},
              {"Spotify-App-Version", std::to_string(cspot::appVersionCode)}};
          const std::string ct = keys.getClientToken();
          if (!ct.empty())
            sh.push_back({"Client-Token", ct});
          auto sr = bell::HTTPClient::get(
              "https://spclient.wg.spotify.com/storage-resolve/v2/files/"
              "audio/interactive/" +
                  std::to_string(flacOffer->format) + "/" +
                  bytesToHexString(flacOffer->fileId),
              sh);
          if (sr->statusCode() == 200) {
            std::vector<uint8_t> body = sr->bytes();
            StorageResolveResponse response = StorageResolveResponse_init_zero;
            struct ResponseGuard {
              StorageResolveResponse& msg;
              ~ResponseGuard() { pb_release(StorageResolveResponse_fields, &msg); }
            } responseGuard{response};
            pb_istream_t stream =
                pb_istream_from_buffer(body.data(), body.size());
            if (pb_decode(&stream, StorageResolveResponse_fields, &response) &&
                response.result == StorageResolveResponse_Result_CDN) {
              for (pb_size_t i = 0; i < response.cdnurl_count &&
                                     cdnUrls.size() < 8;
                   i++) {
                if (response.cdnurl[i] != nullptr &&
                    cspot::AdFetch::isSafeHttpsUrl(response.cdnurl[i]))
                  cdnUrls.emplace_back(response.cdnurl[i]);
              }
            }
          }
        }
        if (cdnUrls.empty()) {
          std::printf("== lossless-proof: no cdn urls ==\n");
          return 3;
        }

        cspot::CDNAudioFile audio(cdnUrls, {}, std::move(cipher));
        audio.openStream();

        // dr_flac over the CDN stream, the way TrackPlayer runs it.
        struct StreamCtx {
          cspot::CDNAudioFile* audio = nullptr;
        };
        StreamCtx streamCtx{&audio};
        auto onRead = [](void* userData, void* pBufferOut,
                        size_t bytesToRead) -> size_t {
          auto* c = static_cast<StreamCtx*>(userData);
          size_t total = 0;
          while (total < bytesToRead) {
            const size_t n = c->audio->readBytes(
                static_cast<uint8_t*>(pBufferOut) + total, bytesToRead - total);
            if (n == 0)
              break;
            total += n;
          }
          return total;
        };
        auto onSeek = [](void* userData, int offset,
                        drflac_seek_origin origin) -> drflac_bool32 {
          auto* c = static_cast<StreamCtx*>(userData);
          cspot::CDNAudioFile* a = c->audio;
          if (a->failed())
            return DRFLAC_FALSE;
          const int64_t size = static_cast<int64_t>(a->getSize());
          int64_t target = 0;
          switch (origin) {
            case DRFLAC_SEEK_SET:
              target = offset;
              break;
            case DRFLAC_SEEK_CUR:
              target = static_cast<int64_t>(a->getPosition()) + offset;
              break;
            case DRFLAC_SEEK_END:
              target = size + offset;
              break;
            default:
              return DRFLAC_FALSE;
          }
          if (target < 0 || target > size)
            return DRFLAC_FALSE;
          a->seek(static_cast<size_t>(target));
          return DRFLAC_TRUE;
        };
        auto onTell = [](void* userData, drflac_int64* cursor) -> drflac_bool32 {
          auto* c = static_cast<StreamCtx*>(userData);
          *cursor = static_cast<drflac_int64>(c->audio->getPosition());
          return DRFLAC_TRUE;
        };
        drflac* flac =
            drflac_open(onRead, onSeek, onTell, &streamCtx, nullptr);
        if (flac == nullptr) {
          std::printf("== lossless-proof: dr_flac could not open the stream ==\n");
          return 3;
        }
        std::printf(
            "== lossless-proof: %u Hz, %u ch, %d bit, %llu frames ==\n",
            flac->sampleRate, flac->channels, flac->bitsPerSample,
            static_cast<unsigned long long>(flac->totalPCMFrameCount));
        bool ok = flac->sampleRate == 44100 && flac->channels == 2;
        if (!ok) {
          // The PCM buffer is sized for stereo frames: anything else would
          // write past it. The player rejects these streams before decoding;
          // so does the proof.
          drflac_close(flac);
          std::printf("== lossless-proof: FAIL (unsupported stream) ==\n");
          return 3;
        }

        // Decode ~10 seconds and watch the samples.
        const drflac_uint64 wantFrames = 44100ULL * 10;
        std::vector<drflac_int16> pcm(4096 * 2);
        drflac_uint64 frames = 0;
        long peak = 0;
        while (frames < wantFrames) {
          const drflac_uint64 got =
              drflac_read_pcm_frames_s16(flac, 4096, pcm.data());
          if (got == 0)
            break;
          for (drflac_uint64 i = 0; i < got * 2; i++) {
            const long v =
                pcm[i] < 0 ? -static_cast<long>(pcm[i]) : pcm[i];
            if (v > peak)
              peak = v;
          }
          frames += got;
        }
        std::printf("== lossless-proof: decoded %llu frames (%.1f s), "
                    "peak %ld ==\n",
                    static_cast<unsigned long long>(frames),
                    static_cast<double>(frames) / 44100.0, peak);
        drflac_close(flac);
        ok = ok && frames >= wantFrames * 9 / 10 && peak > 0;
        std::printf("== lossless-proof: %s ==\n", ok ? "PASS" : "FAIL");
        return ok ? 0 : 3;
      }
      return 0;
    }

    // The preroll proof (--ad): fetch an ad through AdFetch, print the
    // AdSpec + decisions, verify the ogg through the real audio path, fire
    // the measurement pixels, and consume it through PrerollPlayer - the
    // whole path the player's gate runs.
    if (adMode) {
      const std::string defaultContext =
          "spotify:playlist:37i9dQZF1DXcBWIGoYBM5M";
      const std::string defaultTrack =
          "spotify:track:69kOkLUCkxIZYexIgSG8rq";
      cspot::AdFetch::State state;
      if (positional.size() > 1 &&
          positional[1].rfind("spotify:playlist:", 0) == 0) {
        state.contextUri = positional[1];
        state.currentTrackUri = defaultTrack;
      } else {
        state.contextUri = defaultContext;
        state.currentTrackUri =
            positional.size() > 1 ? positional[1] : defaultTrack;
      }
      state.playing = false;
      state.positionMs = 0;

      cspot::AdFetch fetcher(ctx);
      const cspot::AdFetch::Result res = fetcher.fetch(state);
      std::printf("== ad-logic outcome: %s ==\n",
                  cspot::AdFetch::outcomeName(res.outcome));
      std::printf("== next_request: %s ==\n",
                  res.nextRequest.empty() ? "-" : res.nextRequest.c_str());
      std::printf("== fallback_decision: present=%s max_ads=%d "
                  "max_length_seconds=%d ==\n",
                  res.fallbackDecision.present ? "yes" : "no",
                  res.fallbackDecision.maxAds,
                  res.fallbackDecision.maxLengthSeconds);
      std::printf("== realtime_decision: present=%s max_ads=%d "
                  "max_length_seconds=%d ==\n",
                  res.realtimeDecision.present ? "yes" : "no",
                  res.realtimeDecision.maxAds,
                  res.realtimeDecision.maxLengthSeconds);
      if (!res.ad) {
        return 2;
      }
      const auto& ad = *res.ad;
      const std::string idPrefix =
          ad.id.substr(0, std::min<std::size_t>(ad.id.size(), 8));
      std::string oggHex;
      for (uint8_t b : ad.oggFileId) {
        char pair[3];
        std::snprintf(pair, sizeof(pair), "%02x", b);
        oggHex += pair;
      }
      std::printf("== AdSpec: id=%s..(%zu) duration=%ds advertiser=\"%s\" "
                  "title=\"%s\" ==\n",
                  idPrefix.c_str(), ad.id.size(), ad.durationSec,
                  ad.advertiser.c_str(), ad.title.c_str());
      std::printf("==   oggFileId(%zu): %s ==\n", ad.oggFileId.size(),
                  oggHex.empty() ? "-" : oggHex.c_str());
      std::printf("==   mp3Url: %s (%zu bytes) ==\n",
                  ad.mp3Url.empty() ? "none" : "present", ad.mp3Url.size());
      std::printf("==   tracking_events: started=%zu muted=%zu "
                  "first_quartile=%zu midpoint=%zu third_quartile=%zu "
                  "ended=%zu ==\n",
                  ad.trackingEvents.started.size(),
                  ad.trackingEvents.muted.size(),
                  ad.trackingEvents.firstQuartile.size(),
                  ad.trackingEvents.midpoint.size(),
                  ad.trackingEvents.thirdQuartile.size(),
                  ad.trackingEvents.ended.size());

      // The module stops at the AdSpec; the POC verifies what the player
      // will consume: the ad's ogg through the real audio path (license
      // key -> storage-resolve -> CDNAudioFile + cipher -> OggS), then the
      // ad's measurement pixels (400 is normal - they are fire-and-forget).
      bool audioOk = false;
      if (ad.oggFileId.size() == 20) {
        cspot::PlayPlayKeyFetcher pplayFetcher(ctx);
        auto cipher = pplayFetcher.fetchCipher(
            ad.oggFileId, ctx->accessKeys->getAccessKey(),
            ctx->accessKeys->getClientToken(), []() { return true; });
        std::printf("==   playplay key for the ad file: %s (outcome %d) ==\n",
                    cipher ? "yes" : "no", (int)pplayFetcher.lastOutcome());
        if (cipher) {
          bell::HTTPClient::Headers sh = {
              {"Authorization", "Bearer " + ctx->accessKeys->getAccessKey()},
              {"User-Agent", cspot::userAgent},
              {"App-Platform", "Linux"},
              {"Spotify-App-Version", std::to_string(cspot::appVersionCode)}};
          const std::string ct = ctx->accessKeys->getClientToken();
          if (!ct.empty())
            sh.push_back({"Client-Token", ct});
          std::vector<std::string> cdnUrls;
          std::string hex;
          for (uint8_t b : ad.oggFileId) {
            char pair[3];
            std::snprintf(pair, sizeof(pair), "%02x", b);
            hex += pair;
          }
          auto sr = bell::HTTPClient::get(
              "https://spclient.wg.spotify.com/storage-resolve/v2/files/"
              "audio/interactive/0/" +
                  hex,
              sh);
          if (sr->statusCode() == 200) {
            std::vector<uint8_t> body = sr->bytes();
            StorageResolveResponse response = StorageResolveResponse_init_zero;
            struct ResponseGuard {
              StorageResolveResponse& msg;
              ~ResponseGuard() {
                pb_release(StorageResolveResponse_fields, &msg);
              }
            } responseGuard{response};
            pb_istream_t stream =
                pb_istream_from_buffer(body.data(), body.size());
            if (pb_decode(&stream, StorageResolveResponse_fields, &response) &&
                response.result == StorageResolveResponse_Result_CDN) {
              for (pb_size_t i = 0; i < response.cdnurl_count &&
                                    cdnUrls.size() < 8;
                   i++) {
                if (response.cdnurl[i] != nullptr &&
                    cspot::AdFetch::isSafeHttpsUrl(response.cdnurl[i]))
                  cdnUrls.emplace_back(response.cdnurl[i]);
              }
            }
          }
          std::printf("==   cdn urls: %zu ==\n", cdnUrls.size());
          if (!cdnUrls.empty()) {
            cspot::CDNAudioFile audio(cdnUrls, {}, std::move(cipher));
            audio.openStream();
            std::vector<uint8_t> buf(4096);
            auto n = audio.readBytes(buf.data(), buf.size());
            const bool ogg = n >= 4 && buf[0] == 'O' && buf[1] == 'g' &&
                             buf[2] == 'g' && buf[3] == 'S';
            std::printf("==   ad stream: read %zu bytes, OggS at head: %s ==\n",
                        n, ogg ? "yes" : "NO");
            audioOk = ogg;
            std::vector<uint8_t> mid(4096);
            audio.seek(audio.getSize() / 2);
            auto m = audio.readBytes(mid.data(), mid.size());
            std::printf("==   mid-track read %zu bytes (sanity) ==\n", m);
          }
        }
      }
      {
        int fired = 0;
        auto fire = [&fired](const char* name,
                             const std::vector<std::string>& urls) {
          if (urls.empty() || !cspot::AdFetch::isSafeHttpsUrl(urls[0]))
            return;
          auto p = bell::HTTPClient::get(urls[0], bell::HTTPClient::Headers{});
          std::printf("==   pixel %s -> HTTP %d ==\n", name,
                      p->statusCode());
          fired++;
        };
        fire("started", ad.trackingEvents.started);
        fire("muted", ad.trackingEvents.muted);
        fire("first_quartile", ad.trackingEvents.firstQuartile);
        fire("midpoint", ad.trackingEvents.midpoint);
        fire("third_quartile", ad.trackingEvents.thirdQuartile);
        fire("ended", ad.trackingEvents.ended);
        std::printf("==   pixels fired: %d ==\n", fired);
      }

      // The full preroll path through PrerollPlayer - what the player's gate
      // calls: fetch + resolve + paced consumption + pixels + EndAd.
      int64_t consumed = 0;
      bool completed = false;
      {
        cspot::PrerollPlayer preroll(ctx);
        consumed = preroll.consume(state.contextUri, state.currentTrackUri,
                                   []() { return true; }, {}, &completed);
        std::printf("== preroll consumed: %lld ms (%s) ==\n",
                    static_cast<long long>(consumed),
                    completed ? "complete" : "partial");
      }
      // The proof is the whole path: the wire fetch, the audio's OggS, and a
      // preroll that completed end to end.
      return res.outcome == cspot::AdFetch::Outcome::Ok && audioOk &&
                     completed && consumed > 0
                 ? 0
                 : 2;
    }

    // Research mode: the browser's queue call (context-resolve), the body
    // saved for inspection. What a free account's queue looks like on the
    // wire - ad entries included.
    if (dumpContext) {
      const std::string uri = positional.size() > 1
                                 ? positional[1]
                                 : "spotify:playlist:37i9dQZF1DXcBWIGoYBM5M";
      cspot::AccessKeyFetcher keys(ctx);
      const std::string token = keys.getAccessKey();
      if (token.empty()) {
        std::printf("== no access key ==\n");
        return 1;
      }
      bell::HTTPClient::Headers headers = {
          {"Authorization", "Bearer " + token},
          {"User-Agent", cspot::userAgent},
          {"App-Platform", "WebPlayer"},
          {"Spotify-App-Version", std::to_string(cspot::appVersionCode)}};
      const std::string client = keys.getClientToken();
      if (!client.empty())
        headers.push_back({"client-token", client});
      auto response = bell::HTTPClient::get(
          "https://spclient.wg.spotify.com/context-resolve/v1/" + uri,
          headers);
      const std::string body(response->body());
      std::printf("== context-resolve %s -> HTTP %d, %zu bytes ==\n",
                  uri.c_str(), response->statusCode(), body.size());
      const std::string saveTo =
          outPath.empty() ? "poc/context-resolve.json" : outPath;
      if (!writeFile(saveTo, body)) {
        return 6;
      }
      std::printf("== saved to %s ==\n", saveTo.c_str());

      auto json = nlohmann::json::parse(body, nullptr, false);
      if (json.is_discarded()) {
        std::printf("== not JSON; head: %s ==\n",
                    body.substr(0, 300).c_str());
        return 5;
      }
      if (json.is_object()) {
        std::printf("== top-level keys ==\n");
        for (auto& [k, v] : json.items())
          std::printf("   %s (%s)\n", k.c_str(), v.type_name());
      }
      if (json.contains("pages") && json["pages"].is_array()) {
        for (const auto& page : json["pages"]) {
          const auto tracks = page.value("tracks", nlohmann::json::array());
          std::printf("== page: %zu entries ==\n", tracks.size());
          for (const auto& t : tracks) {
            if (!t.is_object())
              continue;
            std::printf("   %s | type=%s | %s\n",
                        t.value("uri", "?").c_str(),
                        t.value("type", "?").c_str(),
                        t.value("name", "").c_str());
          }
        }
      }
      return 0;
    }

    // Research mode (--probe): where do ads come from? Candidates, in the
    // order the wire says they should be tried:
    //   1. context-resolve's protobuf variant (the JSON one has no ads),
    //   2. the web player's queue service (Prefetch GetQueue, esperanto),
    //   3. mercury's affinity recipient (the ad service on hm://).
    // Each probe prints status + a body scan; bodies land in --out's folder.
    if (probe) {
      const std::string uri = positional.size() > 1
                                 ? positional[1]
                                 : "spotify:playlist:37i9dQZF1DXcBWIGoYBM5M";
      const std::string prefix =
          outPath.empty() ? std::string("poc/probe") : outPath;
      cspot::AccessKeyFetcher keys(ctx);
      const std::string token = keys.getAccessKey();
      if (token.empty()) {
        std::printf("== no access key ==\n");
        return 1;
      }
      bell::HTTPClient::Headers headers = {
          {"Authorization", "Bearer " + token},
          {"User-Agent", cspot::userAgent},
          {"App-Platform", "WebPlayer"},
          {"Spotify-App-Version", std::to_string(cspot::appVersionCode)}};
      const std::string client = keys.getClientToken();
      if (!client.empty())
        headers.push_back({"client-token", client});

      // Shared body scan: does the reply mention ads / tracks at all?
      bool writeFailed = false;
      auto scan = [&prefix, &writeFailed](const std::string& label,
                                          const std::string& body,
                                          int status) {
        std::printf("-- %s -> HTTP %d, %zu bytes\n", label.c_str(), status,
                    body.size());
        for (const char* needle : {"spotify:ad", "spotify:track",
                                   "audio_file_id", "ad_id", "\"ad\""}) {
          std::size_t n = 0, at = 0;
          while ((at = body.find(needle, at)) != std::string::npos) {
            n++;
            at += strlen(needle);
          }
          if (n)
            std::printf("   %s x%zu\n", needle, n);
        }
        // First printable run, for a quick shape read.
        std::string printable;
        for (char c : body.substr(0, 400))
          if ((unsigned char)c >= 0x20 && (unsigned char)c < 0x7f)
            printable += c;
        else
          printable += '.';
        std::printf("   head: %.160s\n", printable.c_str());
        std::string safeName;
        for (char c : label)
          safeName += (c == '/' || c == ' ' || c == '"') ? '_' : c;
        if (!writeFile(prefix + "-" + safeName + ".bin", body)) {
          writeFailed = true;
        }
      };

      // 1. context-resolve, protobuf variant.
      {
        auto h = headers;
        h.push_back({"Accept", "application/protobuf"});
        auto r = bell::HTTPClient::get(
            "https://spclient.wg.spotify.com/context-resolve/v1/" + uri, h);
        scan("ctx-proto", std::string(r->body()), r->statusCode());
      }

      // 2. Prefetch GetQueue. Path + body shape are guesses from the
      // esperanto conventions; every plausible one gets a try, on every
      // host the web player knows.
      {
        // proto body: field 1 (string) = the uri.
        std::string protoBody;
        protoBody += static_cast<char>(0x0a);
        protoBody += static_cast<char>(uri.size());
        protoBody += uri;
        const std::string jsonBody = "{\"uri\":\"" + uri + "\"}";
        const char* paths[] = {"/prefetch/GetQueue", "/prefetch/get-queue",
                               "/spotify.prefetch_esperanto.proto.Prefetch/GetQueue"};
        const char* hosts[] = {"https://spclient.wg.spotify.com",
                               "https://api-partner.spotify.com",
                               "https://open.spotify.com"};
        for (const char* host : hosts) {
          for (const char* path : paths) {
            for (int bodyKind = 0; bodyKind < 2; bodyKind++) {
              auto h = headers;
              h.push_back({"Content-Type",
                           bodyKind == 0 ? "application/x-protobuf"
                                         : "application/json"});
              h.push_back({"Accept", "application/json"});
              try {
                auto r = bell::HTTPClient::post(
                    std::string(host) + path, h,
                    bodyKind == 0
                        ? std::vector<uint8_t>(protoBody.begin(),
                                              protoBody.end())
                        : std::vector<uint8_t>(jsonBody.begin(),
                                              jsonBody.end()));
                if (r->statusCode() == 404 && r->body().empty())
                  continue; // the silent miss tells us nothing
                scan(std::string(host).substr(8, 12) + path +
                         (bodyKind == 0 ? "-proto" : "-json"),
                     std::string(r->body()), r->statusCode());
              } catch (const std::exception& e) {
                std::printf("-- %s%s -> error: %s\n", host, path, e.what());
              }
            }
          }
        }
      }

      // 3. Mercury affinity (the ad service on hm://).
      {
        for (const char* sub : {"", "ads", "get_ads"}) {
          std::string hm = std::string("hm://affinity/v1/") + sub;
          auto [done, collected] = mercuryGet(*ctx->session, hm, 100);
          scan(std::string("affinity") + (sub[0] ? std::string("/") + sub
                                                : std::string()),
               collected, done ? 200 : 0);
        }
      }

      // 4. The playlist service over mercury - what the official clients use
      // for a playlist's items (go-librespot's PlaylistContext). Ad entries
      // would show up here if the list carries them.
      {
        std::string base62 = uri;
        auto cut = base62.rfind(':');
        if (cut != std::string::npos)
          base62 = base62.substr(cut + 1);
        std::string hm =
            "hm://playlist/v2/playlist/" + base62 + "?from=0&length=50";
        auto [done, collected] = mercuryGet(*ctx->session, hm, 200);
        scan("playlist-service", collected, done ? 200 : 0);
      }

      // 5. The ad backend on spclient (the desktop's ad-logic / ads paths),
      // slot audio-ad-internal first. Body shapes are guesses: proto field 1
      // = slot id string, or the JSON equivalent.
      {
        const std::string slot = "audio-ad-internal";
        std::string protoBody;
        protoBody += static_cast<char>(0x0a);
        protoBody += static_cast<char>(slot.size());
        protoBody += slot;
        const std::string jsonBody = "{\"slot_id\":\"" + slot + "\"}";
        const char* paths[] = {"/ads/v2/GetAds", "/ad-logic/v3/GetAds",
                               "/ad-logic/GetAds", "/ads/v3/GetAds"};
        const char* hosts[] = {"https://spclient.wg.spotify.com",
                               "https://api-partner.spotify.com"};
        for (const char* host : hosts) {
          for (const char* path : paths) {
            for (int bodyKind = 0; bodyKind < 2; bodyKind++) {
              auto h = headers;
              h.push_back({"Content-Type",
                           bodyKind == 0 ? "application/x-protobuf"
                                         : "application/json"});
              h.push_back({"Accept", "application/json"});
              try {
                auto r = bell::HTTPClient::post(
                    std::string(host) + path, h,
                    bodyKind == 0
                        ? std::vector<uint8_t>(protoBody.begin(),
                                              protoBody.end())
                        : std::vector<uint8_t>(jsonBody.begin(),
                                              jsonBody.end()));
                if (r->statusCode() == 404 && r->body().empty())
                  continue; // the silent miss tells us nothing
                scan(std::string(host).substr(8, 12) + path +
                         (bodyKind == 0 ? "-proto" : "-json"),
                     std::string(r->body()), r->statusCode());
              } catch (const std::exception& e) {
                std::printf("-- %s%s -> error: %s\n", host, path, e.what());
              }
            }
          }
        }
      }

      // 6. Mercury affinity with slot-shaped subpaths.
      {
        for (const char* sub : {"audio-ad-internal", "ads/audio-ad-internal",
                                "slot/audio-ad-internal"}) {
          std::string hm = std::string("hm://affinity/v1/") + sub;
          auto [done, collected] = mercuryGet(*ctx->session, hm, 100);
          scan(std::string("affinity-") + sub, collected, done ? 200 : 0);
        }
      }

      // 7. The desktop's ad-logic service on spclient (GET said 405: the
      // routes exist and want POST). The desktop's own path strings mixed
      // versions (ad-logic/state, ad-logic/prefetch, ad-logic/v3/config),
      // so the matrix covers both; /ads/v3 on spclient too.
      {
        const std::string slot = "audio-ad-internal";
        std::string protoBody;
        protoBody += static_cast<char>(0x0a);
        protoBody += static_cast<char>(slot.size());
        protoBody += slot;
        const std::string jsonBody = "{\"slot_id\":\"" + slot + "\"}";
        const std::vector<std::string> paths = {
            "/ad-logic/get-slot", "/ad-logic/getSlot", "/ad-logic/get-ads",
            "/ad-logic/getAds", "/ad-logic/ads", "/ad-logic/fetch-ads",
            "/ad-logic/fetchAds", "/ad-logic/request-ads",
            "/ad-logic/next-ad", "/ad-logic/slot", "/ad-logic/available-ads",
            "/ad-logic/v3/state", "/ad-logic/state",
            "/ads/v2/GetAds", "/ads/v2/get-ads", "/ads/v3/GetAds",
            "/ads/v3/get-ads", "/ads/v2/slots", "/ads/v3/slots"};
        for (const std::string& path : paths) {
          for (int bodyKind = 0; bodyKind < 2; bodyKind++) {
            auto h = headers;
            h.push_back({"Content-Type",
                         bodyKind == 0 ? "application/x-protobuf"
                                       : "application/json"});
            h.push_back({"Accept", "application/json"});
            try {
              auto r = bell::HTTPClient::post(
                  "https://spclient.wg.spotify.com" + path, h,
                  bodyKind == 0
                      ? std::vector<uint8_t>(protoBody.begin(),
                                            protoBody.end())
                      : std::vector<uint8_t>(jsonBody.begin(),
                                            jsonBody.end()));
              if (r->statusCode() == 404 && r->body().empty())
                continue;
              scan(path.substr(1) +
                       (bodyKind == 0 ? "-proto" : "-json"),
                   std::string(r->body()), r->statusCode());
            } catch (const std::exception& e) {
              std::printf("-- %s -> error: %s\n", path.c_str(), e.what());
            }
          }
        }
      }

      // 8. ad-logic/prefetch is JSON-only and its ClientUpdate model wants
      // a "state" field. Feed it growing bodies and read the errors: the
      // service names what it expects.
      {
        const char* bodies[] = {
            "{}",
            "{\"state\":{}}",
            "{\"state\":{\"playback_id\":\"p1\","
            "\"context_uri\":\"spotify:playlist:37i9dQZF1DXcBWIGoYBM5M\","
            "\"position_ms\":0}}",
            "{\"state\":{\"current_track\":"
            "\"spotify:track:69kOkLUCkxIZYexIgSG8rq\"}}}"};
        for (int i = 0; i < 4; i++) {
          auto h = headers;
          h.push_back({"Content-Type", "application/json"});
          h.push_back({"Accept", "application/json"});
          try {
            auto r = bell::HTTPClient::post(
                "https://spclient.wg.spotify.com/ad-logic/prefetch", h,
                std::vector<uint8_t>(bodies[i], bodies[i] + strlen(bodies[i])));
            std::string body(r->body());
            std::printf("-- prefetch body %d -> HTTP %d, %zu bytes: %.220s\n",
                        i, r->statusCode(), body.size(), body.c_str());
            if (r->statusCode() == 200) {
              if (!writeFile(
                      prefix + "-prefetch-body" + std::to_string(i) + ".json",
                      body)) {
                writeFailed = true;
              }
            }
          } catch (const std::exception& e) {
            std::printf("-- prefetch body %d -> error: %s\n", i, e.what());
          }
        }
      }

      // 9. The ad's audio entry: the ogg one carries a bare file id. Does
      // it resolve through the same storage-resolve the tracks use, and is
      // the mp3 URL plain?
      {
        auto h = headers;
        h.push_back({"Content-Type", "application/json"});
        h.push_back({"Accept", "application/json"});
        const std::string stateBody = "{\"state\":{}}";
        auto r = bell::HTTPClient::post(
            "https://spclient.wg.spotify.com/ad-logic/prefetch", h,
            std::vector<uint8_t>(stateBody.begin(), stateBody.end()));
        auto json = nlohmann::json::parse(std::string(r->body()), nullptr,
                                          false);
        if (json.is_discarded() || !json.contains("pod")) {
          std::printf("== probe 9: no pod ==\n");
          return 0;
        }
        const auto& stream = json["pod"]["stream"];
        if (!stream.is_array() || stream.empty()) {
          std::printf("== probe 9: empty stream ==\n");
          return 0;
        }
        for (const auto& entry : stream) {
          for (const auto& a : entry.value("audio", nlohmann::json::array())) {
            const std::string mime = a.value("mimetype", "");
            const std::string file = a.value("media_file", "");
            std::printf("== ad audio: %s, file=%s, %d s ==\n",
                        mime.c_str(), file.c_str(),
                        a.value("duration_sec", 0));
            if (mime == "audio/ogg" && file.size() == 40) {
              // storage-resolve v2 for both ogg format enums.
              for (int fmt : {0, 1}) {
                auto sh = headers;
                const std::string url =
                    "https://spclient.wg.spotify.com/storage-resolve/v2/"
                    "files/audio/interactive/" +
                    std::to_string(fmt) + "/" + file;
                auto sr = bell::HTTPClient::get(url, sh);
                std::printf("   storage-resolve fmt %d -> HTTP %d, %zu bytes\n",
                            fmt, sr->statusCode(), sr->body().size());
                if (sr->statusCode() == 200 && !sr->body().empty()) {
                  std::string printable;
                  for (char c : std::string(sr->body()).substr(0, 300))
                    printable += ((unsigned char)c >= 0x20 &&
                                  (unsigned char)c < 0x7f)
                                     ? c
                                     : '.';
                  std::printf("   head: %.200s\n", printable.c_str());
                }
              }
              // The PlayPlay key path: the ad file id has the same 20-byte
              // shape a track's does. Does the license service know it?
              std::vector<uint8_t> adFileId(20);
              for (int b = 0; b < 20; b++)
                adFileId[b] =
                    static_cast<uint8_t>(std::stoul(file.substr(b * 2, 2),
                                                    nullptr, 16));
              cspot::PlayPlayKeyFetcher pplayFetcher(ctx);
              auto cipher = pplayFetcher.fetchCipher(
                  adFileId, keys.getAccessKey(), keys.getClientToken(),
                  []() { return true; });
              std::printf("   playplay key for the ad file: %s (outcome %d)\n",
                          cipher ? "yes" : "no",
                          (int)pplayFetcher.lastOutcome());
              // 11. The ad's ogg through the real pipeline: the cipher and
              // the storage-resolve CDN urls into a CDNAudioFile, then the
              // OggS magic - and where it sits (the 167-byte header question).
              if (cipher) {
                std::vector<std::string> cdnUrls;
                for (int fmt : {0}) {
                  auto sh = headers;
                  const std::string url =
                      "https://spclient.wg.spotify.com/storage-resolve/v2/"
                      "files/audio/interactive/" +
                      std::to_string(fmt) + "/" + file;
                  auto sr = bell::HTTPClient::get(url, sh);
                  if (sr->statusCode() != 200)
                    continue;
                  std::vector<uint8_t> body = sr->bytes();
                  StorageResolveResponse response =
                      StorageResolveResponse_init_zero;
                  struct ResponseGuard {
                    StorageResolveResponse& msg;
                    ~ResponseGuard() {
                      pb_release(StorageResolveResponse_fields, &msg);
                    }
                  } responseGuard{response};
                  pb_istream_t stream =
                      pb_istream_from_buffer(body.data(), body.size());
                  if (!pb_decode(&stream, StorageResolveResponse_fields,
                                 &response))
                    continue;
                  if (response.result != StorageResolveResponse_Result_CDN)
                    continue;
                  for (pb_size_t i = 0; i < response.cdnurl_count &&
                                        cdnUrls.size() < 8;
                       i++) {
                    if (response.cdnurl[i] != nullptr &&
                        response.cdnurl[i][0] != '\0')
                      cdnUrls.emplace_back(response.cdnurl[i]);
                  }
                }
                std::printf("   cdn urls: %zu\n", cdnUrls.size());
                if (!cdnUrls.empty()) {
                  cspot::CDNAudioFile audio(cdnUrls, {}, std::move(cipher));
                  audio.openStream();
                  std::vector<uint8_t> buf(4096);
                  auto n = audio.readBytes(buf.data(), buf.size());
                  const bool ogg = n >= 4 && buf[0] == 'O' && buf[1] == 'g' &&
                                   buf[2] == 'g' && buf[3] == 'S';
                  std::printf("   ad stream: read %zu bytes, OggS at head: %s\n",
                              n, ogg ? "yes" : "NO");
                  if (!ogg) {
                    std::vector<uint8_t> scan(8192);
                    auto sn = audio.readBytes(scan.data(), scan.size());
                    for (std::size_t k = 0; k + 4 <= sn; k++) {
                      if (scan[k] == 'O' && scan[k + 1] == 'g' &&
                          scan[k + 2] == 'g' && scan[k + 3] == 'S') {
                        std::printf("   OggS found %zu bytes into the read\n",
                                    k);
                        break;
                      }
                    }
                  }
                }
              }
            } else if (file.find("https://") == 0) {
              // The mp3 variant: a direct CDN URL - fetch its first bytes.
              // Bare headers: this is a response-supplied CDN, not the API,
              // so the bearer/client-token do not ride along.
              auto mh = bell::HTTPClient::Headers{};
              auto mr = bell::HTTPClient::get(file, mh);
              std::printf("   direct GET -> HTTP %d, %zu bytes\n",
                          mr->statusCode(), mr->body().size());
            }
          }
        }
      }

      // 10. The ClientUpdate state schema. With {"state":{}} the service
      // answers a fallback filler (max_ads 0); grow the state and read the
      // Jackson errors until the real fields surface. current_track is an
      // object (a bare string fails StateValueStringBuilder).
      {
        const char* states[] = {
            "{\"state\":{\"context_uri\":"
            "\"spotify:playlist:37i9dQZF1DXcBWIGoYBM5M\"}}",
            "{\"state\":{\"context_uri\":"
            "\"spotify:playlist:37i9dQZF1DXcBWIGoYBM5M\","
            "\"current_track\":{\"value\":"
            "\"spotify:track:69kOkLUCkxIZYexIgSG8rq\"}}}",
            "{\"state\":{\"context_uri\":"
            "\"spotify:playlist:37i9dQZF1DXcBWIGoYBM5M\","
            "\"current_track\":{\"value\":"
            "\"spotify:track:69kOkLUCkxIZYexIgSG8rq\"},"
            "\"playing\":false}}",
            "{\"state\":{\"context_uri\":"
            "\"spotify:playlist:37i9dQZF1DXcBWIGoYBM5M\","
            "\"current_track\":{\"value\":"
            "\"spotify:track:69kOkLUCkxIZYexIgSG8rq\"},"
            "\"playing\":true,\"position_ms\":0}}"};
        for (int i = 0; i < 4; i++) {
          auto h = headers;
          h.push_back({"Content-Type", "application/json"});
          h.push_back({"Accept", "application/json"});
          try {
            auto r = bell::HTTPClient::post(
                "https://spclient.wg.spotify.com/ad-logic/prefetch", h,
                std::vector<uint8_t>(states[i],
                                    states[i] + strlen(states[i])));
            std::string body(r->body());
            std::printf("-- state %d -> HTTP %d, %zu bytes: %s\n", i,
                        r->statusCode(), body.size(),
                        r->statusCode() == 200
                            ? body.substr(0, 130).c_str()
                            : body.c_str());
            if (r->statusCode() == 200) {
              if (!writeFile(prefix + "-state" + std::to_string(i) + ".json",
                             body)) {
                writeFailed = true;
              }
            }
          } catch (const std::exception& e) {
            std::printf("-- state %d -> error: %s\n", i, e.what());
          }
        }
      }

      // 12. The ad-logic call's identity: the filler came back tagged
      // _android_ (WebPlayer platform + the Linux UA). Try the desktop's own
      // platform header and compare what comes back.
      {
        for (const char* platform : {"WebPlayer", "Linux"}) {
          auto h = headers;
          for (auto& kv : h)
            if (kv.first == "App-Platform")
              kv.second = platform;
          h.push_back({"Content-Type", "application/json"});
          h.push_back({"Accept", "application/json"});
          const std::string bodyStr = "{\"state\":{}}";
          auto r = bell::HTTPClient::post(
              "https://spclient.wg.spotify.com/ad-logic/prefetch", h,
              std::vector<uint8_t>(bodyStr.begin(), bodyStr.end()));
          auto json = nlohmann::json::parse(std::string(r->body()),
                                            nullptr, false);
          std::printf("-- platform %s -> HTTP %d", platform,
                      r->statusCode());
          if (!json.is_discarded() && json.contains("pod")) {
            const auto& s = json["pod"]["stream"];
            if (s.is_array() && !s.empty()) {
              std::printf(", ad id %s, clickthrough %.90s",
                          s[0].value("id", "?").c_str(),
                          s[0].value("clickthrough", "").c_str());
            }
            const auto rt = json.value("realtime_decision", nlohmann::json{});
            if (rt.is_object() && rt.contains("max_ads"))
              std::printf(", realtime max_ads %d", rt["max_ads"].get<int>());
          }
          std::printf("\n");
        }
      }

      // 13. The aet pixels: a plain GET answered 400 with the full header
      // set. Try bare and UA-only to find what the pixel endpoint wants.
      {
        auto h = headers;
        h.push_back({"Content-Type", "application/json"});
        const std::string bodyStr = "{\"state\":{}}";
        auto r = bell::HTTPClient::post(
            "https://spclient.wg.spotify.com/ad-logic/prefetch", h,
            std::vector<uint8_t>(bodyStr.begin(), bodyStr.end()));
        auto json = nlohmann::json::parse(std::string(r->body()), nullptr,
                                          false);
        if (!json.is_discarded() && json.contains("pod")) {
          const auto& s = json["pod"]["stream"];
          if (s.is_array() && !s.empty()) {
            const auto ev = s[0].value("tracking_events", json);
            const std::string url =
                ev.contains("started") && ev["started"].is_array() &&
                        !ev["started"].empty()
                    ? ev["started"][0].get<std::string>()
                    : std::string();
            if (!url.empty() && cspot::AdFetch::isSafeHttpsUrl(url)) {
              // Never forward Authorization or client-token to response-
              // supplied tracking hosts; test only non-credential headers.
              bell::HTTPClient::Headers safeHeaders = {
                  {"User-Agent", cspot::userAgent},
                  {"App-Platform", "WebPlayer"},
                  {"Spotify-App-Version",
                   std::to_string(cspot::appVersionCode)}};
              std::printf("-- pixel url: %.80s\n", url.c_str());
              auto p1 = bell::HTTPClient::get(url, safeHeaders);
              std::printf("-- pixel platform headers -> HTTP %d\n",
                          p1->statusCode());
              auto p2 = bell::HTTPClient::get(url, {});
              std::printf("-- pixel bare -> HTTP %d\n", p2->statusCode());
              bell::HTTPClient::Headers ua = {
                  {"User-Agent", cspot::userAgent}};
              auto p3 = bell::HTTPClient::get(url, ua);
              std::printf("-- pixel UA-only -> HTTP %d\n", p3->statusCode());
              auto p4 = bell::HTTPClient::post(url, safeHeaders, {});
              std::printf("-- pixel POST -> HTTP %d\n", p4->statusCode());
              auto p5 = bell::HTTPClient::post(
                  url, safeHeaders,
                  std::vector<uint8_t>{'{', '}'});
              std::printf("-- pixel POST body -> HTTP %d\n",
                          p5->statusCode());
              bell::HTTPClient::Headers img = {{"Accept", "image/*"}};
              auto p6 = bell::HTTPClient::get(url, img);
              std::printf("-- pixel Accept-image -> HTTP %d\n",
                          p6->statusCode());
              bell::HTTPClient::Headers ref = {
                  {"Referer", "https://open.spotify.com/"}};
              auto p7 = bell::HTTPClient::get(url, ref);
              std::printf("-- pixel Referer -> HTTP %d\n",
                          p7->statusCode());
              auto p8 = bell::HTTPClient::get("https://aet.spotify.com/v2/t",
                                              safeHeaders);
              std::printf("-- pixel no-query -> HTTP %d\n",
                          p8->statusCode());
            }
          }
        }
      }
      return writeFailed ? 6 : 0;
    }

    // Debug probe: print the tokens and exit (POC iteration aid).
    if (printTokens) {
      cspot::AccessKeyFetcher fetcher(ctx);
      for (int i = 0; i < 10; i++) {
        auto access = fetcher.getAccessKey();
        auto client = fetcher.getClientToken();
        if (!access.empty() && !client.empty()) {
          std::printf("access-key: %s\n", access.c_str());
          std::printf("client-token: %s\n", client.c_str());
          return 0;
        }
        std::this_thread::sleep_for(std::chrono::seconds(2));
      }
      std::printf("access-key: %s\n", fetcher.getAccessKey().c_str());
      std::printf("client-token: %s\n", fetcher.getClientToken().c_str());
      return 0;
    }

    // --- one track through the real queue ---
    auto playbackState = std::make_shared<cspot::PlaybackState>(ctx);
    cspot::TrackQueue queue(ctx, playbackState);

    cspot::TrackReference ref;
    ref.uri = trackUri;
    ref.decodeURI();
    playbackState->remoteTracks = {ref};
    playbackState->innerFrame.state.has_playing_track_index = true;
    playbackState->innerFrame.state.playing_track_index = 0;
    queue.updateTracks(0, true);

    std::shared_ptr<cspot::QueuedTrack> track;
    int offset = 0;
    for (int i = 0; i < 600; i++) {  // a minute at worst
      // Mercury responses wait in the session's queue until someone pumps
      // them (LocalEngine::pump does this in the app).
      ctx->session->handlePacket(100);
      if (!track) {
        track = queue.consumeTrack(nullptr, offset);
      }
      if (track && (track->state == cspot::QueuedTrack::State::READY ||
                   track->state == cspot::QueuedTrack::State::FAILED)) {
        break;
      }
    }

    if (!track || track->state != cspot::QueuedTrack::State::READY) {
      std::printf("== track FAILED (state %d, reason %d) ==\n",
                  track ? (int)track->state.load() : -1,
                  track ? (int)track->failReason.load() : -1);
      return 2;
    }
    std::printf("== track READY: %s ==\n",
                track->trackInfo.name.c_str());

    // --- decrypt the first bytes of the CDN stream ---
    auto audio = track->getAudioFile();
    audio->openStream();

    // spot5: the stream opened - enqueue the track-start event the way
    // TrackPlayer does; telemetryTask publishes it.
    queue.noteTrackStarted(track);

    const bool expectFlac =
        track->getFileFormat() == AudioFormat_FLAC_FLAC ||
        track->getFileFormat() == AudioFormat_FLAC_FLAC_24BIT;
    std::vector<uint8_t> buf(4096);
    auto n = audio->readBytes(buf.data(), buf.size());
    const bool magicOk =
        expectFlac
            ? (n >= 4 && buf[0] == 'f' && buf[1] == 'L' && buf[2] == 'a' &&
               buf[3] == 'C')
            : (n >= 4 && buf[0] == 'O' && buf[1] == 'g' && buf[2] == 'g' &&
               buf[3] == 'S');
    std::printf("== read %zu of %zu bytes, %s magic: %s (format %d), head: ", n,
                audio->getSize(), expectFlac ? "FLAC" : "OGG",
                magicOk ? "yes" : "NO",
                static_cast<int>(track->getFileFormat()));
    for (int i = 0; i < 8 && i < (int)n; i++)
      std::printf("%02x", buf[i]);
    std::printf(" ==\n");
    if (!magicOk && !expectFlac) {
      // Where in the decrypted stream does "OggS" actually appear?
      std::vector<uint8_t> scan(8192);
      auto sn = audio->readBytes(scan.data(), scan.size());
      for (std::size_t k = 0; k + 4 <= sn; k++) {
        if (scan[k] == 'O' && scan[k + 1] == 'g' && scan[k + 2] == 'g' &&
            scan[k + 3] == 'S') {
          std::printf("== OggS found %zu bytes into the read (abs offset %zu) ==\n",
                      k, 167 + k);
          break;
        }
      }
    }

    // A little further in, to be sure the whole stream decrypts, not just
    // the first chunk.
    std::vector<uint8_t> mid(4096);
    audio->seek(audio->getSize() / 2);
    auto m = audio->readBytes(mid.data(), mid.size());
    std::printf("== mid-track read %zu bytes (sanity) ==\n", m);

    return magicOk ? 0 : 3;
  } catch (const std::exception& e) {
    std::printf("== error: %s ==\n", e.what());
    return 4;
  }
}