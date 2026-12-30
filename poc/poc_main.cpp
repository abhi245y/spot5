// poc_main.cpp - the one-track proof for the PlayPlay key path.
//
// Logs in with Spot5's stored credentials, queues a single track through
// cspot's own TrackQueue (so the PlayPlay-first wiring in processTrack is
// what runs), waits for the track to become READY, then reads and decrypts
// the first bytes from the CDN and checks for the OGG magic.
//
//   poc [creds.json] [track-uri] [x509-bundle] [client-id]
//
// Exit codes: 0 audio came out, 1 login failed, 2 the track failed.

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "AccessKeyFetcher.h"
#include "BellLogger.h"
#include "CDNAudioFile.h"
#include "CSpotContext.h"
#include "LoginBlob.h"
#include "PlaybackState.h"
#include "pplay/playplay_derive.h"
#include "TrackQueue.h"
#include "TrackReference.h"
#include "X509Bundle.h"

static std::string readFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw std::runtime_error("cannot open " + path);
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  bell::setDefaultLogger();

  bool printTokens = false;
  std::vector<std::string> positional;
  for (int i = 1; i < argc; i++) {
    if (std::string(argv[i]) == "--print-tokens") {
      printTokens = true;
    } else {
      positional.push_back(argv[i]);
    }
  }

  const std::string credsPath =
      positional.size() > 0 ? positional[0] : "poc/cspot-creds.json";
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
    std::printf("== auth OK: %s ==\n", blob->username.c_str());

    ctx->session->startTask();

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

    std::vector<uint8_t> buf(4096);
    auto n = audio->readBytes(buf.data(), buf.size());
    const bool ogg = n >= 4 && buf[0] == 'O' && buf[1] == 'g' &&
                     buf[2] == 'g' && buf[3] == 'S';
    std::printf("== read %zu of %zu bytes, OGG magic: %s, head: ", n,
                audio->getSize(), ogg ? "yes" : "NO");
    for (int i = 0; i < 8 && i < (int)n; i++)
      std::printf("%02x", buf[i]);
    std::printf(" ==\n");
    if (!ogg) {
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

    return ogg ? 0 : 3;
  } catch (const std::exception& e) {
    std::printf("== error: %s ==\n", e.what());
    return 4;
  }
}