// spot5 - host tests for TrackQueue lossless selection and fallback:
//   - 24BIT + FLAC offered -> FLAC_FLAC_24BIT chosen
//   - FLAC only offered -> FLAC_FLAC chosen
//   - no lossless capability -> skip offers, legacy 320 or capped 160
//   - PlayPlay license refusal (403) on 24BIT -> falls back to FLAC_FLAC
//     without latching playPlayRetired
//   - PlayPlay license refusal (403) on both 24BIT and FLAC -> falls back to
//     legacy 320 (premium) or capped 160 (non-premium), and remembers refusals
//     on the QueuedTrack so retries never re-ask
//   - waits for the access key before fetching extended-metadata offers
//   - legacy OGG formats (0/1/2) bypass extended-metadata completely
//   - delayed PRODUCT_INFO enables lossless on the next track
//   - 429s on offers -> legacy 320
//   - 429s on licenses -> the track is held and keeps its file; a hold that
//     is cancelled or takes too long sends nothing more
//   - a held track that is picked again, a seek, a quality change, another
//     device taking over, and Previous after a hold
//   - session refusal memory, replay cache and storage failure fallback
// SPDX-License-Identifier: GPL-3.0-or-later

#include "cspot_stubs.hpp"

namespace {

struct RunResult {
  std::shared_ptr<cspot::QueuedTrack> track;
  int offersRequests = 0;
  std::vector<std::string> playPlayFileHexes;
  std::string lastStorageResolveUrl;
  std::chrono::steady_clock::duration licenseGap{};
  std::vector<uint8_t> offersRequest;
};

struct RunOptions {
  bool replay = false;
  int offersStatus = 200;
  int refusedStatus = 403;
  int refusals = 1 << 30;  // after so many the refused files are granted
  int waitSeconds = 5;
  int failFlacStorage = 0; // storage-resolve status for the FLAC files
  const char* productAfterRetirement = nullptr;
  const char* uri = kTrackUri;
};

RunResult runSingleTrack(
    std::shared_ptr<cspot::Context> ctx,
    const std::vector<std::pair<AudioFormat, std::vector<uint8_t>>>& legacyFiles,
    const std::vector<std::pair<int, std::vector<uint8_t>>>& offers,
    const std::vector<std::vector<uint8_t>>& refusedFileIds,
    RunOptions options = {}) {
  RunResult out;
  cspot::TrackReference ref;
  ref.uri = options.uri;
  ref.decodeURI();

  const auto trackProto = buildTrackProto(ref.gid, legacyFiles);
  {
    std::scoped_lock lock(gHookMutex);
    gMercuryMeta = [trackProto](const std::string&) { return trackProto; };
  }

  const std::string offersBody = buildOffersReply(ref.uri, offers);
  const std::string resolveBody =
      buildStorageResolveReply("https://cdn.test/audio");

  std::mutex statsMu;
  std::chrono::steady_clock::time_point lastLicense;
  bell::HTTPClient::handler = [&](const std::string& method,
                                  const std::string& url,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>& body)
      -> bell::HTTPClient::StubReply {
    if (url.find("/extended-metadata/v0/extended-metadata") !=
        std::string::npos) {
      assert(method == "POST");
      // A silent server must not outlast the lossless phase.
      assert(bell::HTTPClient::lastPostDeadline <=
             std::chrono::steady_clock::now() + std::chrono::seconds(8));
      std::scoped_lock lock(statsMu);
      ++out.offersRequests;
      out.offersRequest = body;
      return {options.offersStatus, offersBody, offersBody.size(), {}};
    }
    if (url.find("/playplay/v1/key/") != std::string::npos) {
      assert(method == "POST");
      const auto pos = url.rfind('/');
      const std::string fileHex = url.substr(pos + 1);
      {
        std::scoped_lock lock(statsMu);
        const auto now = std::chrono::steady_clock::now();
        out.licenseGap = now - lastLicense;
        lastLicense = now;
        out.playPlayFileHexes.push_back(fileHex);
      }
      for (const auto& refused : refusedFileIds) {
        if (bytesToHexString(refused) == fileHex && options.refusals > 0) {
          --options.refusals;
          return {options.refusedStatus, "refused", 7, {}};
        }
      }
      return {200, validPlayPlayReply(), 24, {}};
    }
    if (url.find("/storage-resolve/v2/files/audio/interactive/") !=
        std::string::npos) {
      assert(method == "GET");
      {
        std::scoped_lock lock(statsMu);
        out.lastStorageResolveUrl = url;
      }
      if (options.failFlacStorage != 0 &&
          (url.find("/interactive/22/") != std::string::npos ||
           url.find("/interactive/16/") != std::string::npos)) {
        return {options.failFlacStorage, "", 0, {}};
      }
      return {200, resolveBody, resolveBody.size(), {}};
    }
    return {404, "", 0, {}};
  };

  auto playbackState = std::make_shared<cspot::PlaybackState>(ctx);
  cspot::TrackQueue queue(ctx, playbackState);

  playbackState->remoteTracks = {ref};
  playbackState->innerFrame.state.has_playing_track_index = true;
  playbackState->innerFrame.state.playing_track_index = 0;
  auto load = [&]() {
    queue.updateTracks(0, true);
    int offset = 0;
    auto track = queue.consumeTrack(nullptr, offset);
    assert(track);
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(options.waitSeconds);
    while (track->state != cspot::QueuedTrack::State::READY &&
           track->state != cspot::QueuedTrack::State::FAILED &&
           std::chrono::steady_clock::now() < deadline) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return track;
  };
  out.track = load();
  if (options.replay) {
    assert(out.track->state == cspot::QueuedTrack::State::READY);
    auto second = load();
    assert(second != out.track);
    assert(second->state == cspot::QueuedTrack::State::READY);
    assert(second->usedPlayPlay());
  }
  if (options.productAfterRetirement) {
    assert(out.track->state == cspot::QueuedTrack::State::FAILED);
    assert(out.track->failReason == cspot::TrackFailure::Reason::KEY_OUTDATED);
    {
      std::scoped_lock lock(gHookMutex);
      gProductInfoXml = options.productAfterRetirement;
    }
    ctx->session->handlePacket(0);
    assert(ctx->session->getLosslessCapable());
    auto second = load();
    assert(second != out.track);
    assert(second->state == cspot::QueuedTrack::State::FAILED);
    assert(second->failReason == cspot::TrackFailure::Reason::KEY_OUTDATED);
    assert(second->getFileFormat() == AudioFormat_OGG_VORBIS_320);
  }

  queue.stopTask();
  return out;
}

void testSelectionMatrix() {
  const auto id24 = makeFileId(0x24);
  const auto id16 = makeFileId(0x16);
  const auto id320 = makeFileId(0x32);
  const auto id160 = makeFileId(0x10);
  const auto id96 = makeFileId(0x09);

  const std::vector<std::pair<AudioFormat, std::vector<uint8_t>>> legacy = {
      {AudioFormat_OGG_VORBIS_320, id320},
      {AudioFormat_OGG_VORBIS_160, id160},
      {AudioFormat_OGG_VORBIS_96, id96},
  };

  // 1. 24BIT + FLAC offered -> 24BIT chosen.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    assert(ctx->session->getLosslessCapable());
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_FLAC_FLAC, id16}, {AudioFormat_FLAC_FLAC_24BIT, id24}},
        {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 1);
    const auto header = lpField(0x0a, "US") + lpField(0x12, "premium") +
                        lpField(0x1a, std::string(16, 0x42));  // stub RNG
    const auto entity = lpField(0x0a, kTrackUri) +
                        lpField(0x12, varintField(0x08, 5));
    assert(std::string(res.offersRequest.begin(), res.offersRequest.end()) ==
           lpField(0x0a, header) + lpField(0x12, entity));
    assert(res.track->getFileFormat() == AudioFormat_FLAC_FLAC_24BIT);
    assert(res.track->getFileId() == id24);
    assert(res.track->trackInfo.fileFormat == AudioFormat_FLAC_FLAC_24BIT);
    assert(res.playPlayFileHexes.size() == 1);
    assert(res.playPlayFileHexes[0] == bytesToHexString(id24));
    assert(res.lastStorageResolveUrl.find("/interactive/22/" +
                                          bytesToHexString(id24)) !=
           std::string::npos);
  }

  // 2. FLAC only offered -> FLAC chosen.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_OGG_VORBIS_320, id320}, {AudioFormat_FLAC_FLAC, id16}},
        {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 1);
    assert(res.track->getFileFormat() == AudioFormat_FLAC_FLAC);
    assert(res.track->getFileId() == id16);
    assert(res.track->trackInfo.fileFormat == AudioFormat_FLAC_FLAC);
    assert(res.playPlayFileHexes.size() == 1);
    assert(res.playPlayFileHexes[0] == bytesToHexString(id16));
    assert(res.lastStorageResolveUrl.find("/interactive/16/" +
                                          bytesToHexString(id16)) !=
           std::string::npos);
  }

  // 3. Premium without lossless -> skip offers, legacy 320.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPremium);
    assert(!ctx->session->getLosslessCapable());
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_OGG_VORBIS_320, id320},
         {AudioFormat_OGG_VORBIS_160, id160}},
        {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 0);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(res.track->getFileId() == id320);
    assert(res.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_320);
  }

  // 4. Free without lossless -> skip offers, capped legacy 160.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlFree);
    assert(!ctx->session->getLosslessCapable());
    auto res = runSingleTrack(ctx, legacy, {}, {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 0);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_160);
    assert(res.track->getFileId() == id160);
    assert(res.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_160);
  }

  // 5. License refusal on 24BIT -> falls back to FLAC_FLAC without latching
  //    playPlayRetired.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_FLAC_FLAC_24BIT, id24}, {AudioFormat_FLAC_FLAC, id16}},
        {id24}, {.replay = true});
    assert(res.offersRequests == 1);  // replay inside the TTL
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.track->getFileFormat() == AudioFormat_FLAC_FLAC);
    assert(res.track->getFileId() == id16);
    assert(res.track->trackInfo.fileFormat == AudioFormat_FLAC_FLAC);
    assert(res.playPlayFileHexes.size() >= 2);
    assert(res.playPlayFileHexes[0] == bytesToHexString(id24));
    assert(res.playPlayFileHexes[1] == bytesToHexString(id16));
  }

  // 6a. License refusal on both 24BIT and FLAC -> legacy 320 on premium.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_FLAC_FLAC_24BIT, id24}, {AudioFormat_FLAC_FLAC, id16}},
        {id24, id16}, {.replay = true});
    assert(res.offersRequests == 1);  // replay inside the TTL
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(res.track->getFileId() == id320);
    assert(res.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_320);
    assert(res.playPlayFileHexes.size() >= 3);
    assert(res.playPlayFileHexes[0] == bytesToHexString(id24));
    assert(res.playPlayFileHexes[1] == bytesToHexString(id16));
    assert(res.playPlayFileHexes[2] == bytesToHexString(id320));

    // Refusals are remembered on the QueuedTrack: re-applying the same offers
    // must not re-select 24BIT or FLAC.
    cspot::AudioFilesFetcher::Result repeated;
    repeated.offers.push_back({AudioFormat_FLAC_FLAC_24BIT, id24, 1500000});
    repeated.offers.push_back({AudioFormat_FLAC_FLAC, id16, 950000});
    assert(res.track->stepApplyLosslessOffers(repeated));
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
  }

  // 6b. License refusal on both 24BIT and FLAC on free -> free cap does not
  //     block FLAC attempt, and legacy fallback caps at 160.
  {
    // Give this synthetic free account lossless so it reaches the refusals.
    constexpr const char* kXmlFreeLossless =
        "<?xml version=\"1.0\"?><products><product><type>free</type>"
        "<audio-quality>2</audio-quality></product></products>";
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlFreeLossless);
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_FLAC_FLAC_24BIT, id24}, {AudioFormat_FLAC_FLAC, id16}},
        {id24, id16});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_160);
    assert(res.track->getFileId() == id160);
    assert(res.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_160);
    assert(res.playPlayFileHexes.size() == 3);
    assert(res.playPlayFileHexes[0] == bytesToHexString(id24));
    assert(res.playPlayFileHexes[1] == bytesToHexString(id16));
    assert(res.playPlayFileHexes[2] == bytesToHexString(id160));
  }

  // 7a. Waits for the access key before fetching offers.
  {
    gAccessKeyDelay.store(2);
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC_24BIT, kXmlPlatinum);
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_FLAC_FLAC_24BIT, id24}, {AudioFormat_FLAC_FLAC, id16}},
        {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 1);
    assert(res.track->getFileFormat() == AudioFormat_FLAC_FLAC_24BIT);
    assert(gAccessKeyDelay.load() == 0);
  }

  // 7b. Legacy OGG path (320 / 160) never hits extended-metadata.
  {
    auto ctx = makeCtx(AudioFormat_OGG_VORBIS_320, kXmlPremium);
    auto res = runSingleTrack(
        ctx, legacy, {{AudioFormat_FLAC_FLAC_24BIT, id24}}, {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 0);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(res.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_320);
  }
  {
    auto ctx = makeCtx(AudioFormat_OGG_VORBIS_320, kXmlFree);
    auto res = runSingleTrack(
        ctx, legacy, {{AudioFormat_FLAC_FLAC_24BIT, id24}}, {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 0);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_160);
    assert(res.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_160);
  }

  // 8. Before PRODUCT_INFO -> capped legacy 160. Once Platinum is confirmed,
  //    the next track in the same session takes FLAC.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, "");
    assert(ctx->session->getAccountType().empty());
    assert(!ctx->session->getLosslessCapable());
    auto first = runSingleTrack(ctx, legacy, {{AudioFormat_FLAC_FLAC, id16}}, {});
    assert(first.track->state == cspot::QueuedTrack::State::READY);
    assert(first.offersRequests == 0);
    assert(first.track->getFileFormat() == AudioFormat_OGG_VORBIS_160);
    assert(first.track->getFileId() == id160);

    {
      std::scoped_lock lock(gHookMutex);
      gProductInfoXml = kXmlPlatinum;
    }
    ctx->session->handlePacket(0);
    assert(ctx->session->getLosslessCapable());
    auto next = runSingleTrack(ctx, legacy, {{AudioFormat_FLAC_FLAC, id16}}, {});
    assert(next.track->state == cspot::QueuedTrack::State::READY);
    assert(next.offersRequests == 1);
    assert(next.track->getFileFormat() == AudioFormat_FLAC_FLAC);
    assert(next.track->getFileId() == id16);
    assert(first.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_160);
  }

  // 9. Offers always return 429 -> exhaust the retries, then take legacy 320.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(
        ctx, legacy, {{AudioFormat_FLAC_FLAC, id16}}, {},
        {.offersStatus = 429, .waitSeconds = 15});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 4);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(res.track->getFileId() == id320);
    assert(res.playPlayFileHexes.size() == 1);
    assert(res.playPlayFileHexes[0] == bytesToHexString(id320));
  }

  const std::vector<std::pair<int, std::vector<uint8_t>>> both = {
      {AudioFormat_FLAC_FLAC_24BIT, id24}, {AudioFormat_FLAC_FLAC, id16}};
  const std::vector<std::string> directFallback = {bytesToHexString(id24),
                                                    bytesToHexString(id320)};

  // 10. A 429 holds the track, and the same FLAC file is asked for again. No
  //     Ogg license, and nothing counts against FLAC. The second round is
  //     held for longer than the whole lossless phase may take.
  for (const auto& [baseMs, refusals] : {std::pair{50, 3}, {8500, 1}}) {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    ctx->licenseCooldown->baseMs = baseMs;
    auto res = runSingleTrack(ctx, legacy, both, {id24},
                              {.refusedStatus = 429,
                               .refusals = refusals,
                               .waitSeconds = 15});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 1);
    assert(res.track->getFileFormat() == AudioFormat_FLAC_FLAC_24BIT);
    assert(res.track->getFileId() == id24);
    assert(res.playPlayFileHexes ==
           std::vector<std::string>(refusals + 1, bytesToHexString(id24)));
    // Doubled with every refusal.
    assert(res.licenseGap >=
           std::chrono::milliseconds(baseMs << (refusals - 1)));
    assert(ctx->exhaustedFlacTracks == 0);
    assert(!ctx->losslessDisabled);
  }

  // 10b. The same for an Ogg file, and it does not retire PlayPlay.
  {
    auto ctx = makeCtx(AudioFormat_OGG_VORBIS_320, kXmlPremium);
    ctx->licenseCooldown->baseMs = 50;
    auto res = runSingleTrack(ctx, legacy, {}, {id320},
                              {.refusedStatus = 429, .refusals = 2});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.track->usedPlayPlay());
    assert(res.playPlayFileHexes ==
           std::vector<std::string>(3, bytesToHexString(id320)));
  }

  // 11. Two all-refused tracks in one session -> no offers on the third.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    for (const char* uri : {kTrackUri, kSecondUri}) {
      auto res = runSingleTrack(ctx, legacy, both, {id24, id16}, {.uri = uri});
      assert(res.offersRequests == 1);
      assert(res.track->state == cspot::QueuedTrack::State::READY);
      assert(res.track->getFileId() == id320);
      assert(res.playPlayFileHexes.size() == 3);
    }
    assert(ctx->losslessDisabled);
    auto third = runSingleTrack(ctx, legacy, both, {}, {.uri = kThirdUri});
    assert(third.offersRequests == 0);
    assert(third.track->state == cspot::QueuedTrack::State::READY);
    assert(third.track->getFileId() == id320);
  }

  // 12. A legacy 403 retires PlayPlay before Platinum is confirmed. Neither
  //     that session nor a missing installation can use FLAC offers.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPremium);
    auto res = runSingleTrack(ctx, legacy, both, {id320},
                              {.productAfterRetirement = kXmlPlatinum});
    assert(res.offersRequests == 0);
    assert(res.playPlayFileHexes == std::vector{bytesToHexString(id320)});

    gResourcesReady = false;
    auto disabled = runSingleTrack(ctx, legacy, both, {});
    gResourcesReady = true;
    assert(disabled.offersRequests == 0);
    assert(disabled.playPlayFileHexes.empty());
    assert(disabled.track->getFileId() == id320);
  }

  // 13. Storage 500s after the FLAC license -> license and resolve 320, and
  //     a flaky network is not a FLAC refusal: the switch stays on.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(ctx, legacy, both, {}, {.failFlacStorage = 500});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(res.track->usedPlayPlay());
    assert(res.playPlayFileHexes == directFallback);
    assert(res.lastStorageResolveUrl.ends_with("/2/" + bytesToHexString(id320)));
    assert(ctx->exhaustedFlacTracks == 0);
    assert(!ctx->losslessDisabled);
    auto second = runSingleTrack(ctx, legacy, both, {},
                                 {.failFlacStorage = 500, .uri = kSecondUri});
    assert(second.track->state == cspot::QueuedTrack::State::READY);
    assert(second.playPlayFileHexes == directFallback);
    assert(ctx->exhaustedFlacTracks == 0);
    assert(!ctx->losslessDisabled);
    // A third track still tries FLAC: two 500s were the network, not a no.
    auto third = runSingleTrack(ctx, legacy, both, {}, {.uri = kThirdUri});
    assert(third.offersRequests == 1);
    assert(third.track->getFileId() == id24);
  }

  // 13b. Storage saying no (404) counts: two of them switch lossless off for
  //      the session, and a URI that exhausted itself skips the FLAC asks.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto first =
        runSingleTrack(ctx, legacy, both, {}, {.failFlacStorage = 404});
    assert(first.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(ctx->exhaustedFlacTracks == 1);
    assert(!ctx->losslessDisabled);
    // The same URI exhausted itself: the offers cache holds the reply and
    // the skip goes straight to legacy.
    auto replay =
        runSingleTrack(ctx, legacy, both, {}, {.failFlacStorage = 404});
    assert(replay.offersRequests == 0);
    assert(replay.track->getFileId() == id320);
    assert(ctx->exhaustedFlacTracks == 1);
    auto second = runSingleTrack(ctx, legacy, both, {},
                                {.failFlacStorage = 404, .uri = kSecondUri});
    assert(second.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(ctx->losslessDisabled);
    auto third = runSingleTrack(ctx, legacy, both, {}, {.uri = kThirdUri});
    assert(third.offersRequests == 0);
    assert(third.track->getFileId() == id320);
  }

  // 14. Malformed and network replies skip 16-bit without retiring lossless.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    for (int status : {200, 500}) {
      auto res = runSingleTrack(ctx, legacy, both, {id24},
                                {.refusedStatus = status});
      assert(res.track->state == cspot::QueuedTrack::State::READY);
      assert(res.playPlayFileHexes == directFallback);
      if (status == 500) {
        assert(res.licenseGap >= std::chrono::milliseconds(900));
      }
    }
    assert(!ctx->losslessDisabled);
  }

  // 15a. Replaying a refused track cannot turn lossless off by itself.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(ctx, legacy, both, {id24, id16}, {.replay = true});
    assert(res.offersRequests == 1);
    assert(ctx->exhaustedFlacTracks == 1);
    assert(!ctx->losslessDisabled);
  }

  // 15b. Even two different tracks with no FLAC offers say nothing about
  //      whether this session can play FLAC.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    for (const char* uri : {kTrackUri, kSecondUri}) {
      auto res = runSingleTrack(ctx, legacy, {}, {}, {.uri = uri});
      assert(res.offersRequests == 1);
      assert(res.track->state == cspot::QueuedTrack::State::READY);
      assert(res.track->getFileId() == id320);
    }
    assert(ctx->exhaustedFlacTracks == 0);
    auto third = runSingleTrack(ctx, legacy, both, {}, {.uri = kThirdUri});
    assert(third.track->state == cspot::QueuedTrack::State::READY);
    assert(third.track->getFileId() == id24);
  }

  // 15c. A working FLAC breaks the run of refusals.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    runSingleTrack(ctx, legacy, both, {id24, id16});
    assert(ctx->exhaustedFlacTracks == 1);
    auto second = runSingleTrack(ctx, legacy, both, {}, {.uri = kSecondUri});
    assert(second.track->state == cspot::QueuedTrack::State::READY);
    assert(second.track->getFileId() == id24);
    assert(ctx->exhaustedFlacTracks == 0);
    runSingleTrack(ctx, legacy, both, {id24, id16}, {.uri = kThirdUri});
    assert(ctx->exhaustedFlacTracks == 1);
    assert(!ctx->losslessDisabled);
  }

  // 16. A stream failure after READY disables lossless only for FLAC.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto flac = runSingleTrack(ctx, legacy, both, {});
    assert(flac.track->state == cspot::QueuedTrack::State::READY);
    flac.track->noteStreamFailure();
    auto next = runSingleTrack(ctx, legacy, both, {});
    assert(next.offersRequests == 0);
    assert(next.track->getFileId() == id320);

    auto fresh = makeCtx(AudioFormat_FLAC_FLAC, kXmlPremium);
    auto ogg = runSingleTrack(fresh, legacy, both, {});
    ogg.track->noteStreamFailure();
    assert(!fresh->losslessDisabled);
  }
}

