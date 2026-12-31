// spot5 - The user's own page: who is listening, and what they listened to lately.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>

#include "screens/screen.hpp"

namespace screens
{

std::unique_ptr<Screen> make_profile(Context &context);

} // namespace screens
