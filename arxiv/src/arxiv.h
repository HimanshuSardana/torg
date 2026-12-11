#pragma once

#include <cstddef>
#include <string>
#include <vector>

struct Paper {
    std::string id;      // versionless, e.g. 2103.12345 or cs/0501001
    std::string title;
    std::string abstract;
    std::vector<std::string> authors;
    std::string published;  // YYYY-MM-DD
    std::string updated;    // YYYY-MM-DD
    std::vector<std::string> categories;
    std::string comment;
    std::string doi;
    std::string absUrl;
    std::string pdfUrl;
};

enum class SortBy { Relevance, LastUpdated, SubmittedDate };

namespace arxiv {

std::vector<Paper> parse(const std::string& xml);
std::vector<Paper> search(const std::string& query, int start, int maxResults, SortBy sortBy);
std::string buildQueryUrl(const std::string& query, int start, int maxResults, SortBy sortBy);
std::string urlEncode(const std::string& s);

// Downloads pdfUrl to dest; throws on transport, non-2xx, or non-PDF body.
void downloadPdf(const std::string& pdfUrl, const std::string& dest);

std::string fileNameFor(const Paper& paper);

}  // namespace arxiv
