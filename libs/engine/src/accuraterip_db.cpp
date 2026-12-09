// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/ripper/accuraterip_db.hpp"

#include <cstdint>
#include <span>
#include <string>

namespace dc::ripper {

/// Sends a GET for the URL of the disc and reads the body.
Result<AccurateRipData> fetch_accuraterip(net::HttpClient& http, const cd::AccurateRipId& id) {
    net::HttpRequest request;
    request.url = id.url();
    auto response = http.send(request);
    if (!response.ok()) {
        return response.error();
    }
    AccurateRipData data;
    const auto& r = response.value();
    if (r.status == 404) {
        return data;
    }
    if (r.status != 200) {
        return fail(ErrorCode::io, "The AccurateRip server gave HTTP status " + std::to_string(r.status));
    }
    const std::span<const std::uint8_t> bytes(reinterpret_cast<const std::uint8_t*>(r.body.data()), r.body.size());
    auto entries = cd::parse_accuraterip(bytes);
    if (!entries.ok()) {
        return entries.error();
    }
    data.entries = std::move(entries).value();
    data.found = !data.entries.empty();
    return data;
}

}  // namespace dc::ripper
