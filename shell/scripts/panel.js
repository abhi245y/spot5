// SPDX-License-Identifier: GPL-3.0-or-later
// Spot5's card in the PS5 Control Center (NPXS40003): what plays, and its controls.
// From Dcord's control-center/scripts/panel.js (same author): finding React, the ControlButton
// sniffing, the jsx wrappers, the store patching and the Customize guard are its code with Spot5's
// own names. Both can be in one Control Center, loaded in either order.
// The interface to the worker: shell/README.md.
// Pure ASCII so RNPS EvalScript (UTF-16 length) never truncates bytes.
(function (g) {
  if (g.__spot5PanelInstalled) return;

  var ASSETS = "/user/data/spot5/shell/";
  var CONTROL_ID = "spot5";
  var hasOwn = Object.prototype.hasOwnProperty;

  function log(msg) {
    try {
      if (g.console && g.console.log) g.console.log("[spot5] " + msg);
      else if (typeof g.nativeLoggingHook === "function")
        g.nativeLoggingHook("[spot5] " + msg, 1);
    } catch (e) {}
  }

  function ownKeys(obj) {
    try { return Object.getOwnPropertyNames(obj); }
    catch (e) { return []; }
  }

  function has(obj, k) {
    try { return obj != null && hasOwn.call(obj, k); }
    catch (e) { return false; }
  }

  function shallowCopy(obj) {
    var out = {};
    for (var k in obj) {
      if (has(obj, k)) out[k] = obj[k];
    }
    return out;
  }

  function findExports(predicate) {
    var sources = [];
    if (g.base_dll && g.base_dll.c) sources.push(g.base_dll.c);
    if (g.__spot5Require && g.__spot5Require.c) sources.push(g.__spot5Require.c);
    for (var s = 0; s < sources.length; s++) {
      var cache = sources[s];
      var ids = ownKeys(cache);
      for (var i = 0; i < ids.length; i++) {
        var entry = cache[ids[i]];
        var ex = entry && entry.exports;
        if (!ex || (typeof ex !== "object" && typeof ex !== "function")) continue;
        try {
          if (predicate(ex, ids[i])) return ex;
        } catch (e) {}
      }
    }
    return null;
  }

  var React = findExports(function (ex) {
    return typeof ex.createElement === "function" &&
           typeof ex.useState === "function" &&
           typeof ex.useEffect === "function";
  });

  if (!React) {
    log("ERROR: React not found in base_dll or require cache");
    return;
  }
  g.__spot5PanelInstalled = true;

  var h = React.createElement;
  var ControlButton = null;
  var FunctionControlComp = null;
  var waitingButtons = [];

  function findFunctionControl() {
    if (FunctionControlComp) return FunctionControlComp;
    var mod = findExports(function (ex) {
      return has(ex, "FunctionControl") &&
             (typeof ex.FunctionControl === "function" ||
              (ex.FunctionControl && typeof ex.FunctionControl === "object"));
    });
    if (mod && mod.FunctionControl) {
      FunctionControlComp = mod.FunctionControl;
      log("found FunctionControl in module cache");
    }
    return FunctionControlComp;
  }

  function notifyButtonReady() {
    var list = waitingButtons.slice();
    waitingButtons.length = 0;
    for (var i = 0; i < list.length; i++) {
      try { list[i](); } catch (e) {}
    }
  }

  // ---- State: the worker answers "pull" with __spot5Feed(text) before console.log returns ----
  // position is where the track was at the time `at`; it is counted on from there.
  // null: the core does not say it, and the part that would show it is left out.
  var OFF = { running: false, signedIn: false, track: "", title: "", artist: "", album: "", cover: "", duration: 0, position: 0, at: 0, paused: false, still: false, failure: "", volume: 0,
    shuffle: null, repeat: null, quality: null, maxQuality: null, playing: null, sleep: null, sleepLeft: 0, queue: null,
    menu: "", list: null, image: "", small: "" };
  var model = OFF;
  var line = "", lineAt = 0, queueLine = ""; // the last lines taken, and when the state first came
  var unmuted = 0; // the level to go back to
  var dirty = false; // a press changed the model: take the next state even if it is the same
  var sent = 0; // when the last command left
  var seeking = null; // { to, timer }: Left and Right are still being pressed
  var unread = ""; // the last state that could not be read: logged once
  var ui = { broken: false, open: false, listeners: [] };

  function emit() {
    var list = ui.listeners.slice();
    for (var i = 0; i < list.length; i++) {
      try { list[i](); } catch (e) { log("listener: " + e); }
    }
  }

  // Renders again only when sig() gives something new.
  function useModel(sig) {
    var value = React.useState(sig);
    React.useEffect(function () {
      var cb = function () { value[1](sig()); };
      ui.listeners.push(cb);
      cb();
      return function () {
        var at = ui.listeners.indexOf(cb);
        if (at >= 0) ui.listeners.splice(at, 1);
      };
    }, []);
  }

  // Each character of the text is one byte of UTF-8. null: not a state this card can read.
  function read(text) {
    try {
      var d = JSON.parse(decodeURIComponent(text.replace(/[\s\S]/g, function (c) {
        return "%" + (256 + (c.charCodeAt(0) & 255)).toString(16).slice(1);
      })));
      return d && d.v === 1 ? d : null;
    } catch (e) { return null; }
  }
  function str(v) { return typeof v === "string" ? v : ""; }
  function num(v, max) { return typeof v === "number" && v > 0 ? Math.min(v, max) : 0; }
  function flag(v) { return typeof v === "boolean" ? v : null; }
  function whole(v, low, high) { return typeof v === "number" && v >= low && v <= high ? Math.round(v) : null; }
  // The second line: what comes next. null: an older core, or nothing readable.
  function queueOf(text) {
    var d = text ? read(text) : null;
    if (!d || !Array.isArray(d.songs)) return null;
    return {
      from: str(d.from),
      songs: d.songs.filter(function (s) { return Array.isArray(s) && str(s[0]); }).slice(0, 4)
        .map(function (s) { return { id: s[0], title: str(s[1]), artist: str(s[2]) }; })
    };
  }

  g.__spot5Feed = function (text, more) {
    var now = Date.now();
    if (now >= sent && now - sent < 600) return; // may be from before the command
    more = str(more); // an older worker passes the state alone
    if (text === line && more === queueLine && !dirty) return;
    var d = null;
    if (text !== "") { // "": no core is connected
      d = read(text);
      if (!d) {
        if (text !== unread) log("unreadable state (" + String(text).length + " bytes)");
        unread = text;
        return;
      }
    }
    if (text !== line) { line = text; lineAt = now; }
    queueLine = more;
    dirty = false;
    var next = !d ? OFF : {
      running: true, signedIn: d.signed_in === true, track: str(d.track), title: str(d.title), artist: str(d.artist),
      album: str(d.album), cover: str(d.cover), duration: num(d.duration, 1e9), position: num(d.position, 1e9), at: lineAt,
      paused: d.paused === true, still: d.still === true, failure: str(d.failure), volume: Math.round(num(d.volume, 10)),
      shuffle: flag(d.shuffle), repeat: flag(d.repeat), quality: whole(d.quality, 0, 3), maxQuality: whole(d.max_quality, 0, 3),
      playing: whole(d.playing, 0, 3), sleep: whole(d.sleep, -1, 60), sleepLeft: num(d.sleep_left, 3600),
      queue: queueOf(more),
      menu: /^[0-9a-f]{32}$/.test(d.menu) ? d.menu : "", list: whole(d.list, 0, 4294967295), image: str(d.image), small: /^https:\/\//.test(d.small) ? d.small : ""
    };
    if (next.track !== model.track) dropSeek();
    if (next.list !== model.list && lists.next) lists.next.stale = true;
    model = next;
  };
  function pull() {
    try { console.log("[spot5] pull"); } catch (e) {}
    try { refresh(); } catch (e) { log("refresh: " + e); }
    emit();
  }

  function kind() { return !model.running ? "off" : !model.signedIn ? "out" : !model.track ? "idle" : "track"; }
  function failed() { return model.paused || model.still ? model.failure : ""; } // gone at once when Play is pressed
  function position() {
    if (seeking) return seeking.to;
    var p = model.position + (model.paused || model.still ? 0 : Math.max(0, Date.now() - model.at));
    return model.duration ? Math.min(p, model.duration) : p;
  }

  // ---- Commands: the card shows them at once, the next state has the last word ----
  function send(command) {
    sent = Date.now();
    dirty = true;
    try { console.log("[spot5] do " + command); } catch (e) {}
  }
  function change(fields) {
    model = mix(model, { position: position(), at: Date.now() }, fields);
  }
  function dropSeek() {
    if (seeking) clearTimeout(seeking.timer);
    seeking = null;
  }
  // Held Left or Right moves many times a second: send only where it stops.
  function seek(way) {
    if (!model.duration) return;
    var to = Math.round(Math.max(0, Math.min(model.duration, position() + way * 10000)));
    dropSeek();
    seeking = { to: to, timer: setTimeout(function () {
      seeking = null;
      change({ position: to });
      send("seek " + to);
      emit();
    }, 400) };
    emit();
  }
  function setVolume(v) {
    if (v === model.volume) return;
    change({ volume: v });
    send("volume " + v);
    emit();
  }
  function turn(way) { setVolume(Math.max(0, Math.min(10, model.volume + way))); }
  var QUALITIES = ["96 kbps", "160 kbps", "320 kbps", "Lossless"]; // as Control Room's
  var SLEEP = [0, 15, 30, 45, 60, -1]; // minutes; -1: the end of the song
  function jump(songs, i) { // as the row was drawn: the queue can be another one by now
    var id = songs[i].id; // the same song can be there twice
    var before = songs.slice(0, i).filter(function (s) { return s.id === id; }).length;
    dropSeek();
    change({ position: 0, paused: false });
    send("jump " + id + (before ? " " + before : ""));
    emit();
  }
  function press(id) {
    if (id === "note" && kind() === "idle" && model.paused && failed()) id = "play"; // the note asks for it, and has no other button
    if (id === "like") like();
    else if (id === "add" || id === "radio" || id === "settings") toggle(id);
    else if (id === "play") {
      change({ paused: !model.paused });
      send(model.paused ? "pause" : "play");
    } else if (id === "next" || id === "previous") {
      dropSeek();
      change({ position: 0, paused: false });
      send(id);
    } else if (id === "shuffle" || id === "repeat") {
      var to = {};
      to[id] = !model[id];
      change(to);
      send(id + " " + (to[id] ? 1 : 0));
    } else if (id === "volume") { // mute and back
      if (model.volume) unmuted = model.volume;
      return setVolume(model.volume ? 0 : unmuted || 5);
    } else if (id === "stop") {
      dropSeek();
      model = OFF;
      send("quit");
    }
    emit();
  }

  // ---- The core's own answers: GET http://127.0.0.1:7870/<key>/<name>?... (shell/README.md) ----
  var LINK = "http://127.0.0.1:7870/", LIKED = "spotify:collection:tracks";
  var LATE = "Spot5 didn't answer. Try again.";
  function online() { return !!(model.menu && g.XMLHttpRequest); }
  // done(answer), null when none came within `wait` ms.
  var askedAt = 0;
  function ask(name, fields, done, wait) {
    var x = null, over = false, timer = 0;
    askedAt = Date.now();
    function end() {
      if (over) return;
      over = true;
      clearTimeout(timer);
      var d = null;
      try { if (x.status === 200) d = JSON.parse(x.responseText); } catch (e) {}
      if (!d) log("no answer to " + name);
      try { done(d); } catch (e) { log(name + ": " + e); }
      emit();
    }
    try {
      x = new g.XMLHttpRequest();
      x.onreadystatechange = function () { if (x.readyState === 4) end(); };
      x.onerror = end;
      x.open("GET", LINK + model.menu + "/" + name + "?" + Object.keys(fields).map(function (k) { return k + "=" + encodeURIComponent(fields[k]); }).join("&"));
      timer = setTimeout(function () { end(); try { x.abort(); } catch (e) {} }, wait || 28000);
      x.send(null);
    } catch (e) { log(name + ": " + e); end(); }
  }

  // ---- What the menu knows beyond the state line ----
  var version = 0; // of everything below: the list pane draws again when it changes
  var look = { track: "", image: "", liked: null, raw: "", light: "" }; // the song's heart and its cover's colours
  var note = { text: "", bad: false, until: 0 }; // said in the album's place for a moment
  var saving = {}; // song + place: on its way to Spotify
  // The page beside the song: "next", "radio", "add" or "settings". `song` is what it was opened for.
  var page = { name: "next", song: "", title: "", state: "ready", error: "", radio: null, places: [] };
  var runs = 0; // pages opened
  var spots = {}; // per page: the row last used and how far the list is scrolled (px)
  var lists = {}; // "next" and "radio": songs, fetched in pieces around what is shown
  var stopAsked = 0; // when Stop was pressed the first time

  function newList(of) { return { of: of, total: null, rows: {}, stale: true, busy: false, tries: 0, home: false }; }
  function openPage(name, song, title) {
    var old = page;
    page = { name: name, song: song || "", title: title || "", state: "ready", error: "", radio: null, places: [] };
    if (name !== "next" || !spots.next) spots[name] = { row: 0, y: 0 };
    stopAsked = 0;
    version++;
    inside(); // the songs may have gone on meanwhile
    moving(old.view ? 0 : 0.35);
    if (motion() && old.view) page.under = old; // it stays until the words of the new one are drawn
    old.under = null;
    for (var id in refs) if (/^row/.test(id)) refs[id] = null; // but takes no focus any more
    if (name === "next") load(name);
  }
  function say(text, bad) { note = { text: text, bad: !!bad, until: Date.now() + 3500 }; }
  function noteNow() { return Date.now() < note.until ? note : null; }

  function about() {
    var track = model.track, image = model.image;
    if (!online() || !track || (look.track === track && look.image === image)) return; // the cover may come after the song
    var same = look.track === track;
    look = { track: track, image: image, liked: same ? look.liked : null, raw: look.raw, light: look.light, set: same && look.set, tries: same ? look.tries : 0 };
    ask("song", { song: track, image: image }, function (d) {
      if (look.track !== track || look.image !== image) return;
      var color = function (v) { return /^#[0-9a-f]{6}$/i.test(v) ? v : ""; };
      // A heart that was pressed knows better than this answer. No answer: two more tries.
      var liked = saving[track + LIKED] || look.set ? look.liked : d ? flag(d.liked) : null, tries = look.tries + 1;
      look = { track: track, image: liked === null && tries < 3 ? null : image, liked: liked, raw: color(d && d.raw), light: color(d && d.light), set: look.set, tries: tries };
    }, 9000);
  }

  // Fetches what is missing around the rows on screen.
  function load(name) {
    var list = lists[name], spot = spots[name];
    if (!list || !spot || list.busy || !online()) return;
    var first = Math.floor(spot.y / ROW_H), missing = list.stale;
    var end = Math.min(first + FIT + 6, list.total === null ? 0 : list.total);
    for (var i = Math.max(0, first - 4); i < end && !missing; i++)
      if (!list.rows[i] || (!list.rows[i][1] && list.tries < 5)) missing = true;
    if (!missing) return;
    var fresh = list.stale, from = Math.max(0, first - 12);
    if (from !== list.from) list.tries = 0; // names that did not come are asked for five times
    list.from = from;
    list.stale = false;
    list.busy = true;
    ask("list", { of: list.of, from: from, n: 40 }, function (d) {
      if (lists[name] !== list) return;
      list.busy = false;
      version++;
      if (!d || !Array.isArray(d.rows)) { list.stale = list.stale || fresh; list.failed = true; return; }
      var old = list.rows;
      if (fresh) { list.rows = {}; list.tries = 0; } else list.tries++;
      list.failed = false;
      list.total = num(d.total, 1e6);
      d.rows.forEach(function (row, i) { if (Array.isArray(row)) list.rows[from + i] = row; });
      if (!fresh) return ui.open && load(name);
      if (list.home) { // a song was chosen: the list begins after it
        list.home = false;
        spot.row = spot.y = 0;
        place(false);
      } else follow(name, old, list.rows);
      if (page.name === name) keepRow();
    }, 4000);
  }
  // The songs moved up under the focused one: it goes with them.
  function follow(name, old, rows) {
    var spot = spots[name], was = old[spot.row];
    if (!was || !spot.row || (rows[spot.row] && rows[spot.row][0] === was[0])) return;
    for (var by = 1; by <= 12 && by <= spot.row; by++) {
      var row = rows[spot.row - by];
      if (!row || row[0] !== was[0]) continue;
      spot.row -= by;
      spot.y = Math.max(0, spot.y - by * ROW_H);
      if (page.name === name) place(false);
      return;
    }
  }

  function refresh() {
    if (!ui.open || kind() !== "track") return;
    if (!lists.next) lists.next = newList("queue");
    about();
    load("next");
    if (page.name === "radio" && page.state === "ready") load("radio");
    // The core watches the list for changes only while it hears from the menu.
    if (online() && Date.now() - askedAt > 5000) ask("list", { of: "queue", from: 0, n: 0 }, function () {}, 4000);
  }

  // ---- What the presses do ----
  function save(song, to, on, done) { // shown at once, and taken back if it did not work
    if (saving[song + to]) return false;
    saving[song + to] = true;
    marked(song, to, on);
    ask("save", { song: song, to: to, on: on ? 1 : 0 }, function (d) {
      delete saving[song + to];
      version++;
      var ok = !!(d && d.ok);
      marked(song, to, ok ? on : !on);
      if (ok) done();
      else {
        say(str(d && d.error) || LATE, true);
        if (look.track === song) { look.set = false; look.image = null; look.tries = 0; } // it may have worked after all: Spotify is asked
      }
    });
    return true;
  }
  function like() {
    var song = model.track, on = !look.liked;
    if (!online()) return;
    if (!save(song, LIKED, on, function () { say(on ? "Added to Liked Songs" : "Removed from Liked Songs"); })) return;
    if (on && motion()) {
      heart.setValue(1);
      RN.Animated.sequence([
        RN.Animated.timing(heart, { toValue: 1.2, duration: 90, useNativeDriver: true }),
        RN.Animated.timing(heart, { toValue: 1, duration: 120, useNativeDriver: true })
      ]).start();
    }
  }
  function marked(song, to, on) { // the heart and the open list of playlists say the same
    if (to === LIKED && look.track === song) { look.liked = on; look.set = true; }
    if (page.name === "add" && page.song === song) page.places.forEach(function (p) { if (p.uri === to) p.holds = on; });
    version++;
  }
  function pick(item) { // a playlist
    var song = page.song, on = !item.holds;
    save(song, item.uri, on, function () { say((on ? "Added to " : "Removed from ") + item.name); });
  }
  // Opens a page that has to ask first. Its rows take the focus if it is still on the button.
  function fetchPage(name, song, title) {
    openPage(name, song, title);
    page.state = "loading";
    var mine = page;
    ask(name === "add" ? "places" : "radio", { song: song }, function (d) {
      if (page !== mine || !ui.open) return;
      version++;
      if (!d || d.error) {
        page.state = "error";
        page.error = str(d && d.error) || LATE;
      } else if (name === "add") {
        page.state = "ready";
        page.places = (Array.isArray(d.places) ? d.places : []).filter(Array.isArray)
          .map(function (p) { return { uri: str(p[0]), name: str(p[1]), image: str(p[2]), holds: p[3] === true }; });
        page.places.forEach(function (p) { if (p.uri === LIKED && look.track === song) { if (look.set) p.holds = look.liked; else look.liked = p.holds; } });
      } else {
        page.state = "ready";
        page.radio = { name: str(d.name) || "Song radio", image: str(d.image) };
        lists.radio = newList("radio");
        load("radio");
      }
      if (focused === name || focused === "row0") wanted = "row0"; // "Try again" was row 0 of the page before
    });
  }
  function toggle(name) {
    if (page.name === name) return openPage("next");
    if (name === "settings") { openPage(name); wanted = "row0"; }
    else if (online()) fetchPage(name, model.track, model.title);
  }
  function playRadio(index) {
    var name = page.radio.name;
    ask("play", { song: page.song, index: index }, function (d) {
      if (!d || !d.ok) return say("The radio didn't start. Try again.", true);
      say("Playing " + name);
      chosen();
      if (page.name !== "radio") return;
      openPage("next");
      wanted = "row0";
    }, 9000);
  }
  function jumpTo(row, ahead) {
    ask("jump", { song: row[0], ahead: ahead }, function (d) {
      if (d && d.ok) return chosen();
      say("That song is no longer in the list", true);
      lists.next.stale = true;
    }, 9000);
  }
  function chosen() { // another song, and another list after it
    dropSeek();
    change({ position: 0, paused: false });
    lists.next.stale = lists.next.home = true;
    setTimeout(pull, 150);
  }

  // ---- View layer (react-native + Sony primitives from NPXS40003's own bundle) ----
  var RN = null;
  var rnTried = false;
  var heart = null, coverIn = null, EASE; // Animated.Value
  function rn() {
    if (RN || rnTried) return RN;
    rnTried = true;
    // Module 1 is Sony's react-native on FW 13.00; otherwise search by shape.
    var c = g.__spot5Require && g.__spot5Require.c;
    var ex = c && c[1] && c[1].exports;
    var ok = function (m) { return m && m.View && m.Text && m.Image && m.StyleSheet; };
    RN = ok(ex) ? ex : findExports(function (m) {
      return has(m, "View") && has(m, "Text") && has(m, "Image") && has(m, "StyleSheet");
    });
    try {
      var A = RN && RN.Animated;
      if (A && A.View && A.Value && A.timing && A.sequence) {
        EASE = RN.Easing && RN.Easing.bezier ? RN.Easing.bezier(0.2, 0.8, 0.2, 1) : undefined;
        heart = new A.Value(1); coverIn = new A.Value(1);
      }
    } catch (e) { heart = null; }
    log("react-native " + (RN ? "ready FocusLayerPS=" + typeof RN.FocusLayerPS + " motion=" + motion() : "NOT FOUND"));
    return RN;
  }
  function motion() { return !!heart; } // without it everything is shown in its place at once

  var WHITE = "#f8f9ff", DIM = "#b5bbc8", INK = "#15131c", GREEN = "#1ed760", AMBER = "#ffc46b", FAINT = "#ffffff1f", TILE = "#ffffff14";
  // The song on a sleeve in its cover's colours, and beside it a list that changes with the page.
  var WIDE = 1240, HEIGHT = 760, EDGE = 10, SLEEVE = 460, INSIDE = 412, COVER = 300;
  var HEAD = 84, ROW_H = 76, VIEW_H = HEIGHT - HEAD, FIT = Math.floor(VIEW_H / ROW_H);
  var NOTE_W = 800, NOTE_H = 320;
  var ROW = { flexDirection: "row", alignItems: "center" };
  var FILL = { position: "absolute", left: 0, right: 0, top: 0, bottom: 0 };
  var refs = {};
  var focused = null;
  var wanted = null; // takes the focus as soon as it is there

  function mix() {
    var out = {};
    for (var i = 0; i < arguments.length; i++) {
      for (var k in arguments[i]) out[k] = arguments[i][k];
    }
    return out;
  }

  // RNPS throws on any fontSize outside FontSizePS, so snap to the nearest one.
  var FONT_ORDER = ["Size4XSmall", "Size3XSmall", "Size2XSmall", "SizeXSmall", "SizeSmall", "SizeNormal", "SizeMedium", "SizeLarge"];
  var fontCache = {};
  function font(px) {
    if (fontCache[px] !== undefined) return fontCache[px];
    var sizes = RN.FontSizePS || {};
    var best, gap = Infinity, seen = [];
    for (var i = 0; i < FONT_ORDER.length; i++) {
      var v = sizes[FONT_ORDER[i]];
      if (v === undefined) continue;
      seen.push(FONT_ORDER[i] + "=" + v);
      if (typeof v === "number" && Math.abs(v - px) < gap) { gap = Math.abs(v - px); best = v; }
    }
    if (best === undefined) best = sizes[px < 25 ? "Size2XSmall" : px < 29 ? "SizeXSmall" : "SizeNormal"];
    log("font " + px + " -> " + best + " (" + seen.join(" ") + ")");
    return (fontCache[px] = best);
  }

  function V(style) {
    var kids = Array.prototype.slice.call(arguments, 1);
    return h.apply(null, [RN.View, { style: style }].concat(kids));
  }
  // A View whose style holds Animated values.
  function A(style) {
    var kids = Array.prototype.slice.call(arguments, 1);
    return h.apply(null, [RN.Animated.View, { style: style }].concat(kids));
  }
  // Sony's font has no letters of the Indian scripts: "Amsham - <boxes>" is shown as "Amsham".
  // ponytail: a name in such letters alone keeps its boxes; drawing it would take our own font.
  function seen(text) {
    var left = String(text).replace(/[\u0900-\u0dff\u200c\u200d]+/g, "");
    if (left === String(text)) return text;
    left = left.replace(/\(\s*\)|\[\s*\]/g, "").replace(/\s+/g, " ").replace(/^[\s\-|:,.\/&]+|[\s\-|:,\/&]+$/g, "");
    return /[^\s!-\/:-@\[-`{-~\d]/.test(left) ? left : text;
  }
  function T(text, size, style, lines) {
    return h(RN.Text, { style: mix({ color: WHITE, fontSize: font(size) }, style), numberOfLines: lines || 1 }, seen(text));
  }
  function P(name, size, color, style) { // the icons are white: `color` dyes them
    return h(RN.Image, { source: { uri: ASSETS + name + ".png" }, style: mix({ width: size, height: size }, color ? { tintColor: color } : null, style) });
  }
  function picture(uri, style) { return h(RN.Image, { source: { uri: uri || ASSETS + "no-cover.png" }, style: style }); }

  // Key handlers return false to consume the press (Sony's own convention).
  function consume(fn) {
    return function (e) {
      try { fn(e); } catch (err) { log("key: " + err); }
      return false;
    };
  }
  function isRepeat(e) { return !!e && (e.keyEventType === "Repeat" || e.repeat === true); }

  // Every focusable thing. The PS5 draws its own focus ring around it.
  function tap(id, label, style, extra) {
    var kids = Array.prototype.slice.call(arguments, 4), mine = null;
    return h.apply(null, [RN.View, mix({
      key: id,
      name: "spot5-" + id,
      testID: "spot5-" + id,
      ref: function (node) { // the page that goes has a row of the same name: it must not take the new one's place
        if (node) refs[id] = mine = node;
        else { if (refs[id] === mine) refs[id] = null; mine = null; }
      },
      focusable: true,
      accessibilityLabel: label,
      onFocus: function () { focused = id; emit(); },
      onPress: function () { press(id); },
      style: mix({ borderRadius: 10 }, style)
    }, extra)].concat(kids));
  }

  // Where the D-pad goes from here when Sony's own pick would be wrong: { up: id, ... }, null for nowhere.
  function toward(ways, more) {
    var focus = {};
    for (var way in ways) {
      if (ways[way]) focus[way + "Candidate"] = "spot5-" + ways[way];
      else focus["canMove" + way.charAt(0).toUpperCase() + way.slice(1)] = false;
    }
    return mix({ focusCustomSettings: focus }, more);
  }
  // Left and Right change the value, so up and down are the way out.
  function slideKeys(by, ways) {
    return toward(mix({ left: null, right: null }, ways), {
      onLeftKeyDown: consume(function () { by(-1); }),
      onRightKeyDown: consume(function () { by(1); })
    });
  }

  function time(ms) {
    var s = Math.floor(ms / 1000), m = Math.floor(s / 60), hours = Math.floor(m / 60);
    s %= 60;
    if (hours) m = hours + ":" + (m % 60 < 10 ? "0" : "") + (m % 60);
    return m + ":" + (s < 10 ? "0" : "") + s;
  }
  function light() { return look.light || "#f2b6c6"; }
  // A level with a knob while it has the focus.
  function bar(width, part, color, on) {
    var at = Math.round(width * part), size = on ? 20 : 0;
    return V({ width: width, height: 20, justifyContent: "center" },
      V({ width: width, height: 6, borderRadius: 3, backgroundColor: "#ffffff3d", overflow: "hidden" }, V({ width: at, height: 6, backgroundColor: color })),
      on ? V({ position: "absolute", top: 0, left: Math.max(0, Math.min(width - size, at - size / 2)), width: size, height: size, borderRadius: size / 2, backgroundColor: WHITE }) : null);
  }
  // Round; white while it has the focus. look: { icon, color, back, size, glyph, inner }.
  function button(id, label, size, icon, style, ways) {
    var on = focused === id;
    var glyph = P(icon.name, icon.size || 34, on ? INK : icon.color || WHITE);
    return tap(id, label, mix({ width: size, height: size, borderRadius: size / 2, alignItems: "center", justifyContent: "center", backgroundColor: on ? WHITE : icon.back || "#0c0a1266" }, style),
      toward(ways), icon.pop && motion() ? A({ transform: [{ scale: heart }] }, glyph) : glyph,
      icon.dot ? V({ position: "absolute", bottom: 7, width: 6, height: 6, borderRadius: 3, backgroundColor: on ? INK : light() }) : null);
  }

  // ---- The sleeve ----
  // Where Right leads from the sleeve: the row last used.
  function intoList() { return count() ? "row" + Math.min(spots[page.name].row, count() - 1) : null; }
  function railIds() { return online() ? ["like", "add", "radio", "settings"] : ["settings"]; }

  function hint() {
    switch (focused) {
      case "like": return look.liked ? "Remove from Liked Songs" : "Add to Liked Songs";
      case "add": return "Add to playlist";
      case "radio": return "Song radio";
      case "settings": return "Settings";
      case "shuffle": return model.shuffle ? "Shuffle is on" : "Shuffle is off";
      case "repeat": return model.repeat ? "Repeat is on" : "Repeat is off";
    }
    return "";
  }
  function Progress() {
    useModel(function () { return [Math.floor(position() / 1000), model.duration, model.paused, light(), focused === "progress", railIds().length].join(); });
    var at = position(), long = model.duration, on = focused === "progress";
    return tap("progress", "Position " + time(at) + " of " + time(long), { height: 62, marginTop: 20, marginHorizontal: -8, paddingHorizontal: 8, justifyContent: "center", backgroundColor: on ? FAINT : "#00000000" },
      slideKeys(seek, { up: "settings", down: "play" }),
      bar(INSIDE, long ? at / long : 0, model.paused ? DIM : light(), on),
      V(mix(ROW, { justifyContent: "space-between", marginTop: 2 }), T(time(at), 21, { color: DIM }), T(time(long), 21, { color: DIM })));
  }

  var art = { now: "", before: "" }; // covers: the new one fades in over the old
  function coverOf() { return model.cover || model.small; }
  function covers() {
    var now = coverOf(), style = { position: "absolute", left: 0, top: 0, width: COVER, height: COVER, borderRadius: 12 };
    if (now !== art.now) {
      art = { now: now, before: art.now };
      if (motion()) {
        coverIn.setValue(0);
        RN.Animated.timing(coverIn, { toValue: 1, duration: 260, useNativeDriver: true }).start();
        setTimeout(function () { if (art.now === now) art.before = ""; emit(); }, 300); // else it shines through while a drop-down dims the menu
      }
    }
    var top = h(RN.Image, { key: "now-" + now, source: { uri: now || ASSETS + "no-cover.png" }, style: style });
    return V({ width: COVER, height: COVER }, picture(motion() ? art.before || now : now, style), motion() ? A(mix(style, { opacity: coverIn }), top) : top,
      failed() ? V({ position: "absolute", left: 0, right: 0, bottom: 0, padding: 14, borderRadius: 12, backgroundColor: "#15131ce6" }, T(failed(), 21, { color: AMBER }, 8)) : null);
  }

  function stageSig() {
    var said = noteNow();
    return JSON.stringify([model.title, model.artist, model.album, coverOf(), art.before, model.small, model.paused, failed(), model.volume, model.shuffle, model.repeat,
      model.playing, look, focused, page.name, page.state, intoList(), railIds().length, said && said.text]);
  }
  function Stage() {
    useModel(stageSig);
    var into = intoList(), rail = railIds(), said = noteNow(), name = hint();
    var icons = {
      like: { name: look.liked ? "heart-on" : "heart", color: look.liked ? GREEN : WHITE, pop: true },
      add: { name: "add" }, radio: { name: "radio" }, settings: { name: "settings" }
    };
    var labels = { like: look.liked ? "Remove from Liked Songs" : "Add to Liked Songs", add: "Add to playlist", radio: "Song radio", settings: "Settings" };
    var side = rail.map(function (id, i) {
      var icon = icons[id];
      if (page.name === id) { icon.back = light(); icon.color = INK; }
      return button(id, labels[id], 64, icon, null, { left: null, right: into, up: i ? rail[i - 1] : null, down: rail[i + 1] || "progress" });
    });
    var chip = model.playing === null ? null : V({ marginLeft: 12, paddingHorizontal: 10, paddingVertical: 1, borderRadius: 7, backgroundColor: FAINT }, T(QUALITIES[model.playing], 21, { color: WHITE }));
    var on = function (id) { return { name: id, color: model[id] ? light() : DIM, size: 30, back: "#00000000", dot: model[id] }; };
    var last = model.repeat === null ? "next" : "repeat";
    var ways = function (id) { return id === last ? { up: "progress", down: "volume", right: into } : { up: "progress", down: "volume" }; };
    var loud = focused === "volume";
    return V({ position: "absolute", left: EDGE, top: EDGE, width: SLEEVE, height: HEIGHT - 2 * EDGE, borderRadius: 14, overflow: "hidden", backgroundColor: look.raw || "#4a2a4f" },
      // The smallest cover, drawn large and a few times beside itself: nothing but soft colour is left.
      model.small ? V(FILL, [[0, 0], [-90, -110], [90, 110], [-90, 110], [90, -110]].map(function (off, i) {
        return h(RN.Image, { key: i + model.small, source: { uri: model.small }, resizeMode: "stretch", style: { position: "absolute", left: off[0] - 100, top: off[1] - 120, width: SLEEVE + 200, height: HEIGHT + 220, opacity: 1 / (i + 1) } });
      })) : null,
      h(RN.Image, { key: "scrim", source: { uri: ASSETS + "scrim.png" }, resizeMode: "stretch", style: mix(FILL, { width: SLEEVE, height: HEIGHT - 2 * EDGE }) }),
      V({ padding: 24 },
        V({ flexDirection: "row", justifyContent: "space-between", height: COVER }, covers(), V({ width: 64, justifyContent: rail.length > 1 ? "space-between" : "flex-end" }, side)),
        T(model.title, 32, { marginTop: 18, fontWeight: "bold" }),
        T(model.artist, 24, { marginTop: 4, color: "#e4e6f0" }),
        V(mix(ROW, { height: 34, marginTop: 6 }),
          T(said ? said.text : name || model.album, 21, { flex: 1, color: said ? (said.bad ? AMBER : WHITE) : name ? WHITE : DIM }), chip),
        h(Progress, {}),
        V(mix(ROW, { height: 92, marginTop: 12, justifyContent: "space-between" }),
          model.shuffle === null ? null : button("shuffle", "Shuffle " + (model.shuffle ? "on" : "off"), 60, on("shuffle"), null, ways("shuffle")),
          button("previous", "Previous", 66, { name: "previous", back: "#00000000" }, null, ways("previous")),
          button("play", model.paused ? "Play" : "Pause", 84, { name: model.paused ? "play" : "pause", size: 42, back: "#ffffff2e" }, null, ways("play")),
          button("next", "Next", 66, { name: "next", back: "#00000000" }, null, ways("next")),
          model.repeat === null ? null : button("repeat", "Repeat " + (model.repeat ? "on" : "off"), 60, on("repeat"), null, ways("repeat"))),
        tap("volume", model.volume ? "Volume " + model.volume : "Muted", mix(ROW, { height: 56, marginTop: 20, marginHorizontal: -8, paddingHorizontal: 8, backgroundColor: loud ? FAINT : "#00000000" }), slideKeys(turn, { up: "play", down: null }),
          P(model.volume ? "volume" : "muted", 30, null, { marginRight: 16 }), bar(INSIDE - 92, model.volume / 10, WHITE, loud), T(String(model.volume), 24, { width: 34, marginLeft: 12, textAlign: "right" }))));
  }

  // ---- The list beside it ----
  // A row: { title, sub, image or icon, time, mark (true, false), value, faint, press }. null: on its way.
  function songItem(row, press) {
    return { title: str(row[1]) || "\u2026", sub: str(row[2]), image: str(row[4]), time: num(row[3], 1e9), press: press };
  }
  var SLEEP_NAMES = { "0": "Off", "15": "15 minutes", "30": "30 minutes", "45": "45 minutes", "60": "1 hour", "-1": "End of this song" };
  function sleepText() { return model.sleep > 0 ? time(model.sleepLeft * 1000) + " to go" : model.sleep ? "Stops when this song ends" : "Stops the music after a while"; }
  function settingRows() {
    var rows = [];
    if (model.quality !== null && model.maxQuality !== null) rows.push({ id: "quality", icon: "bars", title: "Audio quality",
      sub: model.playing === null ? "For the songs to come" : "You hear " + QUALITIES[model.playing] + " now", value: QUALITIES[model.quality], press: function () { openPicker("quality"); } });
    if (model.sleep !== null) rows.push({ id: "sleep", icon: "moon", title: "Sleep timer", sub: sleepText(), value: SLEEP_NAMES[model.sleep], press: function () { openPicker("sleep"); } });
    var sure = Date.now() - stopAsked < 5000;
    rows.push({ id: "stop", icon: "power", title: "Stop Spot5", sub: sure ? "Press again to stop the music" : "Ends the music, also behind a game", warn: sure, press: function () {
      if (Date.now() - stopAsked < 5000) return press("stop");
      stopAsked = Date.now();
    } });
    return rows;
  }
  function count() {
    var list = lists[page.name];
    switch (page.name) {
      case "settings": return settingRows().length;
      case "add": return page.state === "error" ? 1 : page.places.length;
      case "radio": return page.state === "error" ? 1 : page.state === "ready" && list && list.total ? list.total + 1 : 0;
    }
    if (online() && list && list.total !== null) return list.total || 1;
    return model.queue ? model.queue.songs.length : 0;
  }
  function itemAt(i) {
    var list = lists[page.name], row;
    if (page.state === "error") return { icon: "repeat", title: "Try again", sub: page.error, warn: true, press: function () { fetchPage(page.name, page.song, page.title); } };
    if (page.name === "settings") return settingRows()[i];
    if (page.name === "add") {
      var to = page.places[i];
      return { title: to.name, image: to.image, icon: to.uri === LIKED ? "heart-on" : "", mark: to.holds, faint: !!saving[page.song + to.uri], press: function () { pick(to); } };
    }
    if (page.name === "radio") {
      if (!i) return { title: "Start radio", sub: list.total + " songs like this one", icon: "play", strong: true, press: function () { playRadio(0); } };
      row = list.rows[i - 1];
      return row ? songItem(row, function () { playRadio(i - 1); }) : null;
    }
    if (online() && list && list.total === 0) return { title: "Song radio", sub: "Nothing comes after this song. Go on with a radio?", icon: "radio", press: function () { toggle("radio"); } };
    row = online() && list && list.rows[i];
    if (row) return songItem(row, function () { jumpTo(row, i); });
    var songs = model.queue && model.queue.songs, song = songs && songs[i];
    if (!song || (list && list.total !== null && online())) return null;
    return { title: song.title || "\u2026", sub: song.artist, image: "", press: function () { jump(songs, i); } };
  }

  function rowsUp(y) { return Math.max(0, Math.ceil(y / ROW_H) * ROW_H); } // the top row is never cut
  function furthest() { return rowsUp(count() * ROW_H + 8 - VIEW_H); }
  // Moves the list so that row i and the ones beside it can be seen: one, or four while the button is
  // held, because the list then runs a little behind.
  function show(i, runs) {
    var spot = spots[page.name], beside = runs ? 4 : 1;
    spot.row = i;
    var y = Math.min(Math.max(spot.y, rowsUp((i + 1 + beside) * ROW_H + 8 - VIEW_H)), Math.max(0, i - beside) * ROW_H);
    y = Math.max(0, Math.min(furthest(), y));
    if (y === spot.y) return;
    spot.y = y;
    place(true, runs);
  }
  function GLIDE(t) { return 1 - Math.pow(1 - t, 1.5); }
  function place(slide, runs) {
    if (!motion()) return;
    var y = spots[page.name].y, scroll = moving().scroll;
    // Held: longer than until the next step (50 ms) and at nearly one speed. The list never stands still
    // between two steps, and runs out softly after the last.
    if (slide) RN.Animated.timing(scroll, { toValue: -y, duration: runs ? 150 : 180, easing: runs ? GLIDE : EASE, useNativeDriver: true }).start();
    else { scroll.stopAnimation && scroll.stopAnimation(); scroll.setValue(-y); }
  }
  // Each page has its own movement and its own views: it takes the last one's place in one go, with no
  // empty picture between them, and comes in from there.
  function moving(from) {
    if (motion() && !page.scroll) {
      page.scroll = new RN.Animated.Value(-spots[page.name].y);
      page.enter = new RN.Animated.Value(from === undefined ? 1 : from); // 0 to 1 it comes, 1 to 2 it goes
      page.run = ++runs;
    }
    return page;
  }
  function inside() { // the row and the scroll stay within the list
    var spot = spots[page.name], over = spot.y > furthest();
    spot.row = Math.max(0, Math.min(spot.row, count() - 1));
    if (over) spot.y = furthest();
    return over;
  }
  // After the list changed: the row that was used is still there, or the last one.
  function keepRow() {
    var spot = spots[page.name], n = count(), on = /^row/.test(focused || "");
    if (inside()) place(false);
    if (on && focused !== "row" + spot.row) wanted = n ? "row" + spot.row : home();
  }
  var held = 0; // steps since Up or Down went down: a long list goes faster and faster
  function step(way) {
    return consume(function (e) {
      held = isRepeat(e) ? held + 1 : 0;
      var i = Math.max(0, Math.min(count() - 1, spots[page.name].row + way * (held > 60 ? 2 : 1)));
      if (i === spots[page.name].row) return;
      show(i, held > 0);
      wanted = "row" + i;
      if (refs[wanted]) { var id = wanted; wanted = null; focusItem(id); }
      load(page.name);
      emit();
    });
  }

  function rowKeys(id, i) {
    return toward({ left: page.name === "next" ? "play" : page.name, right: null }, {
      onFocus: function () { focused = id; if (spots[page.name].row !== i) show(i); load(page.name); emit(); },
      onUpKeyDown: step(-1),
      onDownKeyDown: step(1)
    });
  }
  // A row is drawn again only when something in it changed: a held button moves dozens a second.
  function rowView(i) {
    var item = i < count() ? itemAt(i) : null, sig = JSON.stringify([item, i < count(), focused === "row" + i, item && item.strong && light()]);
    var was = page.drawn && page.drawn[i];
    if (was && was.sig === sig) return was.row;
    if (!page.drawn || i % 200 === 0) page.drawn = {};
    return (page.drawn[i] = { sig: sig, row: drawRow(i, item) }).row;
  }
  function rowBox(i) { return mix(ROW, { position: "absolute", left: 12, top: 4 + i * ROW_H, width: 708, height: ROW_H - 6, paddingHorizontal: 10, borderRadius: 12 }); }
  function blank() { // in the place of a picture and two lines that are on their way
    return [V({ width: 52, height: 52, borderRadius: 6, backgroundColor: TILE }),
      V({ marginLeft: 16 }, V({ width: 260, height: 16, borderRadius: 5, backgroundColor: TILE }), V({ width: 160, height: 13, marginTop: 10, borderRadius: 5, backgroundColor: TILE }))];
  }
  function blankRow(i) {
    if (motion() && !page.veil) page.veil = new RN.Animated.Value(1);
    return h.apply(null, [motion() ? RN.Animated.View : RN.View, { key: "blank" + i, style: motion() ? mix(rowBox(i), { opacity: page.veil }) : rowBox(i) }].concat(blank()));
  }
  function drawRow(i, item) {
    var id = "row" + i, on = focused === id, its = page;
    var box = rowBox(i);
    if (!item) return tap.apply(null, [id, "Loading", mix(box, { backgroundColor: on ? FAINT : "#00000000" }), mix(rowKeys(id, i), { onPress: null })].concat(blank()));
    var side = item.time ? T(time(item.time), 21, { marginLeft: 16, color: DIM })
      : item.value ? V(mix(ROW, { marginLeft: 16 }), T(item.value, 24, { color: on ? WHITE : DIM }), P("chevron", 28, on ? WHITE : DIM, { marginLeft: 6 }))
      : item.mark === undefined ? null
      : V({ marginLeft: 16, width: 36, height: 36, borderRadius: 18, alignItems: "center", justifyContent: "center", backgroundColor: item.mark ? GREEN : "#ffffff2b" }, item.mark ? P("check", 24, INK) : null);
    var tile = item.icon
      ? V({ width: 52, height: 52, borderRadius: item.strong ? 26 : 10, alignItems: "center", justifyContent: "center", backgroundColor: item.strong ? light() : item.icon === "heart-on" ? "#5f4bd8" : TILE }, P(item.icon, 30, item.strong ? INK : WHITE))
      : picture(item.image, { width: 52, height: 52, borderRadius: 6 });
    return tap(id, item.title + (item.value ? ", " + item.value : item.mark ? ", added" : "") + (item.sub ? ", " + item.sub : ""), mix(box, { backgroundColor: on ? FAINT : "#00000000", opacity: item.faint ? 0.55 : 1 }),
      mix(rowKeys(id, i), { onPress: function () { if (page !== its) return; var now = i < count() && itemAt(i); if (now) now.press(); emit(); } }),
      tile, V({ flex: 1, marginLeft: 16 }, T(item.title, 24), item.sub ? T(item.sub, 21, { marginTop: 1, color: item.warn ? AMBER : DIM }) : null), side);
  }

  function header() {
    var title = "Up next", sub = model.queue && model.queue.from, n = lists[page.name] && lists[page.name].total, at = spots[page.name].row;
    if (page.name === "radio") { title = "Song radio"; sub = "From " + page.title; at--; }
    else if (page.name === "add") { title = "Add to playlist"; sub = page.title; n = 0; }
    else if (page.name === "settings") { title = "Settings"; sub = ""; n = 0; }
    var where = !n ? "" : /^row/.test(focused || "") && at >= 0 ? (at + 1) + " of " + n : n + (n === 1 ? " song" : " songs");
    return V(mix(ROW, { height: HEAD, paddingLeft: 22, paddingRight: 32, paddingTop: 8 }),
      V({ flex: 1 }, T(title, 30, { fontWeight: "bold" }), sub ? T(sub, 21, { color: DIM }) : null),
      where ? T(where, 21, { marginLeft: 20, color: DIM }) : null);
  }
  function paneSig() {
    return JSON.stringify([page.name, page.state, version, !!page.under, spots[page.name], /^row/.test(focused || "") ? focused : "", online(), model.queue, light(), nav.picker, nav.open, Date.now() < page.blanks,
      page.name === "settings" && [model.quality, model.maxQuality, model.playing, model.sleep, model.sleepLeft, Date.now() - stopAsked < 5000]]);
  }
  function Pane() {
    useModel(paneSig);
    React.useEffect(function () {
      if (page.enter && !page.entered) {
        page.entered = true;
        RN.Animated.timing(page.enter, { toValue: 1, delay: page.under ? 60 : 0, duration: 140, easing: EASE, useNativeDriver: true }).start();
        if (page.under) {
          var mine = page;
          RN.Animated.timing(mine.under.enter, { toValue: 2, delay: 80, duration: 80, useNativeDriver: true }).start();
          setTimeout(function () { mine.under = null; emit(); }, 190);
        }
      }
      // After every change: a row that had to be drawn first.
      if (wanted && refs[wanted]) { var id = wanted; wanted = null; focusItem(id); }
      else if (/^row/.test(focused || "") && !refs[focused]) focusItem(count() ? "row" + spots[page.name].row : page.name === "next" ? "play" : page.name); // its row went
    });
    var spot = spots[page.name], n = count(), rows = [], i;
    var waits = !n && (page.state === "loading" || (page.name !== "add" && page.name !== "settings" && online()));
    if (waits) page.blanks = Infinity;
    else if (page.blanks === Infinity) { // the grey rows go as the words of the new ones come
      page.blanks = Date.now() + 180;
      setTimeout(emit, 200);
      if (motion()) RN.Animated.timing(page.veil, { toValue: 0, delay: 40, duration: 80, useNativeDriver: true }).start();
    }
    if (Date.now() < page.blanks) for (i = 0; i < FIT; i++) rows.push(blankRow(i));
    if (!waits) for (i = Math.max(0, Math.floor(spot.y / ROW_H) - 10); i < Math.min(n, Math.ceil((spot.y + VIEW_H) / ROW_H) + 10); i++) rows.push(rowView(i));
    if (!n && !waits) rows.push(T(page.name === "add" ? "You have no playlists yet" : "No more songs queued", 24, { marginLeft: 24, marginTop: 20, color: DIM }));
    var long = n * ROW_H + 8 > VIEW_H, thumb = long ? Math.max(40, Math.round((VIEW_H - 24) * VIEW_H / (n * ROW_H))) : 0;
    var inner = { height: Math.max(VIEW_H, n * ROW_H + 8) };
    var body = V({ flex: 1, overflow: "hidden", borderRadius: 1 }, // without a radius the PS5 does not clip
      motion() ? A(mix(inner, { transform: [{ translateY: moving().scroll }] }), rows) : V(mix(inner, { marginTop: -spot.y }), rows),
      page.name === "settings" ? evening(744, { position: "absolute", left: 0, bottom: EDGE }, model.sleep > 0 ? [time(model.sleepLeft * 1000), "until the music stops"] : null) : null,
      long ? V({ position: "absolute", right: 7, top: 8 + Math.round((VIEW_H - 24 - thumb) * spot.y / furthest()), width: 4, height: thumb, borderRadius: 2, backgroundColor: "#ffffff4d" }) : null);
    var style = { position: "absolute", left: EDGE + SLEEVE + 6, top: 0, width: WIDE - EDGE - SLEEVE - 6, height: HEIGHT };
    if (!motion()) return V(style, header(), body);
    var fade = page.enter.interpolate({ inputRange: [0, 1, 2], outputRange: [0, 1, 0] }), rise = page.enter.interpolate({ inputRange: [0, 1, 2], outputRange: [12, 0, 0] });
    page.view = h(RN.Animated.View, { key: "page" + page.run, style: mix(FILL, { opacity: fade, transform: [{ translateY: rise }] }) }, header(), body);
    return V(style, page.under ? page.under.view : null, page.view);
  }
  // The evening picture: under the settings, and where nothing plays.
  function evening(width, style, says) {
    return V(mix({ width: width, height: 300, borderRadius: 14, overflow: "hidden" }, style),
      h(RN.Image, { source: { uri: ASSETS + "dusk.png" }, resizeMode: "cover", style: { width: width, height: 300 } }),
      says ? V({ position: "absolute", left: 32, bottom: 28 }, T(says[0], 42, { fontWeight: "bold" }), T(says[1], 24, { color: "#e4e6f0" })) : null);
  }

  // ---- Sony's own list for a choice, over the row, with a check mark on what is set (as Dcord's) ----
  var nav = { picker: "", open: false, run: 0 }, shutTimer = 0;
  function choices(id) { return id === "quality" ? QUALITIES.slice(0, model.maxQuality + 1) : SLEEP.map(function (v) { return SLEEP_NAMES[v]; }); }
  function chosenAt(id) { return id === "quality" ? model.quality : SLEEP.indexOf(model.sleep); }
  function choose(id, at) {
    if (at === chosenAt(id)) return;
    var v = id === "quality" ? at : SLEEP[at];
    change(id === "quality" ? { quality: v } : { sleep: v, sleepLeft: v > 0 ? v * 60 : 0 });
    send(id + " " + v);
  }
  function anchor(id) {
    var at = settingRows().map(function (r) { return r.id; }).indexOf(id), ref = refs["row" + at];
    return ref && RN.findNodeHandle ? RN.findNodeHandle(ref) : null;
  }
  function openPicker(id) {
    if (nav.picker) return; // the last one is still closing
    if (RN.PopupMenuPS && RN.MenuListItemPS && RN.MenuListItemPS.Selectable && anchor(id)) nav = { picker: id, open: true, run: nav.run + 1 };
    else choose(id, (chosenAt(id) + 1) % choices(id).length);
  }
  // It stays mounted until onClose, because the choice may be told after the wish to close; the
  // timer is for an onClose that never comes.
  function shutPicker() {
    if (!nav.open) return;
    var run = nav.run;
    nav.open = false;
    emit();
    clearTimeout(shutTimer);
    shutTimer = setTimeout(function () { if (nav.run === run) closePicker(); }, 1000);
  }
  function closePicker() {
    clearTimeout(shutTimer);
    nav.picker = "";
    nav.open = false;
    emit();
  }
  function Picker() {
    useModel(function () { return [nav.picker, nav.open, nav.run, model.quality, model.maxQuality, model.sleep].join(); });
    var id = nav.picker, run = nav.run;
    if (!id) return null;
    var mine = function (f) { return function (e) { if (nav.run === run) f(e); }; }; // not an earlier list's late events
    var target = anchor(id);
    if (!target) { setTimeout(mine(closePicker), 0); return null; }
    return h(RN.PopupMenuPS, {
      key: "picker-" + run,
      testID: "spot5-picker",
      open: nav.open,
      animationType: "dropdown",
      menuStyle: { menuPosition: "center", verticalAlign: "center", horizontalAlign: "right", collision: "fit", verticalOffset: 0 },
      style: { minWidth: 280, maxWidth: 560 },
      targetComponent: target,
      initialFocusItem: { sectionIndex: 0, itemIndex: Math.max(0, chosenAt(id)) },
      soundEffectsEnabled: true,
      contextItems: choices(id).map(function (name, i) {
        return h(RN.MenuListItemPS.Selectable, { key: i, value: i, label: name, checked: i === chosenAt(id) });
      }),
      onItemSelect: mine(function (e) {
        var at = e && e.nativeEvent ? e.nativeEvent.position : -1;
        if (at >= 0 && at < choices(id).length) choose(id, at);
        shutPicker();
      }),
      onRequestClose: mine(shutPicker),
      onClose: mine(closePicker)
    });
  }

  // ---- Where nothing plays ----
  var SAYS = {
    off: ["Spot5 is closed", "Open Spot5 to play music."],
    out: ["Signed out", "Open Spot5 to sign in."],
    idle: ["Nothing playing", "Pick a song in Spot5."]
  };
  function messageView(view) {
    var says = view === "idle" && failed() ? [SAYS.idle[0], failed()] : SAYS[view];
    return [tap("note", says.join(". "), { position: "absolute", left: EDGE, top: EDGE, borderRadius: 14 }, null,
      evening(NOTE_W - 2 * EDGE),
      V({ position: "absolute", left: 36, right: 36, top: 36 }, P("dock", 64), T(says[0], 32, { marginTop: 24, fontWeight: "bold" }), T(says[1], 24, { marginTop: 8, color: "#e4e6f0" }, failed() && 4)))
    ].concat(view === "off" ? [] : tap("stop", "Stop Spot5", { position: "absolute", left: EDGE, right: EDGE, top: NOTE_H + 2, height: 56, alignItems: "center", justifyContent: "center", backgroundColor: focused === "stop" ? FAINT : "#00000000" }, null, T("Stop Spot5", 24, { color: DIM })));
  }

  function menuSize() {
    if (ui.broken) return {};
    var view = kind();
    return view === "track" ? { menuWidth: WIDE, menuHeight: HEIGHT } : { menuWidth: NOTE_W, menuHeight: NOTE_H + (view === "off" ? 0 : 68) };
  }

  // Focus the wanted item, or the first mounted one if it no longer exists.
  // Never leave the D-pad without a target.
  function focusItem(id) {
    if (!refs[id]) {
      for (var k in refs) {
        if (refs[k]) { id = k; break; }
      }
    }
    // Runs from timers, outside React's error boundaries.
    try { if (refs[id]) refs[id].focus(); } catch (e) { log("focus " + id + ": " + e); }
  }
  function home() { return kind() === "track" ? "play" : "note"; }

  // Circle: first out of the page, then out of the menu (true lets Sony's popup close itself).
  function back(e) {
    if (isRepeat(e)) return false;
    if (nav.picker) { shutPicker(); return false; }
    if (kind() !== "track" || page.name === "next") return true;
    wanted = page.name;
    openPage("next");
    var id = wanted;
    wanted = null;
    focused = id; // known at once, for the words that follow the focus
    focusItem(id);
    emit();
    return false;
  }

  function Spot5Card() {
    if (!ui.open) { // opened: always on the same page, from its top
      spots = {};
      page.view = null;
      openPage("next");
    }
    useModel(function () { return [kind(), focused === "stop", kind() === "idle" && failed()].join(); });
    var view = kind();
    React.useEffect(function () {
      ui.open = true;
      pull();
      var t = setInterval(pull, 1000);
      return function () {
        ui.open = false;
        clearInterval(t);
        look.track = ""; // a phone may change the heart before the next time
        if (lists.next) lists.next.stale = true;
      };
    }, []);
    // When the card changes its rows. The second attempt covers the popup's open animation and
    // only acts if nothing took focus.
    React.useEffect(function () {
      focused = null;
      var a = setTimeout(function () { focusItem(home()); }, 0);
      var b = setTimeout(function () { if (focused === null) focusItem(home()); }, 260);
      return function () { clearTimeout(a); clearTimeout(b); };
    }, [view]);

    var Layer = RN.FocusLayerPS || RN.View;
    var size = menuSize();
    return h(Layer, {
      // No background or border: Sony's popup already draws the rounded panel.
      style: { width: size.menuWidth, height: size.menuHeight },
      focusInBehavior: { type: "lastFocusedItem", initialFocusItem: "spot5-" + home() }
    }, h.apply(null, [RN.View, { key: view, style: { flex: 1 }, onBackKeyDown: back }].concat(view === "track" ? [h(Stage, { key: "stage" }), h(Pane, { key: "pane" })] : messageView(view))),
      view === "track" ? h(Picker, { key: "picker" }) : null);
  }

  // Native list used only if the custom view cannot render on this firmware.
  function ListFallback() {
    useModel(dockSig);
    var FC = findFunctionControl();
    if (!FC) return RN ? h(RN.View, { focusable: true, accessibilityLabel: "Spot5", style: { padding: 40 } }, T("Spot5 could not load", 24)) : null;
    var entry = function (id, label) {
      return { id: id, label: label, leftImageUri: { uri: ASSETS + "app.png" }, onPress: function () { press(id); } };
    };
    var view = kind(), items = view === "track"
      ? [entry("play", model.paused ? "Play" : "Pause"), entry("next", "Next"), entry("previous", "Previous")]
      : [entry("note", SAYS[view][1])];
    return h(FC, { title: "Spot5", listItems: view === "off" ? items : items.concat(entry("stop", "Stop Spot5")) });
  }

  function markBroken(why) {
    if (ui.broken) return;
    ui.broken = true;
    log("custom view failed, using list: " + why);
    setTimeout(emit, 0);
  }

  function Guard(props) {
    React.Component.call(this, props);
    this.state = { failed: false };
  }
  Guard.prototype = Object.create(React.Component.prototype);
  Guard.prototype.constructor = Guard;
  Guard.getDerivedStateFromError = function () { return { failed: true }; };
  Guard.prototype.componentDidCatch = function (err) { markBroken(err); };
  Guard.prototype.render = function () {
    return this.state.failed ? h(ListFallback, {}) : this.props.children;
  };

  function getMenu() {
    if (!rn()) markBroken("react-native not found");
    log("getMenu view=" + kind() + " broken=" + ui.broken);
    return ui.broken ? h(ListFallback, {}) : h(Guard, {}, h(Spot5Card, {}));
  }

  function dockSig() { return [kind(), model.paused, ui.broken].join(); }

  function Spot5Control() {
    var tick = React.useState(0);
    useModel(dockSig);
    var ready = !!ControlButton;
    React.useEffect(function () {
      pull();
      var t = setInterval(function () { if (!ui.open) pull(); }, 2000); // the open card asks itself
      return function () { clearInterval(t); };
    }, []);
    React.useEffect(function () {
      if (ControlButton) {
        // A sibling dock button was sniffed between our render and this effect.
        if (!ready) tick[1](function (n) { return n + 1; });
        return;
      }
      var cb = function () { tick[1](function (n) { return n + 1; }); };
      waitingButtons.push(cb);
      return function () {
        var idx = waitingButtons.indexOf(cb);
        if (idx >= 0) waitingButtons.splice(idx, 1);
      };
    }, []);

    if (!ControlButton || (!rn() && !findFunctionControl())) return null;

    var view = kind();
    return h(ControlButton, mix({
      label: "Spot5",
      icon: { uri: ASSETS + (view === "track" && model.paused ? "dock-paused" : "dock") + ".png" },
      additionalAccessibilityLabel: view === "track" ? (model.paused ? "Paused" : "Playing") : view === "off" ? "Not running" : view === "out" ? "Signed out" : "Nothing playing",
      visible: true,
      getMenu: getMenu
    }, menuSize()));
  }

  var spot5Entry = {
    id: CONTROL_ID,
    Component: Spot5Control,
    telemetryName: CONTROL_ID,
    telemetryInteractCta: CONTROL_ID,
    locationScene: "function control:" + CONTROL_ID
  };

  var listCache = typeof WeakMap === "function" ? new WeakMap() : null;

  function withSpot5Control(list) {
    if (!Array.isArray(list) || !list.length) return list;
    if (listCache && listCache.has(list)) return listCache.get(list);
    for (var i = 0; i < list.length; i++) {
      if (list[i] && list[i].id === CONTROL_ID) return list;
    }
    var looksLikeControls = false;
    for (var j = 0; j < list.length; j++) {
      var comp = list[j] && list[j].Component;
      if (list[j] && typeof list[j].id === "string" &&
          (typeof comp === "function" || (comp && typeof comp === "object"))) {
        looksLikeControls = true;
        break;
      }
    }
    if (!looksLikeControls) return list;

    // Right after Dcord, else after nexHEN, else first.
    var after = { dcord: -1, nexhen: -1 };
    for (var k = 0; k < list.length; k++) {
      if (list[k] && has(after, list[k].id)) after[list[k].id] = k;
    }
    var insertAt = (after.dcord >= 0 ? after.dcord : after.nexhen) + 1;
    var next = list.slice();
    next.splice(insertAt, 0, spot5Entry);
    if (listCache) listCache.set(list, next);
    return next;
  }

  var customizing = false;
  var wasCustomizing = false;

  // Read-only: logs the dock list Control Center has saved, to show Spot5 is not in it.
  function logSavedDock(when, userId) {
    try {
      var native = findExports(function (m) {
        return m.User && typeof m.User.getInfo === "function" && typeof m.User.setInfo === "function";
      });
      native.User.getInfo({ userId: userId, keys: ["controlCenterFunctionControlSettings"] }).then(function (res) {
        var v = (res.results[0] && res.results[0].value) || {};
        log("saved dock " + when + ": " + Object.keys(v).map(function (k) { return v[k]; }).join(","));
      }).then(null, function (e) { log("saved dock " + when + ": " + e); });
    } catch (e) { log("saved dock " + when + ": " + e); }
  }
  var stateIn = null;
  var stateOut = null;
  var sliceIn = null;
  var sliceOut = null;
  var loggedStateInject = false;
  var storeWrapped = false;

  function patchState(state) {
    if (!state || typeof state !== "object") return state;
    if (state === stateIn) return stateOut;
    var out = state;
    var keys = ownKeys(state);
    for (var i = 0; i < keys.length; i++) {
      var slice = state[keys[i]];
      if (!slice || typeof slice !== "object" || !Array.isArray(slice.controls)) continue;
      // Customize saves the visible list to the registry. Stay out of it.
      customizing = !!slice.isCustomFCScreen;
      if (customizing) break;
      var list = withSpot5Control(slice.controls);
      if (list === slice.controls) continue;
      if (slice !== sliceIn) {
        sliceIn = slice;
        sliceOut = shallowCopy(slice);
        sliceOut.controls = list;
      }
      out = shallowCopy(state);
      out[keys[i]] = sliceOut;
      if (!loggedStateInject) {
        loggedStateInject = true;
        log("injected into state." + keys[i] + ".controls (len=" + list.length + ")");
      }
      break;
    }
    stateIn = state;
    stateOut = out;
    return out;
  }

  function wrapStore(st) {
    if (!st || typeof st !== "object" || st.__spot5Store ||
        typeof st.getState !== "function" ||
        typeof st.dispatch !== "function" ||
        typeof st.subscribe !== "function") return false;
    var origGetState = st.getState;
    st.getState = function () {
      return patchState(origGetState.call(st));
    };
    st.__spot5Store = true;
    storeWrapped = true;
    log("Redux store wrapped");
    return true;
  }

  function scanForStore() {
    if (storeWrapped) return;
    findExports(function (ex) {
      if (wrapStore(ex)) return true;
      if (ex && typeof ex === "object") {
        if (wrapStore(ex.default)) return true;
        if (wrapStore(ex.store)) return true;
      }
      return false;
    });
  }

  var loggedBarProps = false;
  var spot5Selected = false;
  var wrappedSelect = null;
  var origSelect = null;
  var wrappedDeselect = null;
  var origDeselect = null;

  function isSpot5Arg(arg) {
    return arg === CONTROL_ID || (arg && typeof arg === "object" && arg.id === CONTROL_ID);
  }

  function interceptElement(type, props) {
    if (!props || typeof props !== "object") return props;
    if (typeof props.isCustomFCScreen === "boolean") {
      customizing = props.isCustomFCScreen;
      if (props.userId && customizing !== wasCustomizing) {
        wasCustomizing = customizing;
        if (customizing) logSavedDock("before Customize", props.userId);
        else setTimeout(function () { logSavedDock("after Customize", props.userId); }, 1500);
      }
    }
    if (customizing) return withoutSpot5(props);

    // Wrap Redux store on Provider (or any component receiving props.store).
    if (!storeWrapped && props.store) {
      wrapStore(props.store);
    }

    var isComponent = typeof type === "function" || (type && typeof type === "object");

    // Sniff stock ControlButton from any dock item (PSVR, Sound, Mic, nexHEN, etc.).
    if (!ControlButton && isComponent &&
        typeof props.getMenu === "function" && props.icon && props.label) {
      ControlButton = type;
      log("captured ControlButton (" + typeof type + ") from label=" + String(props.label));
      notifyButtonReady();
    }

    // Sniff FunctionControl (may be function, memo, or forwardRef object).
    if (!FunctionControlComp && isComponent &&
        typeof props.title === "string" && Array.isArray(props.listItems)) {
      FunctionControlComp = type;
      log("captured FunctionControl (" + typeof type + ") from title=" + props.title);
    }

    var next = null;
    var isBar = Array.isArray(props.unfilteredFunctionControls) || Array.isArray(props.functionControls);

    if (isBar) {
      if (!loggedBarProps) {
        loggedBarProps = true;
        log("Bar props keys: " + ownKeys(props).join(","));
      }
      if (!storeWrapped) scanForStore();
      if (Array.isArray(props.unfilteredFunctionControls)) {
        var patchedU = withSpot5Control(props.unfilteredFunctionControls);
        if (patchedU !== props.unfilteredFunctionControls) {
          next = next || shallowCopy(props);
          next.unfilteredFunctionControls = patchedU;
        }
      }
      if (Array.isArray(props.functionControls)) {
        var patchedF = withSpot5Control(props.functionControls);
        if (patchedF !== props.functionControls) {
          next = next || shallowCopy(props);
          next.functionControls = patchedF;
        }
      }
      // Dcord wraps these two as well, and keeps what it wrapped in one variable: handed its own
      // wrapper inside ours, its wrapper calls itself without end. The wrapping only serves when
      // the store could not be patched, so it stays out of the way in every other case.
      var fallback = !loggedStateInject && !g.__dcordPanelInstalled;
      if (fallback && typeof props.selectFunctionControl === "function" && props.selectFunctionControl !== wrappedSelect) {
        if (props.selectFunctionControl !== origSelect) {
          origSelect = props.selectFunctionControl;
          wrappedSelect = function (arg) {
            spot5Selected = isSpot5Arg(arg);
            log("selectFunctionControl(" + (arg && typeof arg === "object" ? arg.id : String(arg)) + ") spot5Selected=" + spot5Selected);
            return origSelect.apply(this, arguments);
          };
        }
        next = next || shallowCopy(props);
        next.selectFunctionControl = wrappedSelect;
      }
      if (fallback && typeof props.deselectFunctionControl === "function" && props.deselectFunctionControl !== wrappedDeselect) {
        if (props.deselectFunctionControl !== origDeselect) {
          origDeselect = props.deselectFunctionControl;
          wrappedDeselect = function () {
            if (spot5Selected) log("deselectFunctionControl()");
            spot5Selected = false;
            return origDeselect.apply(this, arguments);
          };
        }
        next = next || shallowCopy(props);
        next.deselectFunctionControl = wrappedDeselect;
      }
      // Only needed when the store could not be patched; otherwise a stale flag
      // would reopen the popup after Control Center resets its selection.
      if (fallback && spot5Selected && !props.selectedFunctionControl) {
        next = next || shallowCopy(props);
        next.selectedFunctionControl = spot5Entry;
        log("supplied selectedFunctionControl=spot5");
      }
    }

    if (Array.isArray(props.controls)) {
      var patchedC = withSpot5Control(props.controls);
      if (patchedC !== props.controls) {
        next = next || shallowCopy(props);
        next.controls = patchedC;
      }
    }
    return next || props;
  }

  // While Customize is open, strip Spot5 from everything the bar can save.
  function withoutSpot5(props) {
    var next = null;
    var keys = ["unfilteredFunctionControls", "functionControls", "visibleControls", "customControls", "controls"];
    var keep = function (c) { return c !== CONTROL_ID && !(c && c.id === CONTROL_ID); };
    for (var i = 0; i < keys.length; i++) {
      var list = props[keys[i]];
      if (!Array.isArray(list) || list.every(keep)) continue;
      next = next || shallowCopy(props);
      next[keys[i]] = list.filter(keep);
    }
    return next || props;
  }

  function wrapJsx(original) {
    var wrapped = function (type, props) {
      var nextProps = props;
      try {
        nextProps = interceptElement(type, props);
      } catch (e) {}
      if (nextProps === props) return original.apply(this, arguments);
      var args = Array.prototype.slice.call(arguments);
      args[1] = nextProps;
      return original.apply(this, args);
    };
    wrapped.__spot5Wrapped = true;
    return wrapped;
  }

  var wrappedCount = 0;
  var jsxCaches = [];
  if (g.base_dll && g.base_dll.c) jsxCaches.push(g.base_dll.c);
  if (g.__spot5Require && g.__spot5Require.c) jsxCaches.push(g.__spot5Require.c);
  for (var c = 0; c < jsxCaches.length; c++) {
    var cache = jsxCaches[c];
    var ids = ownKeys(cache);
    for (var i = 0; i < ids.length; i++) {
      try {
        var ex = cache[ids[i]] && cache[ids[i]].exports;
        if (!ex || typeof ex.jsx !== "function" || typeof ex.jsxs !== "function") continue;
        if (!ex.jsx.__spot5Wrapped) {
          ex.jsx = wrapJsx(ex.jsx);
          if (ex.jsx.__spot5Wrapped) wrappedCount++;
        }
        if (!ex.jsxs.__spot5Wrapped) {
          ex.jsxs = wrapJsx(ex.jsxs);
          if (ex.jsxs.__spot5Wrapped) wrappedCount++;
        }
      } catch (e) {}
    }
  }
  try {
    if (typeof React.createElement === "function" && !React.createElement.__spot5Wrapped) {
      React.createElement = wrapJsx(React.createElement);
      if (React.createElement.__spot5Wrapped) wrappedCount++;
    }
  } catch (e) {}

  // Pre-scan FunctionControl and Redux store once at startup.
  findFunctionControl();
  scanForStore();

  g.__spot5Panel = {
    Spot5Control: Spot5Control,
    Spot5Card: Spot5Card,
    ui: ui,
    model: function () { return model; },
    kind: kind,
    position: position,
    pull: pull,
    wrapStore: wrapStore,
    getControlButton: function () { return ControlButton; },
    getFunctionControl: findFunctionControl
  };

  // The worker reports the menu as loaded when it sees this line.
  log((wrappedCount ? "panel active" : "ERROR: nothing to hook") + " (wrapped=" + wrappedCount + " req=" + (g.__spot5Require ? "yes" : "no") + " cap=" + (g.__spot5Capture || "none") + " FC=" + (FunctionControlComp ? "ready" : "lazy") + ")");
})(typeof globalThis !== "undefined" ? globalThis : this);
