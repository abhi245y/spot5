// SPDX-License-Identifier: GPL-3.0-or-later
// Host test for scripts/capture.js and scripts/panel.js, in the style of Dcord's
// control-center/tests/test_panel.mjs: plain node, a fake React, a fake Control Center.
// Also loads Dcord's own scripts beside ours, from DCORD=<its control-center folder>, read only.
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import vm from "node:vm";
import { fileURLToPath } from "node:url";

const here = path.dirname(fileURLToPath(import.meta.url));
const load = (dir) => ({ capture: fs.readFileSync(path.join(dir, "capture.js"), "utf8"), panel: fs.readFileSync(path.join(dir, "panel.js"), "utf8") });
const spot5 = load(path.join(here, "../scripts"));
for (const [name, src] of Object.entries(spot5)) assert.equal(Buffer.byteLength(src, "utf8"), src.length, `${name}.js must be pure ASCII`);
const dcordDir = path.join(process.env.DCORD || path.join(here, "../../../ps5-discord-link-signin/control-center"), "scripts");
const dcord = fs.existsSync(path.join(dcordDir, "panel.js")) ? load(dcordDir) : null;
const assets = new Set(fs.readdirSync(path.join(here, "../assets")));

// One Control Center JavaScript runtime.
function world() {
  const w = { now: 1_000_000, timers: [], intervals: [], logs: [], commands: [], feed: "", queue: "", focused: null, renders: 0 };
  let hooks = null, at = 0, pending = [];
  const roots = new Map(); // the dock and the popup live apart
  const createElement = (type, props, ...children) => ({ type, props: { ...(props || {}), children } });
  const useState = (init) => {
    const mine = hooks, i = at++;
    if (mine.length <= i) mine.push({ value: typeof init === "function" ? init() : init });
    return [mine[i].value, (v) => {
      const next = typeof v === "function" ? v(mine[i].value) : v;
      if (next !== mine[i].value) { mine[i].value = next; w.renders++; }
    }];
  };
  const useEffect = (fn, deps) => {
    const i = at++, old = hooks[i];
    if (old && deps && deps.every((d, n) => d === old.deps[n])) return;
    const slot = hooks[i] = { deps, cleanup: old?.cleanup };
    pending.push(() => { slot.cleanup?.(); slot.cleanup = fn(); });
  };
  function Component(props) { this.props = props; }
  const React = { createElement, useState, useEffect, Component };
  const jsx = { jsx: (type, props) => React.createElement(type, props), jsxs: (type, props) => React.createElement(type, props) };
  const RN = { View: "View", Text: "Text", Image: "Image", StyleSheet: {}, FocusLayerPS: "FocusLayerPS", FontSizePS: { Size2XSmall: 21, SizeXSmall: 24, SizeNormal: 30 } };
  function FunctionControl(props) { return { type: "FunctionControl", props }; }

  class FakeDate extends Date { static now() { return w.now; } }
  const sandbox = {
    Date: FakeDate, Math, Object, Array, String, Number, JSON, WeakMap, HermesInternal: {},
    console: { log: (m) => {
      w.logs.push(m);
      if (m === "[spot5] pull") sandbox.__spot5Feed(w.feed, w.queue);
      if (m.startsWith("[spot5] do ")) w.commands.push(m.slice(11));
    } },
    setTimeout: (f, ms) => w.timers.push({ f, ms }),
    clearTimeout: (id) => { if (id) w.timers[id - 1].f = null; },
    setInterval: (f, ms) => w.intervals.push({ f, ms }),
    clearInterval: (id) => { if (id) w.intervals[id - 1].f = null; },
    base_dll: { c: { 1: { exports: React }, 2: { exports: jsx }, 3: { exports: RN }, 4: { exports: { FunctionControl } } } }
  };
  sandbox.globalThis = sandbox;
  vm.createContext(sandbox);
  w.sandbox = sandbox;
  w.jsx = jsx.jsx;
  w.cc = base_jsx(sandbox);
  w.run = (src) => vm.runInContext(src, sandbox);
  w.runTimers = (ms) => { for (const t of w.timers) if (t.f && t.ms === ms) { const f = t.f; t.f = null; f(); } };
  w.tick = (ms) => w.intervals.filter((t) => t.f && t.ms === ms).forEach((t) => t.f());

  // Mounts or updates a component the way React would: refs first, then effects.
  w.render = (element, root = "popup") => {
    if (!roots.has(root)) roots.set(root, { instances: new Map(), refs: [] });
    const tree = roots.get(root), { instances } = tree;
    const seen = new Set(), next = [];
    function walk(el, where) {
      if (Array.isArray(el)) return el.map((e, i) => walk(e, `${where}.${e?.props?.key ?? i}`));
      if (!el || typeof el !== "object") return el;
      if (el.type.prototype?.render) return walk(new el.type(el.props).render(), where + ".c");
      if (typeof el.type === "function") {
        const id = `${where}:${el.type.name}`;
        if (!instances.has(id)) instances.set(id, []);
        seen.add(id);
        const prev = [hooks, at];
        hooks = instances.get(id);
        at = 0;
        const out = el.type(el.props);
        [hooks, at] = prev;
        return walk(out, id);
      }
      const key = el.props.key === undefined ? where : `${where}#${el.props.key}`;
      if (el.props.ref) next.push({ ref: el.props.ref, node: { focus() { w.focused = el.props.testID; el.props.onFocus?.(); } } });
      return { type: el.type, props: { ...el.props, children: walk(el.props.children, key) } };
    }
    const out = walk(element, "root");
    for (const r of tree.refs) r.ref(null);
    for (const r of next) r.ref(r.node);
    tree.refs = next;
    for (const [id, list] of instances) if (!seen.has(id)) { list.forEach((s) => s.cleanup?.()); instances.delete(id); }
    pending.splice(0).forEach((f) => f());
    return out;
  };
  return w;
}

