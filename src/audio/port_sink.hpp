// spot5 - The app's own sound port: heard only while Spot5 is in front.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <string>

#include "audio/sink.hpp"

// nullptr and `error` (a message for the user) if the port cannot be opened.
std::unique_ptr<AudioSink> open_port_sink(std::string &error);
