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
  var OFF = { running: false, signedIn: false, track: "", title: "", artist: "", album: "", cover: "", duration: 0, position: 0, at: 0, paused: false, volume: 0,
    shuffle: null, repeat: null, quality: null, maxQuality: null, playing: null, sleep: null, sleepLeft: 0, queue: null };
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
      paused: d.paused === true, volume: Math.round(num(d.volume, 10)),
      shuffle: flag(d.shuffle), repeat: flag(d.repeat), quality: whole(d.quality, 0, 3), maxQuality: whole(d.max_quality, 0, 3),
      playing: whole(d.playing, 0, 3), sleep: whole(d.sleep, -1, 60), sleepLeft: num(d.sleep_left, 3600),
      queue: queueOf(more)
    };
    if (next.track !== model.track) dropSeek();
    model = next;
  };
  function pull() {
    try { console.log("[spot5] pull"); } catch (e) {}
    emit();
  }

  function kind() { return !model.running ? "off" : !model.signedIn ? "out" : !model.track ? "idle" : "track"; }
  function position() {
    if (seeking) return seeking.to;
    var p = model.position + (model.paused ? 0 : Math.max(0, Date.now() - model.at));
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
  function turnQuality(way) {
    var q = Math.max(0, Math.min(model.maxQuality, model.quality + way));
    if (q === model.quality) return;
    change({ quality: q });
    send("quality " + q);
    emit();
  }
  var SLEEP = [0, 15, 30, 45, 60, -1]; // minutes; -1: the end of the song
  function turnSleep(way) {
    var v = SLEEP[Math.max(0, Math.min(SLEEP.length - 1, SLEEP.indexOf(model.sleep) + way))];
    if (v === model.sleep) return;
    change({ sleep: v, sleepLeft: v > 0 ? v * 60 : 0 });
    send("sleep " + v);
    emit();
  }
  function jump(songs, i) { // as the row was drawn: the queue can be another one by now
    var id = songs[i].id; // the same song can be there twice
    var before = songs.slice(0, i).filter(function (s) { return s.id === id; }).length;
    dropSeek();
    change({ position: 0, paused: false });
    send("jump " + id + (before ? " " + before : ""));
    emit();
  }
  function press(id) {
    if (id === "play") {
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

  // ---- View layer (react-native + Sony primitives from NPXS40003's own bundle) ----
  var RN = null;
  var rnTried = false;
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
    log("react-native " + (RN ? "ready FocusLayerPS=" + typeof RN.FocusLayerPS : "NOT FOUND"));
    return RN;
  }

  var WHITE = "#f8f9ff", DIM = "#b5bbc8", GREEN = "#1ed760", TRACK = "#ffffff29";
  // Two panes when something plays: the player, and beside it what comes next.
  var W = 652, WIDE = 1240, HEIGHT = 580, BAR = 588, VOLUME_BAR = 480;
  var ROW = { flexDirection: "row", alignItems: "center" };
  var refs = {};
  var focused = null;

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
  function T(text, size, style) {
    return h(RN.Text, { style: mix({ color: WHITE, fontSize: font(size) }, style), numberOfLines: 1 }, text);
  }
  function P(name, size, style) {
    return h(RN.Image, { source: { uri: ASSETS + name + ".png" }, style: mix({ width: size, height: size }, style) });
  }
  function hr(style) { return V(mix({ height: 1, backgroundColor: "#ffffff1f" }, style)); }

  // Key handlers return false to consume the press (Sony's own convention).
  function consume(fn) {
    return function (e) {
      try { fn(e); } catch (err) { log("key: " + err); }
      return false;
    };
  }

  // Every focusable thing. The PS5 draws its own focus ring around it.
  function tap(id, label, style, extra) {
    var kids = Array.prototype.slice.call(arguments, 4);
    return h.apply(null, [RN.View, mix({
      key: id,
      name: "spot5-" + id,
      testID: "spot5-" + id,
      ref: function (node) { refs[id] = node; },
      focusable: true,
      accessibilityLabel: label,
      onFocus: function () { focused = id; },
      onPress: function () { press(id); },
      style: mix({ borderRadius: 8 }, style)
    }, extra)].concat(kids));
  }

  // Where the D-pad goes from here when Sony's own pick would be wrong.
  function toward(focus) { return { focusCustomSettings: focus }; }
  // Left and Right change the row's value, so up and down are the way out.
  function slideKeys(by, focus) {
    return mix(toward(mix({ canMoveLeft: false, canMoveRight: false }, focus)), {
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
  function bar(width, part, color) {
    return V({ width: width, height: 8, borderRadius: 4, backgroundColor: TRACK, overflow: "hidden" },
      V({ width: Math.round(width * part), height: 8, backgroundColor: color }));
  }
  function button(id, label, icon, size, style, extra, under) {
    return tap(id, label, mix({ width: size, height: size, borderRadius: size / 2, marginHorizontal: 14, alignItems: "center", justifyContent: "center" }, style), extra, P(icon, 40), under || null);
  }
  // Shuffle and repeat: on is a green icon with a dot under it.
  function toggle(id, label, extra) {
    var on = model[id];
    return button(id, label + (on ? " on" : " off"), id + (on ? "-on" : ""), 76, null, extra,
      on ? V({ position: "absolute", bottom: 8, width: 6, height: 6, borderRadius: 3, backgroundColor: GREEN }) : null);
  }
  function stopRow(extra) {
    return [hr({ key: "line", marginTop: 8, marginHorizontal: 32 }),
      tap("stop", "Stop Spot5", { height: 52, marginTop: 4, marginHorizontal: 20, alignItems: "center", justifyContent: "center" }, extra, T("Stop Spot5", 24, { color: DIM }))];
  }

  // What can take the focus in the right pane, from the top.
  function rightIds() {
    var ids = (model.queue ? model.queue.songs : []).map(function (s, i) { return "song" + i; });
    if (model.quality !== null && model.maxQuality !== null) ids.push("quality");
    if (model.sleep !== null) ids.push("sleep");
    return ids.concat("stop");
  }

  function playerPane() {
    var at = position(), long = model.duration;
    var right = toward({ rightCandidate: "spot5-" + rightIds()[0] });
    var chip = model.playing === null ? null : V({ alignSelf: "flex-start", marginTop: 12, paddingHorizontal: 12, paddingVertical: 2, borderRadius: 6, borderWidth: 1, borderColor: "#ffffff40" },
      T(QUALITIES[model.playing], 21, { color: DIM }));
    return V({ width: W },
      V({ flexDirection: "row", height: 200, marginTop: 24, marginHorizontal: 32 },
        h(RN.Image, { source: { uri: model.cover || ASSETS + "app.png" }, style: { width: 200, height: 200, borderRadius: 8 } }),
        V({ flex: 1, marginLeft: 24, justifyContent: "center" },
          T(model.title, 30), T(model.artist, 24, { color: DIM, marginTop: 8 }), T(model.album, 21, { color: DIM, marginTop: 8 }), chip)),
      tap("progress", "Position " + time(at) + " of " + time(long), { height: 64, marginTop: 16, marginHorizontal: 20, paddingHorizontal: 12, justifyContent: "center" }, slideKeys(seek, { downCandidate: "spot5-play" }),
        bar(BAR, long ? at / long : 0, model.paused ? DIM : GREEN),
        V(mix(ROW, { justifyContent: "space-between", marginTop: 8 }), T(time(at), 21, { color: DIM }), T(time(long), 21, { color: DIM }))),
      V(mix(ROW, { height: 88, marginTop: 8, justifyContent: "center" }),
        model.shuffle === null ? null : toggle("shuffle", "Shuffle"),
        button("previous", "Previous", "previous", 76),
        button("play", model.paused ? "Play" : "Pause", model.paused ? "play" : "pause", 88, { backgroundColor: "#ffffff1f" }),
        button("next", "Next", "next", 76, null, model.repeat === null ? right : null),
        model.repeat === null ? null : toggle("repeat", "Repeat", right)),
      tap("volume", model.volume ? "Volume " + model.volume : "Muted", mix(ROW, { height: 68, marginTop: 8, marginHorizontal: 20, paddingHorizontal: 12 }), slideKeys(turn, { upCandidate: "spot5-play" }),
        P(model.volume ? "volume" : "muted", 32, { marginRight: 16 }), bar(VOLUME_BAR, model.volume / 10, WHITE), T(String(model.volume), 24, { width: 44, marginLeft: 16, textAlign: "right" })));
  }

  function queuePane() {
    var queue = model.queue, ids = rightIds(), rows = [];
    var left = toward({ leftCandidate: "spot5-play" });
    var inset = { height: 78, marginHorizontal: 20, paddingHorizontal: 12, justifyContent: "center" };
    if (queue) {
      rows.push(V({ key: "from", height: 36, marginHorizontal: 32, justifyContent: "center" },
        T(queue.from ? "Up next \u00b7 " + queue.from : "Up next", 24, { color: DIM })));
      queue.songs.forEach(function (song, i, songs) {
        rows.push(tap("song" + i, "Play " + (song.title || "next song"), inset, mix(left, { onPress: function () { jump(songs, i); } }),
          T(song.title || "\u2026", 24), T(song.artist, 21, { color: DIM, marginTop: 2 })));
      });
      if (!queue.songs.length) rows.push(V(mix({ key: "none" }, inset), T("No more songs queued", 24, { color: DIM })));
    }
    var value = function (id, label, shown, by) {
      var i = ids.indexOf(id);
      return tap(id, label + " " + shown, mix(ROW, { height: 52, marginHorizontal: 20, paddingHorizontal: 12 }),
        slideKeys(by, { upCandidate: "spot5-" + (i ? ids[i - 1] : "play"), downCandidate: "spot5-" + ids[i + 1] }),
        T(label, 24, { flex: 1 }), T("\u2039  " + shown + "  \u203a", 24, { color: DIM }));
    };
    var sleeps = model.sleep > 0 ? model.sleep + " min, " + time(model.sleepLeft * 1000) + " left" : model.sleep ? "End of song" : "Off";
    return V({ flex: 1, paddingTop: 16 }, rows,
      V({ key: "gap", flex: 1 }),
      hr({ key: "line", marginBottom: 4, marginHorizontal: 32 }),
      ids.indexOf("quality") < 0 ? null : value("quality", "Audio quality", QUALITIES[model.quality], turnQuality),
      ids.indexOf("sleep") < 0 ? null : value("sleep", "Sleep timer", sleeps, turnSleep),
      stopRow(left), V({ height: 8 }));
  }

  function trackView() {
    return [V({ key: "panes", flex: 1, flexDirection: "row" },
      playerPane(),
      V({ width: 1, marginVertical: 24, backgroundColor: "#ffffff1f" }),
      queuePane())];
  }

  var SAYS = {
    off: "Open Spot5 to play music.",
    out: "Signed out. Open Spot5 to sign in.",
    idle: "Nothing playing. Pick a song in Spot5."
  };
  function messageView(view) {
    return [tap("note", SAYS[view], mix(ROW, { height: 150, marginTop: 28, marginHorizontal: 20, paddingHorizontal: 12 }), null,
      P("app", 96, { marginRight: 24 }),
      h(RN.Text, { style: { flex: 1, color: WHITE, fontSize: font(24) }, numberOfLines: 3 }, SAYS[view]))].concat(view === "off" ? [] : stopRow());
  }

  function menuSize() {
    if (ui.broken) return {};
    var view = kind();
    if (view === "track") return { menuWidth: WIDE, menuHeight: HEIGHT };
    return { menuWidth: W, menuHeight: view === "off" ? 216 : 263 };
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

  // All the card shows: it renders again when this changes.
  function cardSig() {
    return JSON.stringify([kind(), model.title, model.artist, model.album, model.cover, model.duration, model.paused,
      model.volume, model.shuffle, model.repeat, model.quality, model.maxQuality, model.playing, model.sleep, model.sleepLeft,
      model.queue, Math.floor(position() / 1000)]);
  }

  function Spot5Card() {
    useModel(cardSig);
    var view = kind();
    React.useEffect(function () {
      ui.open = true;
      pull();
      var t = setInterval(pull, 1000);
      return function () { ui.open = false; clearInterval(t); };
    }, []);
    // When the card changes its rows. The second attempt covers the popup's open animation and
    // only acts if nothing took focus.
    React.useEffect(function () {
      focused = null;
      var a = setTimeout(function () { focusItem(home()); }, 0);
      var b = setTimeout(function () { if (focused === null) focusItem(home()); }, 260);
      return function () { clearTimeout(a); clearTimeout(b); };
    }, [view]);
    // A row under the focus can go (the queue got shorter).
    React.useEffect(function () {
      if (focused !== null && !refs[focused]) focusItem(home());
    });

    var Layer = RN.FocusLayerPS || RN.View;
    var size = menuSize();
    return h(Layer, {
      // No background or border: Sony's popup already draws the rounded panel.
      style: { width: size.menuWidth, height: size.menuHeight },
      focusInBehavior: { type: "lastFocusedItem", initialFocusItem: "spot5-" + home() }
    }, h.apply(null, [RN.View, { key: view, style: { flex: 1 } }].concat(view === "track" ? trackView() : messageView(view))));
  }

  // Native list used only if the custom view cannot render on this firmware.
  function ListFallback() {
    useModel(cardSig);
    var FC = findFunctionControl();
    if (!FC) return RN ? h(RN.View, { focusable: true, accessibilityLabel: "Spot5", style: { padding: 40 } }, T("Spot5 could not load", 24)) : null;
    var entry = function (id, label) {
      return { id: id, label: label, leftImageUri: { uri: ASSETS + "app.png" }, onPress: function () { press(id); } };
    };
    var view = kind(), items = view === "track"
      ? [entry("play", model.paused ? "Play" : "Pause"), entry("next", "Next"), entry("previous", "Previous")]
      : [entry("note", SAYS[view])];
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