// Control Center's own parts, calling the jsx runtime from the module cache at each use.
function base_jsx(sandbox) {
  const jsx = (type, props) => sandbox.base_dll.c[2].exports.jsx(type, props);
  function ControlButton(props) { return jsx("ControlButton", props); }
  const stock = (id) => ({ id, Component: function Stock() { return jsx(ControlButton, { label: id, icon: { uri: id }, getMenu: () => null }); } });
  return {
    ControlButton, stock,
    sniff: () => jsx(ControlButton, { label: "Sound", icon: { uri: "sound" }, getMenu: () => null }),
    bar: (ids, more) => jsx(function Bar() {}, { unfilteredFunctionControls: ids.map(stock), functionControls: ids.map(stock), ...more }),
    store(ids, more) {
      const state = { controlBar: { controls: ids.map(stock), ...more } };
      const store = { getState: () => state, dispatch() {}, subscribe: () => () => {} };
      jsx(function Provider() {}, { store });
      return store;
    }
  };
}
const idsOf = (list) => list.map((c) => c.id).join();

// Text on the wire: every byte of the UTF-8 as one character, as \xNN escapes give it.
const wire = (state) => Buffer.from(JSON.stringify(state), "utf8").toString("latin1");
const playing = { v: 1, signed_in: true, track: "spotify:track:1", title: "\u591c\u306b\u99c6\u3051\u308b \ud83c\udfb6", artist: "YOASOBI", album: "THE BOOK",
  cover: "/user/data/spot5/shell/cover-0123.jpg", duration: 215000, position: 61000, paused: false, volume: 8, device: "PS5",
  shuffle: false, repeat: false, quality: 2, max_quality: 3, playing: 2, sleep: 0, sleep_left: 0 };
const songId = (n) => String(n).repeat(22);
const upNext = { v: 1, from: "THE BOOK", songs: [1, 2, 3, 4, 5].map((n) => [songId(n), n === 1 ? "Gunj\u014d" : "Song " + n, "YOASOBI"]) };
const whole = ["progress", "shuffle", "previous", "play", "next", "repeat", "volume", "song0", "song1", "song2", "song3", "song4", "quality", "sleep", "stop"];

