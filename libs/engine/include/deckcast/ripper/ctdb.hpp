// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The lookup of a disc in the CUETools database (CTDB). The checksums and the check of a rip are in
/// core (deckcast/cd/ctdb.hpp).

#include <deckcast/base/result.hpp>
#include <deckcast/cd/ctdb.hpp>
#include <deckcast/net/http.hpp>

namespace dc::ripper {

/// Looks up the disc. A disc that the database does not have gives found == false and is not a
/// failure. It fails with io when the server does not answer or gives an error status, and with
/// parse for an answer that is not CTDB XML.
[[nodiscard]] Result<cd::CtdbData> fetch_ctdb(net::HttpClient& http, const cd::Toc& toc);

}  // namespace dc::ripper
