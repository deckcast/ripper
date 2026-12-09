// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <gtest/gtest.h>

#include "deckcast/ripper/ctdb.hpp"

namespace dc::ripper {
namespace {

/// The answer of the CTDB server for the six-track example disc of the MusicBrainz documentation.
constexpr const char* kAnswer =
    R"(<ctdb xmlns="http://db.cuetools.net/ns/mmd-1.0#" xmlns:ext="http://db.cuetools.net/ns/ext-1.0#">
 <entry confidence="1" crc32="b5c5fa8d" hasparity="http://p.cuetools.net/2939607" id="2939607" npar="8" stride="5880" syndrome="nfsnd6O58mHhWGIV4e34Hw==" toc="0:15213:32164:46442:63264:80339:95312" trackcrcs="3298fe20 3dc1e331 1b4e5c2f c53aed1d 42680a2c f3d1d397" />
 <metadata />
</ctdb>)";

/// Makes a TOC with tracks at the starts and a lead-out.
cd::Toc make_toc(const std::vector<std::int32_t>& starts, std::int32_t leadout) {
    cd::Toc toc;
    int number = 1;
    for (const auto lba : starts) {
        cd::TocTrack t;
        t.number = number++;
        t.lba = lba;
        toc.tracks.push_back(t);
    }
    toc.leadout = leadout;
    return toc;
}

/// An HTTP client that gives one prepared response.
class FakeHttp final : public net::HttpClient {
public:
    /// Gives the prepared response and keeps the URL.
    Result<net::HttpResponse> send(const net::HttpRequest& request) override {
        url = request.url;
        return response;
    }
    net::HttpResponse response;
    std::string url;
};

/// Checks a found disc, a disc that is not in the database and a server error.
TEST(Ctdb, FetchFoundMissingAndError) {
    const auto toc = make_toc({0, 15213, 32164, 46442, 63264, 80339}, 95312);
    FakeHttp http;
    http.response.status = 200;
    http.response.body = kAnswer;
    auto found = fetch_ctdb(http, toc);
    ASSERT_TRUE(found.ok());
    EXPECT_TRUE(found.value().found);
    EXPECT_NE(http.url.find("toc=0:15213:32164:46442:63264:80339:95312"), std::string::npos);
    http.response.status = 404;
    http.response.body = "Not Found";
    auto missing = fetch_ctdb(http, toc);
    ASSERT_TRUE(missing.ok());
    EXPECT_FALSE(missing.value().found);
    http.response.status = 503;
    EXPECT_EQ(fetch_ctdb(http, toc).error().code, ErrorCode::io);
}

}  // namespace
}  // namespace dc::ripper
