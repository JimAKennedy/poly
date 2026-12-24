// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#include "poly/groove_spec.h"

namespace poly {

// maxLanes and maxPeriod are kMaxLanes and kMaxSteps, and the pulses are the values
// the plug-in's Subdivision parameter takes. tests/groove_spec_tests.cpp fails when
// any of them disagree.
std::string_view grooveSpecCapabilities() {
    return R"({
  "capabilitiesVersion": 1,
  "operators": ["euclid", "residue", "cells", "fixed", "union", "intersect", "complement", "rotate", "ref"],
  "accent": true,
  "maxLanes": 8,
  "maxPeriod": 64,
  "pulses": ["1/1", "1/2", "1/4", "1/8", "1/16"]
})";
}

} // namespace poly