// A dies at the decoder after B and C have already loaded as FLAC. The
// player must get fresh copies of B and C, not three failures in a row.
void testPreloadFallback() {
  auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
  auto playback = std::make_shared<cspot::PlaybackState>(ctx);
  auto& refs = playback->remoteTracks;
  for (const char* uri : {kTrackUri, kSecondUri, kThirdUri}) {
    auto& ref = refs.emplace_back();
    ref.uri = uri;
    ref.decodeURI();
  }
  {
    std::scoped_lock lock(gHookMutex);
    gMercuryMeta = [refs](const std::string& url) {
      for (const auto& ref : refs) {
        if (url.ends_with(bytesToHexString(ref.gid))) {
          return buildTrackProto(
              ref.gid, {{AudioFormat_OGG_VORBIS_320, makeFileId(0x32)}});
        }
      }
      return std::vector<uint8_t>{};
    };
  }
  bell::HTTPClient::handler = [refs](const std::string&, const std::string& url,
                                     const bell::HTTPClient::Headers&,
                                     const std::vector<uint8_t>& body)
      -> bell::HTTPClient::StubReply {
    if (url.find("/extended-metadata/") != std::string::npos) {
      const std::string request(body.begin(), body.end());
      for (const auto& ref : refs) {
        if (request.find(ref.uri) != std::string::npos) {
          auto offers = buildOffersReply(
              ref.uri, {{AudioFormat_FLAC_FLAC, makeFileId(0x16)}});
          return {200, offers, offers.size(), {}};
        }
      }
    } else if (url.find("/playplay/") != std::string::npos) {
      return {200, validPlayPlayReply(), 24, {}};
    } else if (url.find("/storage-resolve/") != std::string::npos) {
      return {200, buildStorageResolveReply("https://cdn.test/audio"), 0, {}};
    }
    return {404, "", 0, {}};
  };

  cspot::TrackQueue queue(ctx, playback);
  playback->innerFrame.state.has_playing_track_index = true;
  playback->innerFrame.state.playing_track_index = 0;
  queue.updateTracks(0, true);
  int first = 0;  // the song at the head of the queue
  auto ready = [&](std::shared_ptr<cspot::QueuedTrack> prev, int index,
                   AudioFormat format) {
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(5);
    int offset = 0;
    std::shared_ptr<cspot::QueuedTrack> track;
    while (std::chrono::steady_clock::now() < deadline) {
      if (!track) {
        track = queue.consumeTrack(prev, offset);
      }
      if (track && track->state == cspot::QueuedTrack::State::READY) {
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    assert(track && track->state == cspot::QueuedTrack::State::READY);
    assert(offset == index - first && track->ref.uri == refs[index].uri);
    assert(track->getFileFormat() == format);
    return track;
  };
  auto a = ready(nullptr, 0, AudioFormat_FLAC_FLAC);
  auto b = ready(a, 1, AudioFormat_FLAC_FLAC);

  // As in TrackPlayer::giveUp, with A still at the head.
  assert(ready(nullptr, 0, AudioFormat_FLAC_FLAC) == a);
  cspot::FailStreak streak;
  a->noteStreamFailure();
  a->abandonned = true;
  assert(!streak.add(queue.preloadAfter(a)));
  auto next = ready(a, 1, AudioFormat_OGG_VORBIS_320);
  assert(next != b);
  // It is heard, so the queue goes on past A and loads what follows.
  std::shared_ptr<cspot::QueuedTrack> heard;
  assert(queue.notifyTrackReached(next->identifier, heard) ==
         cspot::TrackQueue::Reached::CONSUMED_PENDING);
  assert(heard == next);
  first = 1;
  ready(next, 2, AudioFormat_OGG_VORBIS_320);
  queue.stopTask();
}

// What may still be asked for once a track is held.
void testHoldCancellation() {
  using State = cspot::QueuedTrack::State;
  const std::vector<std::string> uris = {kTrackUri, kSecondUri, kThirdUri};
  std::vector<cspot::TrackReference> refs;
  for (const auto& uri : uris) {
    auto& ref = refs.emplace_back();
    ref.uri = uri;
    ref.decodeURI();
  }
  // Each song has one Ogg file of its own.
  auto fileHex = [](size_t song) {
    return bytesToHexString(makeFileId(static_cast<uint8_t>(0x41 + song)));
  };
  {
    std::scoped_lock lock(gHookMutex);
    gMercuryMeta = [refs](const std::string& url) {
      for (size_t i = 0; i < refs.size(); ++i) {
        if (url.ends_with(bytesToHexString(refs[i].gid))) {
          return buildTrackProto(
              refs[i].gid, {{AudioFormat_OGG_VORBIS_320,
                             makeFileId(static_cast<uint8_t>(0x41 + i))}});
        }
      }
      return std::vector<uint8_t>{};
    };
  }
  std::mutex mu;
  std::vector<std::string> asked;
  std::string granted;  // the only file that gets a key; "*": all do
  bell::HTTPClient::handler =
      [&](const std::string&, const std::string& url,
          const bell::HTTPClient::Headers&,
          const std::vector<uint8_t>&) -> bell::HTTPClient::StubReply {
    if (url.find("/playplay/") != std::string::npos) {
      std::scoped_lock lock(mu);
      asked.push_back(url.substr(url.rfind('/') + 1));
      if (granted == "*" || granted == asked.back()) {
        return {200, validPlayPlayReply(), 24, {}};
      }
      return {429, "", 0, {}};
    }
    return {200, buildStorageResolveReply("https://cdn.test/audio"), 0, {}};
  };
  auto grant = [&](const std::string& file) {
    std::scoped_lock lock(mu);
    granted = file;
  };
  auto count = [&](const std::string& file) {
    std::scoped_lock lock(mu);
    return std::count(asked.begin(), asked.end(), file);
  };
  auto reach = [](const std::function<bool()>& done) {
    for (int i = 0; i < 1000 && !done(); ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    assert(done());
  };
  // Starts the list at the first song and waits until the player's song is
  // there and held.
  struct Player {
    std::shared_ptr<cspot::Context> ctx;
    std::shared_ptr<cspot::PlaybackState> playback;
    std::unique_ptr<cspot::TrackQueue> queue;
    std::shared_ptr<cspot::QueuedTrack> track;
  };
  auto hold = [&](int64_t baseMs, int64_t capMs = 64000,
                  int64_t holdLimitMs = 600000, int first = 0,
                  AudioFormat quality = AudioFormat_OGG_VORBIS_320) {
    {
      std::scoped_lock lock(mu);
      asked.clear();
      granted.clear();
    }
    Player p;
    p.ctx = makeCtx(quality, kXmlPlatinum);
    p.ctx->licenseCooldown->baseMs = baseMs;
    p.ctx->licenseCooldown->capMs = capMs;
    p.ctx->licenseCooldown->holdLimitMs = holdLimitMs;
    p.playback = std::make_shared<cspot::PlaybackState>(p.ctx);
    p.playback->remoteTracks = refs;
    p.playback->innerFrame.state.has_playing_track_index = true;
    p.playback->innerFrame.state.playing_track_index = first;
    p.queue = std::make_unique<cspot::TrackQueue>(p.ctx, p.playback);
    p.queue->updateTracks(0, true);
    int offset = 0;
    p.track = p.queue->consumeTrack(nullptr, offset);
    reach([&] { return p.track->state == State::RATE_LIMITED; });
    return p;
  };
  const auto pause = [](int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
  };

  // Next: the song left behind is never asked for again, the new one is,
  // and not before the wait is over.
  {
    auto p = hold(300);
    const auto heldAt = std::chrono::steady_clock::now();
    grant("*");
    assert(p.queue->skipTrack(cspot::TrackQueue::SkipDirection::NEXT));
    int offset = 0;
    auto next = p.queue->consumeTrack(nullptr, offset);
    reach([&] { return next->state == State::READY; });
    assert(std::chrono::steady_clock::now() - heldAt >
           std::chrono::milliseconds(200));
    assert(count(fileHex(0)) == 1 && count(fileHex(1)) == 1);
    assert(p.track->state == State::RATE_LIMITED);
    p.queue->stopTask();
  }

  // The queue is replaced: the same.
  {
    auto p = hold(300);
    grant("*");
    p.playback->remoteTracks = {refs[2]};
    p.queue->updateTracks(0, true);
    int offset = 0;
    auto next = p.queue->consumeTrack(nullptr, offset);
    reach([&] { return next->state == State::READY; });
    assert(count(fileHex(0)) == 1 && count(fileHex(2)) == 1);
    p.queue->stopTask();
  }

  // Stop or logout: at once, and nothing more goes out.
  {
    auto p = hold(300);
    const auto before = std::chrono::steady_clock::now();
    p.queue->stopTask();
    assert(std::chrono::steady_clock::now() - before <
           std::chrono::milliseconds(250));
    pause(500);
    assert(count(fileHex(0)) == 1);
  }

  // The player gave up waiting and stopped there: no more requests, until
  // Play starts the same song again.
  {
    auto p = hold(150);
    p.track->abandonned = true;
    p.queue->halt(p.track);
    pause(500);
    assert(count(fileHex(0)) == 1);
    grant("*");
    assert(p.queue->resumeHalted());
    int offset = 0;
    auto again = p.queue->consumeTrack(nullptr, offset);
    assert(again != p.track && again->ref.uri == uris[0]);
    reach([&] { return again->state == State::READY; });
    p.queue->stopTask();
  }

  // Loaded ahead behind a song that plays (or stays paused): held as well,
  // and it stops asking after the limit, until the player gets to it.
  {
    auto p = hold(20, 20, 400);
    grant(fileHex(0));
    reach([&] { return p.track->state == State::READY; });
    reach([&] { return count(fileHex(1)) >= 2; });
    pause(700);
    const auto rested = count(fileHex(1));
    pause(400);
    assert(count(fileHex(1)) == rested && count(fileHex(2)) == 0);
    assert(p.track->state == State::READY);
    grant("*");
    int offset = 0;
    auto next = p.queue->consumeTrack(p.track, offset);
    assert(offset == 1);
    // The player has it, but the song before is still heard.
    pause(300);
    assert(count(fileHex(1)) == rested);
    next->wanted = true;
    reach([&] { return next->state == State::READY; });
    assert(count(fileHex(1)) == rested + 1);
    p.queue->stopTask();
  }

  // Next onto such a resting song: it is asked for before the one after it,
  // whose 429 would make it wait again. Nobody has consumed it yet.
  {
    auto p = hold(20, 20, 200);
    grant(fileHex(0));
    reach([&] { return p.track->state == State::READY; });
    reach([&] { return count(fileHex(1)) >= 2; });
    pause(500);
    const auto rested = count(fileHex(1));
    grant("");
    assert(p.queue->skipTrack(cspot::TrackQueue::SkipDirection::NEXT));
    reach([&] { return count(fileHex(1)) > rested; });
    assert(count(fileHex(2)) == 0);
    p.queue->stopTask();
  }

  // The player gave up on a held song behind the one at the head. Picked
  // again, by Next or in turn, it is asked for again.
  for (const bool next : {true, false}) {
    auto p = hold(20, 20);
    grant(fileHex(0));
    reach([&] { return p.track->state == State::READY; });
    int offset = 0;
    auto held = p.queue->consumeTrack(p.track, offset);
    reach([&] { return held->state == State::RATE_LIMITED; });
    held->abandonned = true;
    pause(250);
    const auto before = count(fileHex(1));
    pause(250);
    assert(count(fileHex(1)) == before);
    grant("*");
    if (next) {
      assert(p.queue->skipTrack(cspot::TrackQueue::SkipDirection::NEXT));
      assert(!held->abandonned);
    }
    assert(p.queue->consumeTrack(next ? nullptr : p.track, offset) == held);
    reach([&] { return held->state == State::READY; });
    p.queue->stopTask();
  }

  // The wait is over and the song queues at the license gate behind an ad
  // when it is skipped: its request must not go out any more.
  {
    auto p = hold(100);
    std::atomic<bool> adAsks{false}, adGoes{false};
    const auto answer = bell::HTTPClient::handler;
    const auto ad = makeFileId(0xad);
    bell::HTTPClient::handler = [&](const std::string& method,
                                    const std::string& url,
                                    const bell::HTTPClient::Headers& headers,
                                    const std::vector<uint8_t>& body) {
      if (url.ends_with(bytesToHexString(ad))) {
        adAsks = true;
        while (!adGoes) {
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
      }
      return answer(method, url, headers, body);
    };
    std::thread preroll([&] {
      // Another session, so that its 429 is not what stops the song.
      cspot::PlayPlayKeyFetcher(makeCtx(AudioFormat_OGG_VORBIS_320, kXmlPremium))
          .fetchCipher(ad, "tok", "ct", nullptr, 0, true);
    });
    reach([&] { return adAsks.load(); });
    reach([&] { return p.track->state == State::KEY_REQUIRED; });
    pause(50);
    assert(count(fileHex(0)) == 1);
    assert(p.queue->skipTrack(cspot::TrackQueue::SkipDirection::NEXT));
    adGoes = true;
    preroll.join();
    reach([&] { return count(fileHex(1)) >= 1; });
    assert(count(fileHex(0)) == 1);
    p.queue->stopTask();
    bell::HTTPClient::handler = answer;
  }

  // Another device plays: no requests, and nothing is left for a player that
  // comes back without a new list. Next and Previous find an empty queue.
  {
    auto p = hold(20, 20);
    p.queue->abandonPreloaded();
    pause(250);
    const auto before = count(fileHex(0));
    int offset = 0;
    assert(!p.queue->consumeTrack(nullptr, offset));
    pause(300);
    assert(count(fileHex(0)) == before);
    p.queue->abandonPreloaded();
    assert(p.queue->skipTrack(cspot::TrackQueue::SkipDirection::NEXT));
    p.queue->abandonPreloaded();
    assert(p.queue->skipTrack(cspot::TrackQueue::SkipDirection::PREV));
    pause(300);
    assert(count(fileHex(0)) == before && count(fileHex(1)) == 0);
    grant("*");
    p.playback->innerFrame.state.playing_track_index = 0;
    p.queue->updateTracks(0, true);
    auto track = p.queue->consumeTrack(nullptr, offset);
    assert(track != p.track && track->ref.uri == uris[0]);
    reach([&] { return track->state == State::READY; });
    p.queue->stopTask();
  }

  // The synced clock is set back right after the position was noted.
  {
    cspot::PlaybackState playback(makeCtx(AudioFormat_OGG_VORBIS_320, kXmlPremium));
    playback.setPlaybackState(cspot::PlaybackState::State::Playing);
    playback.updatePositionMs(1500);
    gClockMs -= 2000;
    assert(playback.positionNow() == 1500 && playback.sinceMeasuredMs() == 0);
    gClockMs += 5000;
    assert(playback.positionNow() == 4500);
  }

  // Play after the limit starts where the song was to start, or where the
  // user has moved it since.
  for (const bool seek : {false, true}) {
    auto p = hold(100);
    p.track->abandonned = true;
    p.queue->halt(p.track, 61000);
    if (seek) {
      p.queue->seekHalted(42000);
    }
    uint32_t position = 0;
    assert(p.queue->resumeHalted(&position));
    int offset = 0;
    assert(position == (seek ? 42000 : 61000));
    assert(p.queue->consumeTrack(nullptr, offset)->requestedPosition == position);
    p.queue->stopTask();
  }

  // The silence does not count as playing: Previous goes back a song. Without
  // the hold it starts the same one again.
  for (const bool held : {true, false}) {
    auto p = hold(60000, 64000, 600000, 1);
    p.playback->setPlaybackState(cspot::PlaybackState::State::Playing);
    p.playback->updatePositionMs(0);
    p.playback->setHeld(held);
    gClockMs += 10000;
    p.playback->setHeld(false);
    assert(p.playback->positionNow() == (held ? 0 : 10000));
    assert(p.queue->skipTrack(cspot::TrackQueue::SkipDirection::PREV));
    int offset = 0;
    assert(p.queue->consumeTrack(nullptr, offset)->ref.uri ==
           uris[held ? 0 : 1]);
    p.queue->stopTask();
  }

  // The cooldown ends without a valid token: the song stays parked, and its
  // lossless phase with it.
  {
    auto p = hold(300);
    gAccessKeyDelay = 1 << 30;
    pause(800);
    assert(p.track->state == State::RATE_LIMITED && count(fileHex(0)) == 1);
    grant("*");
    gAccessKeyDelay = 0;
    reach([&] { return p.track->state == State::READY; });
    p.queue->stopTask();
  }

  // Held as FLAC when the user picks Ogg: the FLAC file is not asked for any
  // more, and the wait still is.
  {
    const auto answer = bell::HTTPClient::handler;
    const auto flac = makeFileId(0x16);
    bell::HTTPClient::handler = [&](const std::string& method,
                                    const std::string& url,
                                    const bell::HTTPClient::Headers& headers,
                                    const std::vector<uint8_t>& body)
        -> bell::HTTPClient::StubReply {
      if (url.find("/extended-metadata/") != std::string::npos) {
        return {200, buildOffersReply(uris[0], {{AudioFormat_FLAC_FLAC, flac}}),
                0, {}};
      }
      return answer(method, url, headers, body);
    };
    auto p = hold(500, 64000, 600000, 0, AudioFormat_FLAC_FLAC);
    assert(count(bytesToHexString(flac)) == 1);
    p.ctx->setAudioFormat(AudioFormat_OGG_VORBIS_320);
    pause(200);
    assert(count(fileHex(0)) == 0);
    grant("*");
    reach([&] { return p.track->state == State::READY; });
    assert(p.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(count(fileHex(0)) == 1 && count(bytesToHexString(flac)) == 1);
    p.queue->stopTask();

    // FLAC was refused and the song is held as Ogg. The user picks Ogg and then
    // FLAC again: the same setting as before, but FLAC gets another try.
    for (const bool refusedAgain : {false, true}) {
      bool refuse = true;
      bell::HTTPClient::handler = [&](const std::string& method,
                                      const std::string& url,
                                      const bell::HTTPClient::Headers& headers,
                                      const std::vector<uint8_t>& body)
          -> bell::HTTPClient::StubReply {
        if (url.find("/extended-metadata/") != std::string::npos) {
          return {200, buildOffersReply(uris[0], {{AudioFormat_FLAC_FLAC, flac}}),
                  0, {}};
        }
        std::unique_lock lock(mu);
        if (refuse && url.ends_with(bytesToHexString(flac))) {
          asked.push_back(bytesToHexString(flac));
          return {403, "refused", 7, {}};
        }
        lock.unlock();
        return answer(method, url, headers, body);
      };
      auto p = hold(500, 64000, 600000, 0, AudioFormat_FLAC_FLAC);
      assert(p.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
      assert(count(bytesToHexString(flac)) == 1 && count(fileHex(0)) == 1);
      assert(p.ctx->exhaustedFlacTracks == 1);
      p.ctx->setAudioFormat(AudioFormat_OGG_VORBIS_320);
      p.ctx->setAudioFormat(AudioFormat_FLAC_FLAC);
      assert(p.ctx->exhaustedFlacTracks == 0);
      {
        std::scoped_lock lock(mu);
        refuse = refusedAgain;
        granted = "*";
      }
      reach([&] { return p.track->state == State::READY; });
      assert(count(bytesToHexString(flac)) == 2);
      assert(p.track->getFileFormat() == (refusedAgain
                                              ? AudioFormat_OGG_VORBIS_320
                                              : AudioFormat_FLAC_FLAC));
      // Refused once more, it counts once more.
      assert(p.ctx->exhaustedFlacTracks == (refusedAgain ? 1 : 0));
      p.queue->stopTask();
    }
    bell::HTTPClient::handler = answer;
  }
}

}  // namespace

int main() {
  bell::setDefaultLogger();
  testSelectionMatrix();
  testPreloadFallback();
  testHoldCancellation();
  std::puts("lossless: ok");
  return 0;
}
