// spot5 - Host test of TrackPlayer's real loop, and of SpircHandler on top of
// it, while Spotify limits the key requests; for some with the app's Player on
// top of that. Only the decoder and the speaker are stand-ins.
// Every scenario runs in a process of its own, all at the same time; what each
// one logs is in build/tests/player-<name>.txt.
// SPDX-License-Identifier: GPL-3.0-or-later

#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/wait.h>
#include <unistd.h>

#include <climits>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>

#include "cspot_stubs.hpp"

#include "CDNAudioFile.h"
#include "PrerollPlayer.h"
#include "SpircHandler.h"
#include "TrackPlayer.h"
#include "audio/player.hpp"
#include "ivorbisfile.h"
#include "platform/ps5/system.hpp"
#include "service/now_json.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Reason = cspot::TrackFailure::Reason;
using Skip = cspot::TrackQueue::SkipDirection;
using Type = cspot::SpircHandler::EventType;

namespace cspot {
PrerollPlayer::PrerollPlayer(std::shared_ptr<Context> c) : ctx(c) {}
int64_t PrerollPlayer::consume(const std::string&, const std::string&,
                               const std::function<bool()>&,
                               const std::function<CancelReason()>&, bool*) {
  return 0;
}
void MercurySession::setConnectedHandler(ConnectionEstabilishedCallback) {}
std::string MercurySession::getCountryCode() { return "US"; }
void MercurySession::disconnect() {}
}  // namespace cspot

namespace {
std::atomic<int> gReads{0}, gBadFiles{0};
std::atomic<int> gLength{5};  // of every song, in reads
std::atomic<int> gBreaks{0};  // so many streams fail, each at its third read
std::atomic<long> gSeekTo{-1};
std::atomic<int> gGrants{0}, gPosts{0};  // keys still given out; requests made
std::atomic<int> gAnswerMs{0};           // how long a request takes
std::atomic<int> gAnswered{INT_MAX};     // so many get an answer, the rest wait
std::atomic<int> gRoom{-1}, gRefused{0};  // locks the system still has; -1: plenty
// Called by the player's thread: when it opens a file, at a song's last read,
// and when it closes the decoder, which comes after it took that for the end.
// Set them before anything runs; `once` says when.
std::function<void()> gOnFile, gOnEnd, gOnClose;
std::vector<cspot::TrackReference> gRefs;
const std::vector<std::string> kUris = {kTrackUri, kSecondUri, kThirdUri};
}  // namespace

void hui::sys::sleep_us(std::uint32_t us) {
  std::this_thread::sleep_for(std::chrono::microseconds(us));
}

extern "C" {
int ov_open_callbacks(void*, OggVorbis_File*, char*, long, ov_callbacks) {
  gReads = 0;
  if (gBadFiles > 0) {
    --gBadFiles;
    return -1;
  }
  return 0;
}
long ov_read(OggVorbis_File*, void*, int n, int*) {
  if (++gReads == 3 && gBreaks > 0) {
    --gBreaks;
    return -1;
  }
  if (gReads <= gLength) return n;
  if (gOnEnd) gOnEnd();
  return 0;
}
// In front of the C library's: every entry of the queue makes one of these.
int pthread_cond_init(pthread_cond_t* cond,
                      const pthread_condattr_t* attr) noexcept {
  using Call = int (*)(pthread_cond_t*, const pthread_condattr_t*);
  static const auto real =
      reinterpret_cast<Call>(dlsym(RTLD_NEXT, "pthread_cond_init"));
  if (gRoom == 0) {
    ++gRefused;
    return ENOMEM;
  }
  if (gRoom > 0) --gRoom;
  return real(cond, attr);
}
int ov_time_seek(OggVorbis_File*, ogg_int64_t ms) {
  gSeekTo = static_cast<long>(ms);
  return 0;
}
int ov_clear(OggVorbis_File*) {
  if (gOnClose) gOnClose();
  return 0;
}
}

namespace {

void pause(std::chrono::milliseconds time) { std::this_thread::sleep_for(time); }

#define reach(...) assert(comesTrue([&] { return __VA_ARGS__; }))
bool comesTrue(const std::function<bool()>& done, int ms = 8000) {
  // The first yes counts: asked again, it may be over already.
  for (int i = 0; i < ms / 10; ++i) {
    if (done()) return true;
    pause(10ms);
  }
  return done();
}

// Nothing is asked for any more.
void assertQuiet(std::chrono::milliseconds time = 700ms) {
  pause(150ms);  // one may be under way
  const int had = gPosts;
  pause(time);
  assert(gPosts == had);
}

void spotify() {
  for (const auto& uri : kUris) {
    auto& ref = gRefs.emplace_back();
    ref.uri = uri;
    ref.decodeURI();
  }
  gMercuryMeta = [](const std::string& url) {
    for (size_t i = 0; i < gRefs.size(); ++i) {
      if (url.ends_with(bytesToHexString(gRefs[i].gid))) {
        return buildTrackProto(
            gRefs[i].gid, {{AudioFormat_OGG_VORBIS_320,
                            makeFileId(static_cast<uint8_t>(0x41 + i))}});
      }
    }
    return std::vector<uint8_t>{};
  };
  bell::HTTPClient::handler =
      [](const std::string&, const std::string& url,
         const bell::HTTPClient::Headers& headers,
         const std::vector<uint8_t>&) -> bell::HTTPClient::StubReply {
    if (url.find("/playplay/") != std::string::npos) {
      const int number = ++gPosts;
      pause(std::chrono::milliseconds(gAnswerMs));
      while (number > gAnswered) pause(1ms);
      if (gGrants > 0) {
        --gGrants;
        return {200, validPlayPlayReply(), 24, {}};
      }
      return {429, "", 0, {}};
    }
    if (url.find("storage-resolve") != std::string::npos) {
      return {200, buildStorageResolveReply("https://cdn.test/audio"), 0, {}};
    }
    // The file: as many bytes as the Range header asks for.
    if (gOnFile) gOnFile();
    const std::string range = headers.at(0).second;
    const auto dash = range.find('-');
    const size_t size =
        dash == 0 ? std::stoul(range.substr(1))
                  : std::stoul(range.substr(dash + 1)) - std::stoul(range) + 1;
    return {206, std::string(size, 'x'), 1 << 20, {}};
  };
}

std::shared_ptr<cspot::Context> limitedCtx(int waitMs, int holdLimitMs) {
  auto ctx = makeCtx(AudioFormat_OGG_VORBIS_320, kXmlPremium);
  ctx->licenseCooldown->baseMs = ctx->licenseCooldown->capMs = waitMs;
  ctx->licenseCooldown->holdLimitMs = holdLimitMs;
  return ctx;
}

// The player alone, with the three songs.
struct Rig {
  std::shared_ptr<cspot::Context> ctx;
  std::shared_ptr<cspot::PlaybackState> playback;
  std::shared_ptr<cspot::TrackQueue> queue;
  std::unique_ptr<cspot::TrackPlayer> player;
  std::atomic<int> notices{0}, loaded{0}, failed{0}, halts{0};
  std::atomic<bool> drained{true}, limited{false}, held{false};