// 1. One panel, driven like a user would.
{
  const w = world();
  w.run(spot5.capture);
  w.run(spot5.panel);
  const api = w.sandbox.__spot5Panel;
  assert.ok(w.logs.some((l) => l.startsWith("[spot5] panel active")), "the worker waits for this line");
  w.cc.sniff();
  const entry = w.cc.bar(["sound"]).props.unfilteredFunctionControls[0];
  assert.equal(entry.id, "spot5");

  let button;
  const dock = () => (button = w.render(w.jsx(entry.Component, {}), "dock")).props;
  const image = (name) => assert.ok(assets.has(name), `missing asset ${name}`);
  let popup;
  function card() {
    const found = { text: [], tap: {}, images: [] };
    (function walk(el) {
      if (Array.isArray(el)) return el.forEach(walk);
      if (typeof el === "string") return void found.text.push(el);
      if (!el || typeof el !== "object") return;
      if (el.type === "Text") {
        assert.ok([21, 24, 30].includes(el.props.style.fontSize), "font size");
        if (el.props.numberOfLines !== 3) assert.equal(el.props.numberOfLines, 1, "cut with dots");
      }
      if (el.type === "Image") {
        const uri = el.props.source.uri;
        found.images.push(uri);
        if (!uri.includes("/cover-")) image(path.basename(uri));
      }
      if (el.props.focusable) found.tap[el.props.testID.replace("spot5-", "")] = el.props;
      walk(el.props.children);
    })((popup = w.render(button.props.getMenu())));
    assert.equal(api.ui.broken, false);
    assert.ok(Object.keys(found.tap).length, "something is always focusable");
    const { menuWidth, menuHeight } = dock();
    // Every way the card sends the D-pad leads to something that is there.
    for (const [id, props] of Object.entries(found.tap))
      for (const [way, to] of Object.entries(props.focusCustomSettings || {}))
        if (way.endsWith("Candidate")) assert.ok(found.tap[to.replace("spot5-", "")], `${id}.${way} -> ${to}`);
    assert.ok(menuWidth >= 652 && menuWidth <= 1536 && menuHeight >= 216 && menuHeight <= 810, "Sony's popup limits");
    return found;
  }
  const show = (state, next = upNext) => {
    w.now += 1000;
    w.feed = typeof state === "string" ? state : wire(state);
    w.queue = typeof next === "string" ? next : wire(next);
    api.pull();
  };
  const press = (id) => card().tap[id].onPress();
  const side = (id, key) => assert.equal(card().tap[id][key]({}), false, "the key is used up");
  const settle = () => { card(); w.runTimers(0); w.runTimers(260); };

  // Not running, before and after the first answer.
  dock();
  assert.equal(api.kind(), "off");
  assert.ok(card().text.includes("Spot5 isn't running. Open Spot5 to play music."));
  assert.deepEqual(Object.keys(card().tap), ["note"]);
  assert.equal(dock().additionalAccessibilityLabel, "Not running");
  settle();
  assert.equal(w.focused, "spot5-note");

  // Playing: Japanese and emoji arrive whole.
  show(playing);
  let c = card();
  assert.ok(c.text.includes(playing.title) && c.text.includes("YOASOBI") && c.text.includes("THE BOOK"));
  assert.ok(c.text.includes("Up next \u00b7 THE BOOK") && c.text.includes("Gunj\u014d") && c.text.includes("Song 5"));
  assert.ok(c.text.includes("3:35") && c.text.includes("320 kbps") && c.text.includes("\u2039  Off  \u203a"));
  assert.ok(c.images.includes(playing.cover));
  assert.deepEqual(Object.keys(c.tap), whole);
  assert.equal(dock().icon.uri, "/user/data/spot5/shell/dock.png");
  assert.deepEqual([dock().menuWidth, dock().menuHeight], [1240, 580]);
  settle();
  assert.equal(w.focused, "spot5-play", "play/pause has the focus");

  // Broken input is ignored.
  for (const bad of ["{", "\xff\xfe", wire(playing).slice(0, -9), wire({ ...playing, v: 2 }), "null", "5", wire(playing).replace("\x22title", "\x22ti\x80")]) {
    show(bad);
    assert.equal(api.kind(), "track");
    assert.equal(api.model().title, playing.title);
  }
  // Odd but readable values do not break the card.
  show({ v: 1, signed_in: true, track: "t", title: 7, duration: "x", volume: 99, next: {} });
  assert.deepEqual([api.model().title, api.model().duration, api.model().volume, api.position()], ["", 0, 10, 0]);
  card();

  // Elapsed time is counted on between states, stops while paused and never passes the end.
  show(playing);
  w.now += 5000;
  assert.equal(api.position(), 66000);
  assert.ok(card().text.includes("1:06"));
  show(playing);
  assert.equal(api.position(), 67000, "the same state again does not start over");
  w.now += 1e7;
  assert.equal(api.position(), 215000);
  show({ ...playing, paused: true });
  w.now += 5000;
  assert.equal(api.position(), 61000);
  assert.equal(dock().icon.uri, "/user/data/spot5/shell/dock-paused.png");
  image("dock-paused.png");
  image("dock.png");

  // No re-render while nothing changes.
  dock(); card();
  w.renders = 0;
  api.pull(); api.pull();
  w.now += 3000;
  api.pull();
  assert.equal(w.renders, 0);

  // Play and pause show at once; the next state has the last word.
  show({ ...playing, position: 1000 });
  card();
  w.commands.length = 0;
  press("play");
  assert.deepEqual(w.commands, ["pause"]);
  assert.equal(api.model().paused, true);
  assert.equal(dock().icon.uri, "/user/data/spot5/shell/dock-paused.png");
  w.now += 100;
  api.pull();
  assert.equal(api.model().paused, true, "a state from before the command does not undo it");
  w.now += 1000;
  api.pull(); // the core still says it plays: it did not take the command
  assert.equal(api.model().paused, false);
  press("play");
  show({ ...playing, position: 3000, paused: true });
  assert.equal(api.model().paused, true);
  press("play");
  assert.equal(w.commands.at(-1), "play");
  show({ ...playing, position: 3000 });

  // Previous, next, volume.
  w.commands.length = 0;
  press("next");
  assert.equal(api.position(), 0);
  press("previous");
  side("volume", "onRightKeyDown");
  side("volume", "onRightKeyDown");
  side("volume", "onRightKeyDown"); // already 10
  assert.equal(api.model().volume, 10);
  side("volume", "onLeftKeyDown");
  press("volume");
  assert.deepEqual(w.commands, ["next", "previous", "volume 9", "volume 10", "volume 9", "volume 0"], "Cross on the volume mutes");
  assert.equal(card().tap.volume.focusCustomSettings.upCandidate, "spot5-play");

  // Seeking: one command, 400 ms after the last press.
  show(playing);
  w.commands.length = 0;
  for (let i = 0; i < 3; i++) side("progress", "onRightKeyDown");
  assert.equal(api.position(), 91000);
  show({ ...playing, position: 62000 });
  assert.equal(api.position(), 91000, "a state does not move the bar while keys are pressed");
  assert.deepEqual(w.commands, []);
  assert.equal(w.timers.filter((t) => t.f && t.ms === 400).length, 1);
  w.runTimers(400);
  assert.deepEqual(w.commands, ["seek 91000"]);
  assert.equal(api.position(), 91000);
  for (let i = 0; i < 20; i++) side("progress", "onLeftKeyDown");
  w.runTimers(400);
  assert.equal(w.commands.at(-1), "seek 0");
  // A new track drops a seek that has not left.
  side("progress", "onRightKeyDown");
  show({ ...playing, track: "spotify:track:2", position: 0 });
  w.runTimers(400);
  assert.equal(w.commands.length, 2);

  // Focus stays while the track is shown, and moves when the rows go.
  card().tap.volume.onFocus();
  w.focused = "spot5-volume";
  show({ ...playing, paused: true });
  settle();
  assert.equal(w.focused, "spot5-volume");
  show({ ...playing, track: "", title: "" });
  c = card();
  assert.ok(c.text.includes("Nothing playing. Choose music in Spot5."));
  assert.deepEqual(Object.keys(c.tap), ["note", "stop"]);
  settle();
  assert.equal(w.focused, "spot5-note");
  show(playing);
  settle();
  assert.equal(w.focused, "spot5-play");
  show({ ...playing, signed_in: false, track: "" });
  c = card();
  assert.ok(c.text.includes("Signed out. Open Spot5 to sign in."));
  assert.deepEqual(Object.keys(c.tap), ["note", "stop"]);
  settle();
  assert.equal(w.focused, "spot5-note");

  // Polling: the open card every second, the dock button only while the card is closed.
  assert.deepEqual(w.intervals.filter((t) => t.f).map((t) => t.ms).sort(), [1000, 2000]);
  const pulls = () => w.logs.filter((l) => l === "[spot5] pull").length;
  let was = pulls();
  w.tick(2000);
  assert.equal(pulls(), was);
  w.tick(1000);
  assert.equal(pulls(), was + 1);
  w.render(null); // closed
  dock();
  assert.deepEqual(w.intervals.filter((t) => t.f).map((t) => t.ms), [2000]);
  was = pulls();
  w.tick(2000);
  assert.equal(pulls(), was + 1);

  // Stop Spot5.
  show(playing);
  w.commands.length = 0;
  press("stop");
  assert.deepEqual(w.commands, ["quit"]);
  assert.equal(api.kind(), "off");
  show("");
  assert.equal(api.kind(), "off");
  show(playing);
  assert.equal(api.kind(), "track");
  show("");
  assert.equal(api.kind(), "off", '"" means no core');

  // The new buttons and rows: shown at once, sent once, kept in bounds.
  show(playing);
  w.commands.length = 0;
  press("shuffle");
  press("repeat");
  c = card();
  assert.ok(c.images.some((u) => u.endsWith("/shuffle-on.png")) && c.images.some((u) => u.endsWith("/repeat-on.png")));
  press("shuffle");
  press("volume"); // mute
  assert.equal(api.model().volume, 0);
  assert.ok(card().images.some((u) => u.endsWith("/muted.png")));
  press("volume");
  assert.equal(api.model().volume, 8, "back to the level it had");
  press("song1");
  side("quality", "onRightKeyDown");
  side("quality", "onRightKeyDown"); // lossless is the last
  assert.ok(card().text.includes("\u2039  Lossless  \u203a"));
  side("sleep", "onLeftKeyDown"); // off is the first
  side("sleep", "onRightKeyDown");
  assert.ok(card().text.includes("\u2039  15 min, 15:00 left  \u203a"));
  for (let i = 0; i < 9; i++) side("sleep", "onRightKeyDown");
  assert.ok(card().text.includes("\u2039  End of song  \u203a"));
  assert.deepEqual(w.commands, ["shuffle 1", "repeat 1", "shuffle 0", "volume 0", "volume 8", "jump " + songId(2),
    "quality 3", "sleep 15", "sleep 30", "sleep 45", "sleep 60", "sleep -1"]);
  assert.ok(w.commands.every((command) => command.length <= 31));
  show({ ...playing, sleep: 30, sleep_left: 754 });
  assert.ok(card().text.includes("\u2039  30 min, 12:34 left  \u203a"));
  show({ ...playing, max_quality: 1, quality: 1, playing: 3 });
  w.commands.length = 0;
  side("quality", "onRightKeyDown");
  assert.deepEqual(w.commands, [], "nothing the account may not choose");
  assert.ok(card().text.includes("Lossless"), "the chip says what is heard");
  assert.equal(card().tap.quality.focusCustomSettings.upCandidate, "spot5-song4");
  assert.equal(card().tap.repeat.focusCustomSettings.rightCandidate, "spot5-song0");

  // One song left, and a focused row that goes.
  show(playing);
  card().tap.song4.onFocus();
  w.focused = "spot5-song4";
  show(playing, { ...upNext, from: "", songs: [] });
  settle();
  c = card();
  assert.ok(c.text.includes("Up next") && c.text.includes("Nothing else in the queue"));
  assert.equal(w.focused, "spot5-play", "the focus does not stay on a row that went");
  assert.equal(c.tap.quality.focusCustomSettings.upCandidate, "spot5-play");
  // A title that is not there yet, and a broken second line.
  show(playing, { ...upNext, songs: [[songId(1), "", ""], "junk", [7]] });
  assert.ok(card().text.includes("\u2026") && card().tap.song0 && !card().tap.song1);
  show({ ...playing, paused: true }, "{");
  assert.equal(api.model().queue, null);
  card();

  // An older core says nothing of the new parts: they are left out. An older worker passes one line.
  const { shuffle, repeat, quality, max_quality, playing: heard, sleep, sleep_left, ...old } = playing;
  show(old, "");
  c = card();
  assert.deepEqual(Object.keys(c.tap), ["progress", "previous", "play", "next", "volume", "stop"]);
  assert.ok(!c.text.includes("Up next") && !c.text.includes("320 kbps"));
  w.now += 1000;
  w.sandbox.__spot5Feed(wire(playing));
  assert.equal(api.model().queue, null);
  assert.ok(card().tap.sleep);

  // Sony's own list, if the custom view cannot draw.
  show(playing);
  api.ui.broken = true;
  const list = dock().getMenu();
  const items = w.render(list).props.listItems;
  assert.equal(items.map((i) => i.id).join(), "play,next,previous,stop");
  items[0].onPress();
  assert.equal(w.commands.at(-1), "pause");
}

