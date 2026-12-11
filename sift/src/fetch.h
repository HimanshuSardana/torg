#pragma once

#include <optional>
#include <string>
#include <vector>

#include "db.h"

struct FetchedFeed {
    std::string title;
    std::vector<Post> posts;
};

namespace fetch {

// HTTP GET of url with redirects; throws on transport or non-2xx status.
// effective_url, when given, receives the URL the redirects ended on.
std::string download(const std::string& url, std::string* effective_url = nullptr);

// Parses RSS 2.0 / RSS 1.0 / Atom markup.
FetchedFeed parse(const std::string& xml);

// Parses the date formats feeds use; empty when none match.
std::optional<long long> parseTime(const std::string& raw);

FetchedFeed feed(const std::string& url);

}  // namespace fetch
