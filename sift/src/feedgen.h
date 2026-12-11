#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "fetch.h"

namespace feedgen {

using Progress = std::function<void(const std::string&)>;

// Title, author and date read off one article page.
struct Meta {
    std::string title;
    std::string author;
    std::optional<long long> date;
};

Meta meta(const std::string& html);

// Feed URLs advertised by <link rel="alternate"> in a page.
std::vector<std::string> advertised(const std::string& html, const std::string& base_url);

// Article URLs linked from a listing page, best-first and deduped.
std::vector<std::string> candidates(const std::string& html, const std::string& base_url);

// Reads each linked article to build a feed for a site that has none.
FetchedFeed generate(const std::string& url, const std::string& html, const Progress& progress);
FetchedFeed generate(const std::string& url, const Progress& progress);

}  // namespace feedgen