// 2. Where the entry goes, with stand-ins for the other two.
for (const [given, want] of [
  [["sound", "mic"], "spot5,sound,mic"],
  [["nexhen", "sound"], "nexhen,spot5,sound"],
  [["nexhen", "dcord", "sound"], "nexhen,dcord,spot5,sound"],
  [["dcord", "sound"], "dcord,spot5,sound"],
  [["sound", "dcord", "nexhen"], "sound,dcord,spot5,nexhen"]
]) {
  const w = world();
  w.run(spot5.panel);
  const bar = w.cc.bar(given);
  assert.equal(idsOf(bar.props.unfilteredFunctionControls), want);
  assert.equal(idsOf(bar.props.functionControls), want);
  assert.equal(idsOf(w.cc.store(given).getState().controlBar.controls), want);
}

// 3. Customize never saves spot5.
{
  const w = world();
  w.run(spot5.panel);
  const store = w.cc.store(["sound"], { isCustomFCScreen: true });
  assert.equal(idsOf(store.getState().controlBar.controls), "sound");
  const bar = w.cc.bar(["spot5", "sound"], { isCustomFCScreen: true, visibleControls: ["spot5", "sound"], customControls: [{ id: "spot5" }] });
  for (const key of ["unfilteredFunctionControls", "functionControls", "customControls"]) assert.ok(!idsOf(bar.props[key]).includes("spot5"), key);
  assert.equal(bar.props.visibleControls.join(), "sound");
  assert.equal(idsOf(w.cc.bar(["sound"]).props.functionControls), "sound", "while Customize is open nothing is added");
  w.cc.bar(["sound"], { isCustomFCScreen: false });
  assert.equal(idsOf(w.cc.bar(["sound"]).props.functionControls), "spot5,sound");
}

