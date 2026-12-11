#include "arxiv.h"

#include <curl/curl.h>
#include <libxml/parser.h>
#include <libxml/tree.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <sstream>
#include <stdexcept>

namespace {

std::string trim(const std::string& s) {
    auto ws = [](unsigned char c) { return std::isspace(c) != 0; };
    auto b = std::find_if_not(s.begin(), s.end(), ws);
    auto e = std::find_if_not(s.rbegin(), s.rend(), ws).base();
    return b < e ? std::string(b, e) : std::string();
}

std::string collapse(const std::string& s) {
    std::string out;
    bool ws = false;
    for (char c : s) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            ws = true;
        } else {
            if (ws && !out.empty())
                out += ' ';
            ws = false;
            out += c;
        }
    }
    return out;
}

std::string nodeText(xmlNode* node) {
    std::string out;
    for (xmlNode* c = node->children; c; c = c->next) {
        if (c->type == XML_TEXT_NODE && c->content) {
            out += reinterpret_cast<const char*>(c->content);
        } else if (c->type == XML_ELEMENT_NODE) {
            out += nodeText(c);
        }
    }
    return collapse(out);
}

std::string attr(xmlNode* node, const char* name) {
    xmlChar* v = xmlGetProp(node, reinterpret_cast<const xmlChar*>(name));
    if (!v)
        return {};
    std::string s = reinterpret_cast<const char*>(v);
    xmlFree(v);
    return s;
}

bool named(xmlNode* n, const char* name) {
    return n->type == XML_ELEMENT_NODE && n->name &&
           std::string(reinterpret_cast<const char*>(n->name)) == name;
}

std::string versionless(const std::string& idUrl) {
    std::string id = idUrl;
    if (auto pos = id.find("/abs/"); pos != std::string::npos)
        id = id.substr(pos + 5);
    if (auto pos = id.rfind('v'); pos != std::string::npos && pos + 1 < id.size() &&
        std::all_of(id.begin() + static_cast<long>(pos) + 1, id.end(),
                    [](unsigned char c) { return std::isdigit(c) != 0; }) &&
        pos > 0 && std::isdigit(static_cast<unsigned char>(id[pos - 1])))
        id.resize(pos);
    return id;
}

size_t writeString(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* out = static_cast<std::string*>(userdata);
    out->append(static_cast<char*>(ptr), size * nmemb);
    return size * nmemb;
}

std::string httpGet(const std::string& url, long maxBytes = 16 * 1024 * 1024) {
    CURL* curl = curl_easy_init();
    if (!curl)
        throw std::runtime_error("curl init failed");
    std::string body;
    curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "User-Agent: arxiv-tui/1.0 (ncurses arxiv client)");
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeString);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    CURLcode rc = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    if (rc != CURLE_OK)
        throw std::runtime_error(std::string("request failed: ") + curl_easy_strerror(rc));
    if (code < 200 || code >= 300)
        throw std::runtime_error("HTTP " + std::to_string(code) + " for " + url);
    if (static_cast<long>(body.size()) > maxBytes)
        throw std::runtime_error("response too large (" + std::to_string(body.size()) + " bytes)");
    return body;
}

const char* sortName(SortBy s) {
    switch (s) {
        case SortBy::LastUpdated: return "lastUpdatedDate";
        case SortBy::SubmittedDate: return "submittedDate";
        case SortBy::Relevance: return "relevance";
    }
    return "relevance";
}

bool isFieldPrefix(const std::string& tok) {
    for (const char* p : {"all:", "ti:", "au:", "abs:", "co:", "jr:", "cat:", "rn:", "id:"})
        if (tok.rfind(p, 0) == 0)
            return true;
    return false;
}

bool isExplicit(const std::string& query) {
    std::istringstream in(query);
    std::string tok;
    while (in >> tok) {
        if (isFieldPrefix(tok) || tok == "AND" || tok == "OR" || tok == "NOT")
            return true;
    }
    return false;
}

}  // namespace

