// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/ripper/ctdb.hpp"

#include <string>

namespace dc::ripper {

/// Sends the lookup and reads the answer. HTTP 404 means that the database does not have the disc.
Result<cd::CtdbData> fetch_ctdb(net::HttpClient& http, const cd::Toc& toc) {
    net::HttpRequest request;
    request.url = cd::ctdb_lookup_url(toc);
    auto response = http.send(request);
    if (!response.ok()) {
        return response.error();
    }
    const auto& r = response.value();
    if (r.status == 404) {
        return cd::CtdbData{};
    }
    if (r.status != 200) {
        return fail(ErrorCode::io, "The CTDB server gave HTTP status " + std::to_string(r.status));
    }
    return cd::parse_ctdb_response(r.body);
}

}  // namespace dc::ripper