// 4. Alone and without a patched store, the selection is carried through the bar's functions.
{
  const w = world();
  w.run(spot5.panel);
  const calls = [];
  const first = w.cc.bar(["sound"], { selectFunctionControl: (a) => calls.push(a), deselectFunctionControl() {} });
  first.props.selectFunctionControl("spot5");
  assert.deepEqual(calls, ["spot5"]);
  assert.equal(w.cc.bar(["sound"]).props.selectedFunctionControl.id, "spot5");
}

// 5. Dcord's real menu in the same runtime, loaded before or after.
if (!dcord) console.log(`SKIP: Dcord's scripts are not at ${dcordDir}`);
else for (const [order, scripts] of [["Dcord first", [dcord, spot5]], ["Spot5 first", [spot5, dcord]]]) {
  const fresh = () => {
    const w = world();
    scripts.forEach((s) => w.run(s.panel));
    assert.ok(w.sandbox.__dcordPanelInstalled && w.sandbox.__spot5PanelInstalled, order);
    w.cc.sniff();
    return w;
  };
  for (const [given, want] of [[["sound"], "dcord,spot5,sound"], [["nexhen", "sound"], "nexhen,dcord,spot5,sound"]]) {
    const w = fresh();
    const bar = w.cc.bar(given);
    assert.equal(idsOf(bar.props.unfilteredFunctionControls), want, order);
    assert.equal(idsOf(bar.props.functionControls), want, order);
    // A bar that hands the patched list on gets nothing twice.
    assert.equal(idsOf(w.cc.bar(given, { functionControls: bar.props.functionControls }).props.functionControls), want, order);
    const store = w.cc.store(given);
    assert.equal(idsOf(store.getState().controlBar.controls), want, order);
    assert.equal(store.getState(), store.getState(), "one object for one state");
    // Both still draw their dock buttons, on Control Center's own button.
    for (const id of ["dcord", "spot5"]) {
      const out = w.render(w.jsx(bar.props.functionControls.find((c) => c.id === id).Component, {}), id);
      assert.equal(out.props.label.toLowerCase(), id, order);
      assert.equal(typeof out.props.getMenu, "function");
    }
  }
  {
    const w = fresh();
    const store = w.cc.store(["sound"], { isCustomFCScreen: true });
    assert.equal(idsOf(store.getState().controlBar.controls), "sound", order);
    const bar = w.cc.bar(["dcord", "spot5", "sound"], { isCustomFCScreen: true, visibleControls: ["dcord", "spot5", "sound"] });
    assert.equal(idsOf(bar.props.functionControls), "sound", order);
    assert.equal(bar.props.visibleControls.join(), "sound", order);
  }
  // No patched store: the bar passes its functions down, level after level. Nothing may call itself.
  {
    const w = fresh();
    const calls = [];
    const select = (a) => calls.push(a), deselect = () => calls.push("off");
    const down = (from) => w.cc.bar(["sound"], { selectFunctionControl: from.selectFunctionControl, deselectFunctionControl: from.deselectFunctionControl }).props;
    const levels = [];
    for (let turn = 0; turn < 3; turn++) {
      let props = { selectFunctionControl: select, deselectFunctionControl: deselect };
      for (let i = 0; i < 4; i++) levels.push((props = down(props)));
    }
    for (const props of levels) {
      calls.length = 0;
      props.selectFunctionControl("dcord");
      props.deselectFunctionControl();
      assert.deepEqual(calls, ["dcord", "off"], order);
    }
    levels.at(-1).selectFunctionControl("dcord");
    assert.equal(w.cc.bar(["sound"]).props.selectedFunctionControl.id, "dcord", "Dcord's own fallback still works");
  }
}
// Spot5 alone for a while, with its functions on the bar, and then Dcord arrives.
if (dcord) {
  const w = world();
  w.run(spot5.panel);
  const calls = [];
  const select = (a) => calls.push(a);
  const bar = (fn) => w.cc.bar(["sound"], { selectFunctionControl: fn }).props.selectFunctionControl;
  const early = bar(select);
  w.run(dcord.panel);
  const stale = bar(early), now = bar(select), after = bar(now);
  for (const fn of [early, stale, now, after]) {
    calls.length = 0;
    fn("sound");
    assert.deepEqual(calls, ["sound"]);
  }
}