  // Written before `loaded` or `failed` goes up.
  std::mutex mutex;
  std::string uri;
  int position = -1;
  bool paused = false;
  Reason reason{};

  Rig(int waitMs, int holdLimitMs) {
    ctx = limitedCtx(waitMs, holdLimitMs);
    playback = std::make_shared<cspot::PlaybackState>(ctx);
    playback->remoteTracks = gRefs;
    playback->innerFrame.state.playing_track_index = 0;
    queue = std::make_shared<cspot::TrackQueue>(ctx, playback);
    player = std::make_unique<cspot::TrackPlayer>(
        ctx, queue, [] {},
        [this](std::shared_ptr<cspot::QueuedTrack> track, bool startsPaused) {
          std::scoped_lock lock(mutex);
          uri = track->ref.uri;
          position = static_cast<int>(track->requestedPosition);
          paused = startsPaused;
          ++loaded;
        },
        [this](const cspot::TrackFailure& failure,
               const std::function<bool()>& halt) {
          if (halt && !halt()) return false;
          std::scoped_lock lock(mutex);
          reason = failure.reason;
          halts += halt != nullptr;
          ++failed;
          return true;
        });
    player->setDataCallback(
        [](uint8_t*, size_t size, std::string_view) { return size; });
    player->setDrainedCallback([this] { return drained.load(); });
    player->setHeldCallback([this](bool on) { held = on; });
    player->setLimitedCallback([this](bool on) {
      notices += on;
      limited = on;
    });
  }
  void start() {
    queue->updateTracks(0, true);
    player->resetState();
    player->start();
  }
  // Also checks that it does not take long, whatever is waited for.
  ~Rig() {
    const auto before = Clock::now();
    player->stop();
    queue->stopTask();
    assert(Clock::now() - before < 1500ms);
  }
  void assertLoaded(const std::string& song, int from, bool startsPaused) {
    std::scoped_lock lock(mutex);
    assert(uri == song && position == from && paused == startsPaused);
  }
  void assertFailed(Reason why) {
    std::scoped_lock lock(mutex);
    assert(reason == why);
  }
};

// With SpircHandler on top, as the app has it.
struct App {
  std::shared_ptr<cspot::Context> ctx;
  std::shared_ptr<cspot::SpircHandler> spirc;
  std::mutex mutex;
  std::vector<std::pair<Type, int>> events;
  std::function<void(Type)> hook;
  std::vector<std::string> heard;  // the songs that gave sound, by id
  std::string entry;               // what the queue calls the last of them
  // Say that a song is heard, as the speaker does. Only then the queue goes on
  // and loads the one after the next.
  std::atomic<bool> tells{false};

  App(int waitMs, int holdLimitMs) : ctx(limitedCtx(waitMs, holdLimitMs)) {
    spirc = std::make_shared<cspot::SpircHandler>(ctx);
    spirc->setEventHandler([this](std::unique_ptr<cspot::SpircHandler::Event> e) {
      int value = 0;
      if (auto* number = std::get_if<int>(&e->data)) value = *number;
      if (auto* flag = std::get_if<bool>(&e->data)) value = *flag;
      if (auto* failure = std::get_if<cspot::TrackFailure>(&e->data)) {
        value = static_cast<int>(failure->reason);
      }
      {
        std::scoped_lock lock(mutex);
        events.emplace_back(e->eventType, value);
      }
      if (hook) hook(e->eventType);
    });
    spirc->getTrackPlayer()->setDataCallback(
        [this](uint8_t*, size_t size, std::string_view from) {
          const auto song = spirc->getTrackQueue()->getTrackInfo(from).trackId;
          bool another = false;
          {
            std::scoped_lock lock(mutex);
            if (song.empty()) return size;  // just replaced, and about to stop
            entry = from;
            another = heard.empty() || heard.back() != song;
            if (another) heard.push_back(song);
          }
          if (another && tells) spirc->notifyAudioReachedPlayback(from);
          return size;
        });
    spirc->subscribeToMercury();
  }
  ~App() { spirc->disconnect(); }

  void load() { assert(spirc->loadContext("x", kUris, 0, false)); }
  void loadHeld() {
    load();
    reach(last(Type::RATE_LIMITED) == 1);
  }
  int index() {
    int index = -1;
    spirc->getTrackQueue()->snapshot(index);
    return index;
  }

  // All values of one event, in order.
  std::vector<int> all(Type type) {
    std::scoped_lock lock(mutex);
    std::vector<int> values;
    for (const auto& [t, value] : events) {
      if (t == type) values.push_back(value);
    }
    return values;
  }
  size_t count(Type type) { return all(type).size(); }
  int last(Type type) {
    const auto values = all(type);
    return values.empty() ? -1 : values.back();
  }

  bool heardAre(const std::vector<size_t>& songs) {
    std::scoped_lock lock(mutex);
    return std::equal(heard.begin(), heard.end(), songs.begin(), songs.end(),
                      [](const std::string& id, size_t i) {
                        return id == bytesToHexString(gRefs[i].gid);
                      });
  }

  // A frame from a phone.
  void receive(MessageType type, uint32_t position, size_t index,
               std::vector<cspot::TrackReference> list = gRefs) {
    std::mutex listMutex;
    cspot::TrackReference::LockedTrackList arg{&listMutex, &list};
    cspot::PlaybackState phone(makeCtx(AudioFormat_OGG_VORBIS_320, kXmlPremium));
    phone.setActive(true);
    auto& state = phone.innerFrame.state;
    state.context_uri = strdup("x");
    state.has_playing_track_index = true;
    state.playing_track_index = index;
    state.track.funcs.encode = &cspot::TrackReference::pbEncodeTrackList;
    state.track.arg = &arg;
    phone.updatePositionMs(position);
    cspot::MercurySession::Response response{};
    response.parts.push_back(phone.encodeCurrentFrame(type));
    gSubscription(response);
  }
};

struct Speaker : AudioSink {
  std::atomic<int> grains{0};
  std::atomic<std::thread::id> thread{};
  bool write(const std::int16_t*) override {
    thread = std::this_thread::get_id();
    ++grains;
    pause(5ms);
    return true;
  }
};

// The app's Player too, which takes the events instead.
struct Console : App {
  std::shared_ptr<Speaker> speaker = std::make_shared<Speaker>();
  Player player{spirc, speaker};

