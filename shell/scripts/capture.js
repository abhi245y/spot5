// SPDX-License-Identifier: GPL-3.0-or-later
// From Dcord's control-center/scripts/capture.js (same author), with Spot5's own names.
// Captures Webpack require (Hermes) or Haul loader in NPXS40003 (Control Center)
// without touching the globals of nexHEN or Dcord.
(function (g) {
  function say(text) {
    g.__spot5Capture = text;
    try {
      if (g.console && g.console.log) g.console.log("[spot5] capture: " + text);
      else if (typeof g.nativeLoggingHook === "function")
        g.nativeLoggingHook("[spot5] capture: " + text, 1);
    } catch (e) {}
  }

  var hermes = typeof g.HermesInternal !== "undefined";
  if (g.__spot5Require || g.__spot5Capturing) {
    say("skipped (" + (g.__spot5Require ? "already held" : "in progress") + ")");
    return;
  }

  var proto = g.Function && g.Function.prototype;
  var original = proto && proto.call;
  if (typeof original !== "function") {
    say("impossible: Function.prototype.call is " + typeof original);
    return;
  }

  var limit = 6000;
  var calls = 0;

  function release(reason) {
    g.__spot5Capturing = false;
    if (proto.call === hook) proto.call = original;
    say(reason + " after " + calls + " call(s)");
  }

  function hook() {
    // Done, but another script's hook lay on top and put this one back: only pass through,
    // and step out once on top.
    if (!g.__spot5Capturing) {
      if (proto.call === hook) proto.call = original;
      return original.apply(this, arguments);
    }
    calls++;
    if (!hermes && typeof g.__haul_application !== "undefined") {
      release("haul detected");
      return original.apply(this, arguments);
    }
    if (arguments.length === 4) {
      var mod = arguments[1];
      var exp = arguments[2];
      var req = arguments[3];
      if (typeof req === "function" && mod && typeof mod === "object" &&
          mod.exports === exp && req.c && req.m) {
        g.__spot5Require = req;
        release("captured webpack require");
      }
    }
    if (calls >= limit && g.__spot5Capturing) {
      release("gave up");
    }
    return original.apply(this, arguments);
  }

  g.__spot5Capturing = true;
  proto.call = hook;
  if (proto.call !== hook) {
    g.__spot5Capturing = false;
    say("could not hook Function.prototype.call");
  } else {
    say("armed on " + (hermes ? "Hermes" : "non-Hermes"));
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