// 6. Both capture hooks armed at once, either way round.
if (dcord) for (const scripts of [[dcord, spot5], [spot5, dcord]]) {
  const w = world();
  w.run("var nativeCall = Function.prototype.call;");
  scripts.forEach((s) => w.run(s.capture));
  w.run("var req = function () {}; req.c = {}; req.m = {}; var m = { exports: {} }; (function () {}).call(null, m, m.exports, req);");
  assert.ok(w.sandbox.__dcordRequire === w.sandbox.req && w.sandbox.__spot5Require === w.sandbox.req, "both hold require");
  w.run("(function () {}).call(null)");
  assert.equal(w.run("Function.prototype.call === nativeCall"), true, "Function.prototype.call is the runtime's own again");
}
// One gives up while the other's hook lies on top: it steps out when it is uncovered.
if (dcord) {
  const w = world();
  w.run("var nativeCall = Function.prototype.call;");
  w.run(spot5.capture);
  w.run("(function () {}).call(null)"); // so Spot5's counts one more, and gives up first
  w.run(dcord.capture);
  w.run("for (var i = 0; i < 6100; i++) (function () {}).call(null);");
  assert.equal(w.run("Function.prototype.call === nativeCall"), true);
}

console.log("PASS: capture, feed, the five states, presses, seek, the menu and its old cores, entry order, Customize" + (dcord ? ", and beside Dcord in both orders" : ""));