namespace arxiv {

std::string urlEncode(const std::string& s) {
    std::string out;
    char buf[4];
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == ':')
            out += static_cast<char>(c);
        else if (c == ' ')
            out += '+';
        else {
            std::snprintf(buf, sizeof(buf), "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

std::string buildQueryUrl(const std::string& query, int start, int maxResults, SortBy sortBy) {
    std::string tail = "&start=" + std::to_string(start) +
                       "&max_results=" + std::to_string(maxResults) +
                       "&sortBy=" + sortName(sortBy) + "&sortOrder=descending";
    if (!isExplicit(query)) {
        std::string phrase = trim(query);
        if (phrase.empty())
            phrase = "*";
        return "https://export.arxiv.org/api/query?search_query=all:" + urlEncode('"' + phrase + '"') + tail;
    }
    std::istringstream in(query);
    std::string tok, expr;
    bool first = true;
    bool prevOperator = true;
    while (in >> tok) {
        const bool op = tok == "AND" || tok == "OR" || tok == "NOT";
        std::string term;
        if (op)
            term = tok;
        else if (isFieldPrefix(tok)) {
            auto colon = tok.find(':');
            term = tok.substr(0, colon + 1) + urlEncode(tok.substr(colon + 1));
        } else
            term = "all:" + urlEncode(tok);
        if (!first && !prevOperator && !op)
            expr += "+AND+";
        else if (!first && op)
            expr += "+";
        expr += term;
        first = false;
        prevOperator = op;
    }
    if (expr.empty())
        expr = "all:%2A";
    return "https://export.arxiv.org/api/query?search_query=" + expr + tail;
}

std::vector<Paper> parse(const std::string& xml) {
    xmlDoc* doc = xmlReadMemory(xml.data(), static_cast<int>(xml.size()), nullptr, nullptr,
                                XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
    if (!doc)
        throw std::runtime_error("could not parse arXiv response");
    std::vector<Paper> papers;
    xmlNode* root = xmlDocGetRootElement(doc);
    for (xmlNode* e = root ? root->children : nullptr; e; e = e->next) {
        if (!named(e, "entry"))
            continue;
        Paper p;
        for (xmlNode* c = e->children; c; c = c->next) {
            if (c->type != XML_ELEMENT_NODE || !c->name)
                continue;
            std::string name = reinterpret_cast<const char*>(c->name);
            if (name == "id") {
                std::string url = nodeText(c);
                p.absUrl = url;
                p.id = versionless(url);
            } else if (name == "title") {
                p.title = nodeText(c);
            } else if (name == "summary") {
                p.abstract = nodeText(c);
            } else if (name == "published") {
                p.published = nodeText(c).substr(0, 10);
            } else if (name == "updated") {
                p.updated = nodeText(c).substr(0, 10);
            } else if (name == "author") {
                for (xmlNode* a = c->children; a; a = a->next)
                    if (named(a, "name")) {
                        std::string author = nodeText(a);
                        if (!author.empty())
                            p.authors.push_back(author);
                    }
            } else if (name == "category") {
                std::string term = attr(c, "term");
                if (!term.empty() && std::find(p.categories.begin(), p.categories.end(), term) == p.categories.end())
                    p.categories.push_back(term);
            } else if (name == "comment") {
                p.comment = nodeText(c);
            } else if (name == "doi") {
                p.doi = nodeText(c);
            } else if (name == "link") {
                std::string rel = attr(c, "rel");
                std::string type = attr(c, "type");
                std::string href = attr(c, "href");
                if (href.empty())
                    continue;
                if (attr(c, "title") == "pdf" || type == "application/pdf")
                    p.pdfUrl = href;
                else if ((rel.empty() || rel == "alternate") && p.absUrl.empty())
                    p.absUrl = href;
            }
        }
        if (p.id.empty())
            continue;
        if (p.absUrl.empty())
            p.absUrl = "https://arxiv.org/abs/" + p.id;
        if (p.pdfUrl.empty())
            p.pdfUrl = "https://arxiv.org/pdf/" + p.id;
        papers.push_back(std::move(p));
    }
    xmlFreeDoc(doc);
    return papers;
}

std::vector<Paper> search(const std::string& query, int start, int maxResults, SortBy sortBy) {
    auto papers = parse(httpGet(buildQueryUrl(query, start, maxResults, sortBy)));
    if (!papers.empty() || isExplicit(query))
        return papers;
    // A plain phrase can miss (word order, stop words); retry as any-term.
    std::istringstream in(query);
    std::string tok, expr;
    while (in >> tok) {
        if (!expr.empty())
            expr += "+OR+";
        expr += "all:" + urlEncode(tok);
    }
    if (expr.empty())
        return papers;
    std::string url = "https://export.arxiv.org/api/query?search_query=" + expr +
                      "&start=" + std::to_string(start) +
                      "&max_results=" + std::to_string(maxResults) +
                      "&sortBy=" + sortName(sortBy) + "&sortOrder=descending";
    return parse(httpGet(url));
}

void downloadPdf(const std::string& pdfUrl, const std::string& dest) {
    std::filesystem::path path(dest);
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path());
    std::string tmp = dest + ".part";
    CURL* curl = curl_easy_init();
    if (!curl)
        throw std::runtime_error("curl init failed");
    std::FILE* fp = std::fopen(tmp.c_str(), "wb");
    if (!fp)
        throw std::runtime_error("cannot open " + tmp);
    curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "User-Agent: arxiv-tui/1.0 (ncurses arxiv client)");
    curl_easy_setopt(curl, CURLOPT_URL, pdfUrl.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, fp);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 300L);
    CURLcode rc = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    std::fclose(fp);
    if (rc != CURLE_OK || code < 200 || code >= 300) {
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        throw std::runtime_error(rc != CURLE_OK ? std::string("download failed: ") + curl_easy_strerror(rc)
                                                : "HTTP " + std::to_string(code));
    }
    std::FILE* check = std::fopen(tmp.c_str(), "rb");
    char magic[4] = {};
    bool ok = check && std::fread(magic, 1, 4, check) == 4 && std::string(magic, 4) == "%PDF";
    if (check)
        std::fclose(check);
    if (!ok) {
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        throw std::runtime_error("response is not a PDF");
    }
    std::error_code ec;
    std::filesystem::rename(tmp, dest, ec);
    if (ec)
        throw std::runtime_error("cannot save to " + dest + ": " + ec.message());
}

std::string fileNameFor(const Paper& paper) {
    std::string slug;
    for (char c : paper.title) {
        if (std::isalnum(static_cast<unsigned char>(c)))
            slug += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        else if ((c == ' ' || c == '-' || c == '_') && !slug.empty() && slug.back() != '-')
            slug += '-';
        if (slug.size() >= 40)
            break;
    }
    while (!slug.empty() && slug.back() == '-')
        slug.pop_back();
    std::string id = paper.id;
    std::replace(id.begin(), id.end(), '/', '_');
    return slug.empty() ? id + ".pdf" : id + "_" + slug + ".pdf";
}

}  // namespace arxiv
