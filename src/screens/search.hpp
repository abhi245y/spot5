// spot5 - The Search tab: a field, the kit's keyboard and what was found.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>

#include "screens/screen.hpp"

namespace screens
{

std::unique_ptr<Screen> make_search(Context &context);
// The keyboard is open: Triangle types a space, L1 / R1 do not switch tabs.
bool search_typing(const Screen &search);
// Circle has something to do here (close the keyboard, leave the results).
bool search_uses_back(const Screen &search);

} // namespace screens