  using App::App;
  ~Console() { spirc->disconnect(); }  // first, as LocalEngine does

  // As the app has it from the core payload.
  NowPlaying now() {
    const NowPlaying here = player.now_playing();
    NowPlaying there =
        core::now_from_json(nlohmann::json::parse(core::to_json(here).dump()));
    there.position_ms = here.position_ms;
    return there;
  }
  // The one button for both, see Command::play_pause in app/controller.cpp.
  void press() { spirc->setPause(!now().paused); }
};

// One notice over several refusals, also when the answers take a while. The
// seek is kept, and the next song is held behind music that is still heard.
void recover() {
  Rig rig(300, 60000);
  // With the wait not a multiple of 500: the player looks that often, and could
  // miss every wait.
  gAnswerMs = 600;
  rig.start();
  reach(rig.notices == 1);
  rig.player->seekMs(5000);
  reach(gPosts >= 5);
  assert(rig.notices == 1 && rig.limited && rig.failed == 0 && rig.loaded == 0);
  gAnswerMs = 0;
  rig.drained = false;
  gGrants = 1;
  reach(rig.loaded == 1);
  rig.assertLoaded(kTrackUri, 5000, false);
  reach(gSeekTo == 5000);
  const int had = gPosts;
  reach(gPosts >= had + 4);
  assert(rig.notices == 1 && !rig.limited && !rig.held);
  rig.drained = true;
  reach(rig.notices == 2);
  assert(rig.held && rig.failed == 0);
}

// Paused during the hold: it will not go on by itself, so nobody says so, and
// it stays paused when the key comes. Play says it again.
void pausedInHold() {
  Rig rig(300, 60000);
  rig.start();
  reach(rig.notices == 1);
  rig.player->setStartPaused(true);
  reach(!rig.limited);
  assert(rig.held);  // the position still stands
  pause(1s);
  assert(!rig.limited);
  rig.player->setStartPaused(false);
  reach(rig.notices == 2 && rig.limited);
  rig.player->setStartPaused(true);
  reach(!rig.limited);
  gGrants = 1;
  reach(rig.loaded == 1);
  rig.assertLoaded(kTrackUri, 0, true);
  assert(rig.failed == 0);
}

// The limit: pauses once, asks no more, and Play starts the same song.
void limit() {
  Rig rig(300, 1500);
  rig.start();
  reach(rig.failed == 1);
  rig.assertFailed(Reason::RATE_LIMITED);
  assert(rig.halts == 1 && rig.loaded == 0 && !rig.limited && !rig.held);
  assertQuiet();
  assert(rig.failed == 1);
  gGrants = 1;
  assert(rig.queue->resumeHalted());
  rig.player->resetState();
  reach(rig.loaded == 1);
  rig.assertLoaded(kTrackUri, 0, false);
}

// The second song is held while the first is still heard: no notice, and only
// the limit for songs loaded ahead. Then it gets the full time, and Next.
void buffered() {
  Rig rig(100, 1500);
  rig.drained = false;
  gGrants = 1;
  rig.start();
  reach(rig.loaded == 1);
  reach(gPosts >= 3);
  pause(2500ms);
  int had = gPosts;
  pause(1500ms);
  assert(gPosts == had && rig.failed == 0 && rig.notices == 0);
  const auto silent = Clock::now();
  rig.drained = true;
  reach(rig.notices == 1 && gPosts > had);
  reach(rig.failed == 1);
  assert(rig.halts == 1 && !rig.limited && !rig.held);
  assert(Clock::now() - silent > 1400ms);
  assertQuiet();
  gGrants = 1;
  assert(rig.queue->skipTrack(Skip::NEXT));
  rig.player->resetState();
  reach(rig.loaded == 2);
  rig.assertLoaded(kSecondUri, 0, false);
}

// The wait was over long ago and only the token is late: not a word about it.
void rested() {
  Rig rig(100, 1500);
  rig.drained = false;
  gGrants = 1;
  rig.start();
  reach(rig.loaded == 1);
  reach(gPosts >= 3);
  pause(2s);
  assert(rig.ctx->licenseCooldown->remainingMs() == 0);
  const int had = gPosts;
  gAccessKeyDelay = 1 << 30;
  rig.drained = true;
  pause(1s);
  assert(gPosts == had);
  gGrants = 2;
  gAccessKeyDelay = 0;
  reach(gPosts == had + 1);
  pause(300ms);  // and the one after it waits until this one is heard
  assert(gPosts == had + 1);
  assert(rig.notices == 0 && rig.failed == 0);
}

// The wait is over, but no token comes any more: that is the network, so the
// notice goes soon and the song is given up like any other that does not load.
void noToken() {
  Rig rig(1000, 600000);
  rig.start();
  reach(rig.notices == 1);
  gAccessKeyDelay = 1 << 30;
  const auto since = Clock::now();
  reach(!rig.limited);
  assert(Clock::now() - since < 6s && rig.held && rig.failed == 0);
  assert(comesTrue([&] { return rig.failed == 1; }, 25000));
  rig.assertFailed(Reason::DOWNLOAD);
  assert(Clock::now() - since > 19s);
  assert(gPosts == 1 && rig.notices == 1 && rig.halts == 0 && !rig.held);
}

// Skipped to a song that is not held, only slow: nothing is left of the hold.
void skipToSlow() {
  Rig rig(1000, 60000);
  rig.start();
  reach(rig.notices == 1 && rig.held);
  gAccessKeyDelay = 1 << 30;
  assert(rig.queue->skipTrack(Skip::NEXT));
  rig.player->resetState();
  reach(!rig.limited && !rig.held);
  pause(1500ms);
  assert(!rig.limited && !rig.held && rig.notices == 1 && rig.failed == 0);
}

// The key came, but the file cannot be decoded: the next song is another
// story, and so is its notice.
void badFile() {
  Rig rig(1000, 60000);
  rig.start();
  reach(rig.notices == 1);
  gBadFiles = 1;
  gGrants = 1;
  reach(rig.failed == 1);
  rig.assertFailed(Reason::DOWNLOAD);
  assert(rig.halts == 0 && !rig.limited && !rig.held);
  reach(rig.notices == 2 && rig.held);
}

// Nothing loads because Spotify refuses the saved login: that is the reason
// told, and not the network.
void refusedLogin() {
  Rig rig(1000, 60000);
  rig.start();
  reach(rig.notices == 1);
  gAccessKeyDelay = 1 << 30;
  gLoginRefused = true;
  assert(comesTrue([&] { return rig.failed == 1; }, 30000));
  rig.assertFailed(Reason::LOGIN_REFUSED);
  gLoginRefused = false;
  gAccessKeyDelay = 0;
}

// A pause that comes while the start is announced wins.
void race() {
  App app(300, 60000);
  gGrants = 3;
  std::thread user;
  std::atomic<bool> once{false};
  app.hook = [&](Type type) {
    if (type == Type::PLAYBACK_START && !once.exchange(true)) {
      user = std::thread([&] { app.spirc->setPause(true); });
      pause(200ms);
    }
  };
  app.load();
  reach(app.count(Type::PLAY_PAUSE) == 2);
  user.join();
  assert(app.last(Type::PLAY_PAUSE) == 1);
  assert(app.spirc->getTrackPlayer()->startsPaused());
}

// Paused while loading, the file cannot be decoded, and the next song is held:
// nothing is said until Play.
void skipped() {
  App app(300, 60000);
  gBadFiles = 1;
  gGrants = 1;
  app.load();
  app.spirc->setPause(true);
  reach(app.count(Type::TRACK_FAILED) == 1 && gPosts >= 4);
  pause(600ms);
  assert(app.count(Type::RATE_LIMITED) == 0);
  app.spirc->setPause(false);
  reach(app.last(Type::RATE_LIMITED) == 1);
}

// Next during a hold takes the notice back first; on the last song it ends
// playback, and nothing says that it goes on.
void next() {
  App app(300, 60000);
  app.loadHeld();
  assert(app.spirc->nextSong());
  reach(app.all(Type::RATE_LIMITED) == std::vector<int>{1, 0, 1});
  assert(app.spirc->nextSong());
  reach(app.all(Type::RATE_LIMITED) == std::vector<int>{1, 0, 1, 0, 1});
  assert(!app.spirc->nextSong());
  reach(app.last(Type::RATE_LIMITED) == 0);
  pause(1200ms);
  assert(app.count(Type::RATE_LIMITED) == 6);
}

// Another device plays: no requests, and it is not held any more. An empty
// Load changes nothing about that, nor does Next.
void takeover() {
  App app(100, 60000);
  app.loadHeld();
  app.receive(MessageType_kMessageTypeNotify, 0, 0);
  assert(app.count(Type::DISC) == 1 && app.last(Type::RATE_LIMITED) == 0);
  assertQuiet();
  app.receive(MessageType_kMessageTypeLoad, 0, 0, {});
  assertQuiet();
  const size_t starts = app.count(Type::STARTING);
  assert(app.spirc->nextSong() && app.index() == 1);
  assertQuiet();
  assert(app.count(Type::STARTING) == starts);  // so it still says paused
  assert(app.last(Type::RATE_LIMITED) == 0);
  gGrants = 1;
  app.receive(MessageType_kMessageTypeLoad, 0, 2);
  reach(app.count(Type::PLAYBACK_START) == 1);
  assert(app.index() == 2);
}

// The same, and the next list is started on this device.
void takeoverLocal() {
  App app(100, 60000);
  app.loadHeld();
  app.receive(MessageType_kMessageTypeNotify, 0, 0);
  assertQuiet();
  gGrants = 1;
  app.load();
  reach(app.count(Type::PLAYBACK_START) == 1);
}

// A seek before or after the limit is where Play starts.
void seek(bool late) {
  App app(200, 1200);
  app.loadHeld();
  if (!late) app.spirc->seekMs(5000);
  reach(app.count(Type::TRACK_FAILED) == 1);
  assert(app.last(Type::PLAY_PAUSE) == 1 && app.last(Type::RATE_LIMITED) == 0);
  pause(50ms);
  if (late) app.spirc->seekMs(5000);
  gGrants = 1;
  app.spirc->setPause(false);
  reach(app.count(Type::PLAYBACK_START) == 1 && gSeekTo == 5000);
  assert(app.last(Type::PLAYBACK_START) == 5000);
  reach(app.last(Type::PLAY_PAUSE) == 0);
}

// A Replace keeps the position, and the pause.
void replace(bool paused) {
  App app(300, 60000);
  app.loadHeld();
  app.spirc->seekMs(7000);
  if (paused) app.spirc->setPause(true);
  gClockMs += 30000;
  app.receive(MessageType_kMessageTypeReplace, 37000, 0);
  gGrants = 1;
  reach(app.count(Type::PLAYBACK_START) == 1);
  pause(50ms);
  assert(app.last(Type::PLAYBACK_START) == 7000);
  assert(app.last(Type::PLAY_PAUSE) == paused);
}

// The key is there but no sound yet: the song loads again, and where it stood
// all the time counts, not how far the phone has counted on.
void replaceKey() {
  std::atomic<bool> once{false};
  App* user = nullptr;
  gOnFile = [&] {
    if (!once.exchange(true)) {
      gClockMs += 30000;
      user->receive(MessageType_kMessageTypeReplace, 37000, 0);
    }
  };
  App app(300, 60000);
  user = &app;
  app.loadHeld();
  app.spirc->seekMs(7000);
  gGrants = 2;
  reach(app.count(Type::PLAYBACK_START) == 1);
  assert(app.count(Type::FLUSH) == 1);
  assert(app.last(Type::PLAYBACK_START) == 7000);
}

// The same for a song that is only slow: nothing of it is kept, it loads again.
void replaceSlow() {
  App app(300, 60000);
  gAccessKeyDelay = 1 << 30;
  app.load();
  pause(300ms);
  app.spirc->setPause(true);
  app.spirc->seekMs(7000);
  gClockMs += 30000;
  app.receive(MessageType_kMessageTypeReplace, 37000, 0);
  assert(app.count(Type::FLUSH) == 1 && gPosts == 0);
  gGrants = 1;
  gAccessKeyDelay = 0;
  reach(app.count(Type::PLAYBACK_START) == 1);
  pause(50ms);
  assert(app.last(Type::PLAYBACK_START) == 7000 && gSeekTo == 7000);
  assert(app.last(Type::PLAY_PAUSE) == 1);
  assert(app.count(Type::RATE_LIMITED) == 0);
}

// The held song stays, and what follows it is the new list's: also when the
// held one is the second, or Previous left another song loaded behind it.
void replaceNext(bool second, bool back = false) {
  App app(300, 60000);
  app.tells = true;
  gGrants = second ? 1 : 0;
  app.loadHeld();
  if (back) {
    assert(app.spirc->nextSong());
    reach(app.count(Type::RATE_LIMITED) == 3);
    assert(app.spirc->previousSong() && app.index() == 0);
    reach(app.count(Type::RATE_LIMITED) == 5);
  }
  const std::vector<size_t> songs =
      second ? std::vector<size_t>{0, 1, 0} : std::vector<size_t>{0, 2, 1};
  std::vector<cspot::TrackReference> list;
  for (const size_t i : songs) list.push_back(gRefs[i]);
  app.receive(MessageType_kMessageTypeReplace, 0, 0, {gRefs[0], gRefs[1]});
  app.receive(MessageType_kMessageTypeReplace, 0, 0, list);
  gGrants = 3;
  reach(app.heardAre(songs));
  assert(app.count(Type::FLUSH) == 0 && app.count(Type::TRACK_FAILED) == 0);
}

// The token is gone, the song is given up, and right then the list is edited.
// It goes on with the next song, or tries that one again if none is left. More
// edits do not bring it back either: while the next one loads (also if that is
// another one by then), and when that has a key but was not heard yet.
void replaceGivenUp(bool last, bool other = false) {
  App app(300, 600000);
  std::atomic<bool> once{false};
  app.hook = [&](Type type) {
    if (type == Type::TRACK_FAILED && !once.exchange(true)) {
      app.receive(MessageType_kMessageTypeReplace, 0, 0,
                  last ? std::vector<cspot::TrackReference>{gRefs[0]} : gRefs);
    }
  };
  app.loadHeld();
  if (other) app.spirc->notifyAudioReachedPlayback();  // as if some of it was heard
  gAccessKeyDelay = 1 << 30;
  assert(comesTrue([&] { return app.count(Type::TRACK_FAILED) == 1; }, 25000));
  assert(app.last(Type::TRACK_FAILED) == static_cast<int>(Reason::DOWNLOAD));
  pause(500ms);
  const auto list = other ? std::vector{gRefs[0], gRefs[2], gRefs[1]} : gRefs;
  if (!last) {
    app.receive(MessageType_kMessageTypeReplace, 90000, 0, list);
    assert(app.index() == other);
    gLength = INT_MAX / 2;
  }
  gGrants = 5;  // each edit asks again for what follows
  gAccessKeyDelay = 0;
  const size_t next = last ? 0 : other ? 2 : 1;
  reach(app.heardAre({next}));
  assert(app.last(Type::PLAYBACK_START) == 0);
  if (other) {  // the queue is at this one already
    std::unique_lock lock(app.mutex);
    const std::string entry = app.entry;
    lock.unlock();
    app.spirc->notifyAudioReachedPlayback(entry);
    assert(app.count(Type::TRACK_INFO) == 2 && app.index() == 1);
  }
  if (!last) {
    app.receive(MessageType_kMessageTypeReplace, 0, other, list);
    pause(200ms);
    if (!other) {  // now it is heard
      std::unique_lock lock(app.mutex);
      const std::string entry = app.entry;
      lock.unlock();
      app.spirc->notifyAudioReachedPlayback(entry);
    }
    gLength = 5;
    reach(app.heardAre({next, 3 - next}));
  }
  assert(app.count(Type::FLUSH) == (last || other ? 1 : 0));
  assert(app.count(Type::TRACK_FAILED) == 1 && app.last(Type::PLAY_PAUSE) == 0);
}

// Pause while the first song is held is Pause, though there was no sound yet.
void button() {
  Console app(300, 60000);
  gLength = 400;
  assert(app.now().paused);
  app.load();
  reach(app.now().held);
  assert(!app.now().paused && app.now().silent);
  app.press();
  assert(app.now().paused && app.spirc->getTrackPlayer()->startsPaused());
  reach(!app.now().held);
  gGrants = 1;
  reach(gReads > 0);
  pause(300ms);
  assert(app.speaker->grains == 0 && app.now().paused);
  app.press();
  reach(app.speaker->grains > 0);
  assert(!app.now().paused && !app.now().silent);
}

// Paused, then Next onto a held song: Pause and Play are for that one, and
// nothing of the song before is heard any more.
void buttonNext() {
  Console app(300, 60000);
  gLength = 400;
  gGrants = 1;
  app.load();
  reach(app.speaker->grains > 20);
  app.press();
  reach(app.now().silent);
  assert(app.now().paused);
  pause(50ms);
  const int had = app.speaker->grains;
  assert(app.spirc->nextSong());
  assert(!app.now().paused);
  reach(app.now().held);
  app.press();
  assert(app.now().paused);
  app.press();
  assert(!app.now().paused);
  pause(300ms);
  assert(app.speaker->grains == had);
}

// The list is over: paused, though its last song does not load again. But not
// when something else was started during its last seconds.
void ended(bool other) {
  Console app(300, 60000);
  gLength = other ? 200 : 20;
  gGrants = 1;
  assert(app.spirc->loadContext("x", kUris, 2, false));
  reach(app.speaker->grains > 0);
  if (other) {
    reach(gReads > gLength);
    pause(100ms);
    app.load();
  }
  reach(app.now().silent);
  pause(300ms);
  assert(app.now().paused == !other && app.now().held == other);
}

// The output finds the list over, and something else is started right then:
// before it gets to say so, or while it does.
void endedStale(bool seek) {
  App app(300, 60000);
  gLength = 20;
  gGrants = 1;
  assert(app.spirc->loadContext("x", kUris, 2, false));
  reach(app.count(Type::DEPLETED) == 1);
  const int over = app.last(Type::DEPLETED);
  if (seek) {
    app.spirc->seekMs(3000);
  } else {
    app.load();
  }
  app.spirc->notifyAudioEnded(over);
  assert(!app.spirc->getTrackPlayer()->startsPaused());
}
void endedMeanwhile() {
  std::atomic<bool> armed{false}, loaded{false};
  Console* console = nullptr;
  std::thread user;
  gOnClock = [&] {
    if (armed && console->speaker->thread.load() == std::this_thread::get_id() &&
        armed.exchange(false)) {
      user = std::thread([&] {
        console->load();
        loaded = true;
      });
      comesTrue([&] { return loaded.load(); }, 500);
    }
  };
  Console app(300, 60000);
  console = &app;
  gLength = 20;
  gGrants = 1;
  assert(app.spirc->loadContext("x", kUris, 2, false));
  reach(app.speaker->grains > 0);
  armed = true;
  reach(loaded.load());
  user.join();
  reach(app.now().held);
  assert(!app.now().paused && !app.spirc->getTrackPlayer()->startsPaused());
}

// Next on the last song just as its last bit is decoded: it starts over, and
// that it is over is not news any more.
void endedReset() {
  std::atomic<bool> once{false};
  App* user = nullptr;
  gOnEnd = [&] {
    if (!once.exchange(true)) {
      gLength = INT_MAX / 2;
      assert(!user->spirc->nextSong());
    }
  };
  App app(300, 60000);
  user = &app;
  gGrants = 1;
  assert(app.spirc->loadContext("x", kUris, 2, false));
  reach(app.count(Type::PLAYBACK_START) == 2);
  pause(100ms);
  assert(app.count(Type::DEPLETED) == 0);
}

// A seek while a song's last bit is read, or right after that was taken for its
// end: it goes on from there. That the list is over is news only after it, and
// the seek is not for the next song.
void seekAtEnd(bool closing, bool last) {
  std::atomic<bool> once{false};
  App* user = nullptr;
  size_t overBefore = 1;
  (closing ? gOnClose : gOnEnd) = [&] {
    if (!once.exchange(true)) {
      user->spirc->seekMs(7000);
      overBefore = user->count(Type::DEPLETED);
      gReads = 0;
      gLength = INT_MAX / 2;
    }
  };
  App app(300, 60000);
  user = &app;
  gGrants = 2;
  assert(app.spirc->loadContext("x", kUris, last ? 2 : 0, false));
  reach(gSeekTo == 7000 && gReads > 100);
  assert(overBefore == 0 && app.count(Type::DEPLETED) == 0);
  assert(app.heardAre({last ? 2u : 0u}));
  assert(app.count(Type::PLAYBACK_START) == (closing ? 2 : 1));
  assert(!app.spirc->getTrackPlayer()->startsPaused());
  gLength = 5;
  if (last) {
    reach(app.count(Type::DEPLETED) == 1);
    app.spirc->notifyAudioEnded(app.last(Type::DEPLETED));
    assert(app.spirc->getTrackPlayer()->startsPaused());
  } else {
    reach(app.heardAre({0, 1}));
  }
}

// The stream breaks in the middle of a song, and the next one is held. A seek
// tries the song again, and now it plays: an edit of the list leaves it alone.
void breaksRetried() {
  App app(300, 600000);
  gLength = INT_MAX / 2;
  gGrants = 1;
  gBreaks = 1;
  app.load();
  reach(app.count(Type::TRACK_FAILED) == 1 && app.last(Type::RATE_LIMITED) == 1);
  assert(app.last(Type::TRACK_FAILED) == static_cast<int>(Reason::DOWNLOAD));
  assert(app.heardAre({0}) && app.last(Type::PLAY_PAUSE) == 0);
  app.spirc->seekMs(3000);
  reach(app.count(Type::PLAYBACK_START) == 2 && gReads > 100);
  assert(app.last(Type::PLAYBACK_START) == 3000);
  auto list = gRefs;
  list.push_back(gRefs[2]);
  app.receive(MessageType_kMessageTypeReplace, 3000, 0, list);
  pause(300ms);
  assert(app.count(Type::FLUSH) == 0 && app.index() == 0);
  assert(app.heardAre({0}) && app.count(Type::TRACK_FAILED) == 1);
}

// It breaks in one song, which goes on with the next, and in that one too, the
// last: what was decoded of it is still heard, then it stops. Play tries again.
void breaksLast() {
  App app(300, 60000);
  std::atomic<bool> drained{false};
  app.spirc->getTrackPlayer()->setDrainedCallback([&] { return drained.load(); });
  gGrants = 3;
  gBreaks = 2;
  assert(app.spirc->loadContext("x", kUris, 1, false));
  reach(app.heardAre({1, 2}) && gBreaks == 0);
  pause(400ms);
  assert(app.count(Type::TRACK_FAILED) == 1 && app.last(Type::PLAY_PAUSE) == 0);
  drained = true;
  reach(app.count(Type::TRACK_FAILED) == 2);
  assert(app.last(Type::TRACK_FAILED) == static_cast<int>(Reason::DOWNLOAD));
  assert(app.last(Type::PLAY_PAUSE) == 1 && app.count(Type::DEPLETED) == 0);
  const int had = gReads;
  pause(400ms);
  assert(gReads == had && app.count(Type::TRACK_FAILED) == 2);
  app.spirc->setPause(false);
  reach(app.count(Type::DEPLETED) == 1);
  assert(app.heardAre({1, 2}) && app.index() == 2);
  assert(app.count(Type::TRACK_FAILED) == 2 && app.last(Type::PLAY_PAUSE) == 0);
}

// Paused, Next, and a seek before that song is there, which is not held but
// slow: it starts there by itself, or with one Play if it was paused again. The
// seek may also come when it has its key and the file is being opened.
void seekSlow(bool paused, bool opening) {
  std::atomic<bool> armed{false};
  App* user = nullptr;
  gOnFile = [&] {
    if (armed.exchange(false)) user->spirc->seekMs(7000);
  };
  Console app(300, 60000);
  user = &app;
  gLength = 400;
  gGrants = 2;
  gAnswered = 1;
  app.load();
  reach(app.speaker->grains > 20 && gPosts == 2);
  app.press();
  reach(app.now().silent);
  pause(50ms);
  const int had = app.speaker->grains;
  assert(app.spirc->nextSong() && !app.now().paused);
  if (paused) app.press();
  if (opening) {
    armed = true;
  } else {
    app.spirc->seekMs(7000);
  }
  gReads = 0;
  gAnswered = INT_MAX;
  if (paused) {
    reach(gSeekTo == 7000 && gReads > 0);
    pause(200ms);
    assert(app.speaker->grains == had && app.now().paused);
    app.press();
  }
  reach(app.speaker->grains > had);
  const NowPlaying now = app.now();
  assert(!now.paused && !now.held && gSeekTo == 7000);
  assert(now.position_ms >= 7000 && now.position_ms < 12000);
}

// The system has no lock left for the next song's entry. If it has one when
// that song is needed, nobody notices.
void noRoomOnce() {
  App app(300, 60000);
  app.tells = true;
  gLength = INT_MAX / 2;
  gGrants = 3;
  gRoom = 1;
  app.load();
  reach(gRefused > 0);
  gRoom = -1;
  gLength = 5;
  reach(app.heardAre({0, 1, 2}));
  assert(app.count(Type::TRACK_FAILED) == 0);
}

// Else it stops there and says so, each time Play is pressed, until it works.
void noRoom() {
  App app(300, 60000);
  gGrants = 3;
  gRoom = 1;
  app.load();
  for (const size_t failures : {1, 2}) {
    reach(app.count(Type::TRACK_FAILED) == failures);
    pause(400ms);
    assert(app.count(Type::TRACK_FAILED) == failures);
    assert(app.last(Type::TRACK_FAILED) == static_cast<int>(Reason::NO_MEMORY));
    assert(app.last(Type::PLAY_PAUSE) == 1 && app.heardAre({0}));
    if (failures == 2) gRoom = -1;
    app.spirc->setPause(false);
  }
  reach(app.heardAre({0, 1, 2}));
  assert(app.index() == 1 && app.last(Type::PLAY_PAUSE) == 0);
  assert(app.count(Type::TRACK_FAILED) == 2);
}

// But not while the song before is still heard.
void noRoomHeard() {
  Rig rig(300, 60000);
  rig.drained = false;
  gGrants = 1;
  gRoom = 1;
  rig.start();
  reach(rig.loaded == 1 && gRefused > 2);
  pause(400ms);
  assert(rig.failed == 0);
  rig.drained = true;
  reach(rig.failed == 1);
  assert(rig.halts == 1);
}

// Playback is about to stop, for want of room or as the last song is no good,
// and right then another list comes: all of a Load, or only its first half. That
// one plays, and nothing is said about the one before. Nor if there is no room
// for its entry either, at first; the same for Next and for a row of the list.
enum class Instead { LOAD, LIST, LIST_AFTER_BAD, NEXT, ROW };
void haltReplaced(Instead what) {
  App app(300, 60000);
  const bool bad = what == Instead::LIST_AFTER_BAD;
  std::atomic<bool> once{false};
  app.spirc->getTrackPlayer()->setDrainedCallback([&] {
    if (!once.exchange(true)) {
      if (what == Instead::LOAD) {
        assert(app.spirc->loadContext("x", kUris, 1, false));  // no room either
        gRoom = -1;
      } else {
        auto queue = app.spirc->getTrackQueue();
        const int refused = gRefused;
        if (what == Instead::NEXT) {
          assert(queue->skipTrack(Skip::NEXT));
        } else if (what == Instead::ROW) {
          assert(queue->jumpTo(2));
        } else {
          queue->updateTracks(0, true);
        }
        assert(bad || gRefused > refused);
        gRoom = -1;
      }
    }
    return true;
  });
  gGrants = 4;
  if (bad) {
    gBadFiles = 1;
    assert(app.spirc->loadContext("x", kUris, 2, false));
    reach(app.heardAre({2}));
  } else {
    gRoom = 1;
    app.load();
    // Nobody says that a song is heard, so the list stays at its first: that one
    // and the next are all that is loaded.
    reach(app.heardAre(what == Instead::ROW    ? std::vector<size_t>{0, 2}
                       : what == Instead::LIST ? std::vector<size_t>{0, 1}
                                               : std::vector<size_t>{0, 1, 2}));
  }
  assert(once && app.count(Type::TRACK_FAILED) == 0);
  for (const int paused : app.all(Type::PLAY_PAUSE)) assert(!paused);
  assert(!app.spirc->getTrackPlayer()->startsPaused());
  const bool second = what == Instead::LOAD || what == Instead::NEXT;
  assert(app.index() == (bad || what == Instead::ROW ? 2 : second ? 1 : 0));
}

// The same for the song that is picked: Play finds it, and where it starts.
void noRoomStart(bool back) {
  App app(300, 60000);
  gGrants = 2;
  if (back) {
    gLength = INT_MAX / 2;
    assert(app.spirc->loadContext("x", kUris, 1, false));
    reach(app.heardAre({1}));
  }
  gRoom = 0;
  if (back) {
    assert(app.spirc->previousSong());
  } else {
    app.receive(MessageType_kMessageTypeLoad, 5000, 0);
  }
  reach(app.count(Type::TRACK_FAILED) == 1);
  assert(app.last(Type::PLAY_PAUSE) == 1 && app.index() == 0);
  gRoom = -1;
  gGrants = 1;
  app.spirc->setPause(false);
  reach(app.count(Type::PLAYBACK_START) == (back ? 2 : 1));
  assert(app.last(Type::PLAYBACK_START) == (back ? 0 : 5000));
  reach(app.heardAre(back ? std::vector<size_t>{1, 0} : std::vector<size_t>{0}));
}

// The first play after pairing arrives paused. Once that is over, a song that
// still loads is one that plays. Not here: a Play pressed during those seconds.
// LocalEngine::pump() then tells Spotify once more that it is paused, as on
// main; only the sign-in on the console gets there.
void pairing() {
  Console app(300, 60000);
  app.player.hold_play(true);
  app.load();
  reach(app.now().held);
  assert(app.now().paused);
  app.player.hold_play(false);
  assert(!app.now().paused);
}

// Silent after the notice has gone, as there is no token: it is playing, but
// the app does not count the position on until there is sound.
void frozen() {
  Console app(300, 60000);
  gLength = 200;
  gGrants = 1;
  app.load();
  reach(app.now().duration_ms > 0);
  NowPlaying now = app.now();
  assert(!now.paused && !now.silent);
  assert(core::position_after(now, 1000) == now.position_ms + 1000);
  assert(core::position_after(now, 1 << 30) == now.duration_ms);
  reach(app.now().held);
  gAccessKeyDelay = 1 << 30;
  reach(!app.now().held);
  now = app.now();
  assert(!now.paused && now.position_ms > 0);  // the core does not end either
  assert(core::position_after(now, 5000) == now.position_ms);
  pause(700ms);
  assert(app.now().position_ms == now.position_ms && !app.now().paused);
  gGrants = 1;
  gAccessKeyDelay = 0;
  reach(!app.now().silent);
  now = app.now();
  assert(core::position_after(now, 1000) == now.position_ms + 1000);
}

// One Replace after another does not put off the limit: neither for the song
// that is selected, nor for the one after it when that is what is waited for.
void replaceRepeated(bool second) {
  App app(200, 2000);
  gGrants = second ? 1 : 0;
  app.loadHeld();
  const auto since = Clock::now();
  auto list = gRefs;
  while (app.count(Type::TRACK_FAILED) == 0 && Clock::now() - since < 6s) {
    list.push_back(gRefs[2]);
    app.receive(MessageType_kMessageTypeReplace, 0, 0, list);
    pause(150ms);
  }
  assert(app.all(Type::TRACK_FAILED) ==
         std::vector<int>{static_cast<int>(Reason::RATE_LIMITED)});
  assert(app.count(Type::FLUSH) == 0);
  assert(app.all(Type::RATE_LIMITED) == (std::vector<int>{1, 0}));
  // The list is the new one all the same.
  int index = -1;
  const auto tracks = app.spirc->getTrackQueue()->snapshot(index);
  assert(index == 0 &&
         std::equal(tracks.begin(), tracks.end(), list.begin(), list.end(),
                    [](const auto& a, const auto& b) { return a.gid == b.gid; }));
}

// After the limit an edit of the list is not Play: it stays stopped, and Play
// finds the song at its new place, where it was to start.
void replaceHalted() {
  App app(200, 1200);
  app.loadHeld();
  app.spirc->seekMs(7000);
  reach(app.count(Type::TRACK_FAILED) == 1);
  const std::vector<cspot::TrackReference> moved = {gRefs[2], gRefs[0], gRefs[1]};
  app.receive(MessageType_kMessageTypeReplace, 0, 1, moved);
  assertQuiet();
  assert(app.last(Type::PLAY_PAUSE) == 1 && app.count(Type::FLUSH) == 0);
  assert(app.count(Type::TRACK_FAILED) == 1 && app.last(Type::RATE_LIMITED) == 0);
  gGrants = 1;
  app.spirc->setPause(false);
  reach(app.count(Type::PLAYBACK_START) == 1);
  assert(app.last(Type::PLAYBACK_START) == 7000 && app.index() == 1);
}

// Another song selected, or the list loaded again, is a new start.
void replaceOther(bool load) {
  App app(200, 1200);
  app.loadHeld();
  reach(app.count(Type::TRACK_FAILED) == 1);
  app.receive(load ? MessageType_kMessageTypeLoad : MessageType_kMessageTypeReplace,
              0, load ? 0 : 1);
  reach(app.all(Type::RATE_LIMITED) == (std::vector<int>{1, 0, 1}));
  gGrants = 1;
  reach(app.count(Type::PLAYBACK_START) == 1);
  assert(app.index() == (load ? 0 : 1));
}

// Next onto a held song and back: the silence is not playing time.
void previous() {
  App app(300, 60000);
  gGrants = 1;
  app.load();
  reach(app.count(Type::PLAYBACK_START) == 1);
  gClockMs += 90000;
  assert(app.spirc->nextSong());
  reach(app.last(Type::RATE_LIMITED) == 1);
  gClockMs += 10000;
  assert(app.spirc->previousSong());
  assert(app.index() == 0);
}

const struct {
  const char* name;
  std::function<void()> run;
} kScenarios[] = {
    {"recover", recover},
    {"pause", pausedInHold},
    {"limit", limit},
    {"buffered", buffered},
    {"rested", rested},
    {"no-token", noToken},
    {"skip-to-slow", skipToSlow},
    {"bad-file", badFile},
    {"refused-login", refusedLogin},
    {"race", race},
    {"skipped", skipped},
    {"next", next},
    {"takeover", takeover},
    {"takeover-local", takeoverLocal},
    {"seek", [] { seek(false); }},
    {"seek-late", [] { seek(true); }},
    {"replace", [] { replace(false); }},
    {"replace-paused", [] { replace(true); }},
    {"replace-key", replaceKey},
    {"replace-slow", replaceSlow},
    {"replace-next", [] { replaceNext(false); }},
    {"replace-next-second", [] { replaceNext(true); }},
    {"replace-next-back", [] { replaceNext(false, true); }},
    {"replace-given-up", [] { replaceGivenUp(false); }},
    {"replace-given-up-last", [] { replaceGivenUp(true); }},
    {"replace-given-up-other", [] { replaceGivenUp(false, true); }},
    {"button", button},
    {"button-next", buttonNext},
    {"ended", [] { ended(false); }},
    {"ended-other", [] { ended(true); }},
    {"ended-stale", [] { endedStale(false); }},
    {"ended-stale-seek", [] { endedStale(true); }},
    {"ended-meanwhile", endedMeanwhile},
    {"ended-reset", endedReset},
    {"seek-last-read", [] { seekAtEnd(false, true); }},
    {"seek-ended", [] { seekAtEnd(true, true); }},
    {"seek-ended-next", [] { seekAtEnd(true, false); }},
    {"breaks-retried", breaksRetried},
    {"breaks-last", breaksLast},
    {"seek-slow", [] { seekSlow(false, false); }},
    {"seek-slow-paused", [] { seekSlow(true, false); }},
    {"seek-opening", [] { seekSlow(false, true); }},
    {"no-room", noRoom},
    {"no-room-once", noRoomOnce},
    {"no-room-heard", noRoomHeard},
    {"no-room-start", [] { noRoomStart(false); }},
    {"no-room-back", [] { noRoomStart(true); }},
    {"no-room-replaced", [] { haltReplaced(Instead::LOAD); }},
    {"no-room-relisted", [] { haltReplaced(Instead::LIST); }},
    {"no-room-skipped", [] { haltReplaced(Instead::NEXT); }},
    {"no-room-jumped", [] { haltReplaced(Instead::ROW); }},
    {"bad-file-relisted", [] { haltReplaced(Instead::LIST_AFTER_BAD); }},
    {"pairing", pairing},
    {"frozen", frozen},
    {"replace-repeated", [] { replaceRepeated(false); }},
    {"replace-repeated-second", [] { replaceRepeated(true); }},
    {"replace-halted", replaceHalted},
    {"replace-other", [] { replaceOther(false); }},
    {"load-again", [] { replaceOther(true); }},
    {"previous", previous},
};

}  // namespace

// All of them, or the ones named.
int main(int argc, char** argv) {
  std::vector<std::pair<pid_t, std::string>> children;
  for (const auto& scenario : kScenarios) {
    if (argc > 1 && std::find(argv + 1, argv + argc, std::string(scenario.name)) ==
                        argv + argc) {
      continue;
    }
    const std::string log =
        std::string("build/tests/player-") + scenario.name + ".txt";
    const pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
      const int out = open(log.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644);
      dup2(out, STDOUT_FILENO);
      dup2(out, STDERR_FILENO);
      alarm(60);  // it hangs
      bell::setDefaultLogger();
      spotify();
      scenario.run();
      std::exit(0);
    }
    children.emplace_back(child, log);
  }
  int failed = 0;
  for (const auto& [child, log] : children) {
    int status = 0;
    waitpid(child, &status, 0);
    if (status != 0) {
      ++failed;
      std::cout << "player: FAILED, see " << log << '\n'
                << std::ifstream(log).rdbuf() << std::endl;
    }
  }
  if (failed == 0) std::puts("player: ok");
  return failed != 0;
}
