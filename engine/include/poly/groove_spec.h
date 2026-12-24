// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include <string_view>

// Playing groove-spec documents (https://github.com/JimAKennedy/groove-spec).
//
// Everything here allocates. Never call it from the audio thread: load on another
// thread and hand the finished groove over, as every other edit does.
// scripts/check-realtime-safety.sh enforces this for the render path.
namespace poly {

// What Poly can play, as a groove-spec capability declaration in its JSON form. It
// is the only statement of it: the loader checks documents against this, and
// docs/groove-spec-parameters.md explains it.
std::string_view grooveSpecCapabilities();

} // namespace poly
