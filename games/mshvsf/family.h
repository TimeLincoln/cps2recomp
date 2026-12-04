// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy
//
// Marvel Super Heroes vs. Street Fighter as one of the games built from its sources (src/): what is its own. The places
// its sources name are its own, so there is no list of them (src/places.h).
#pragma once

#include <array>
#include <cstdint>

namespace mshvsf::family {

struct Place {
    uint32_t mshvsf, here;
};
inline constexpr std::array<Place, 0> kPlaces = {};

} // namespace mshvsf::family
