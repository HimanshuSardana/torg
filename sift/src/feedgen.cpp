#include "feedgen.h"

#include <libxml/HTMLparser.h>
#include <libxml/tree.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "scrape.h"

namespace {

constexpr size_t kMaxPosts = 20;
constexpr size_t kMinAnchorText = 12;

struct DocFree {
    void operator()(xmlDoc* d) const { xmlFreeDoc(d); }
};

std::string trim(const std::string& s) {
    auto ws = [](unsigned char c) { return std::isspace(c) != 0; };
    auto b = std::find_if_not(s.begin(), s.end(), ws);
    auto e = std::find_if_not(s.rbegin(), s.rend(), ws).base();
    return b < e ? std::string(b, e) : std::string();
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool startsWith(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

std::string name(const xmlNode* n) {
    if (!n || n->type != XML_ELEMENT_NODE || !n->name) return {};
    return lower(reinterpret_cast<const char*>(n->name));
}

std::string textOf(const xmlNode* n) {
    if (!n) return {};
    xmlChar* t = xmlNodeGetContent(const_cast<xmlNode*>(n));
    std::string out = t ? reinterpret_cast<const char*>(t) : "";
    if (t) xmlFree(t);
    return trim(out);
}

std::string prop(const xmlNode* n, const char* key) {
    xmlChar* v = xmlGetProp(const_cast<xmlNode*>(n), BAD_CAST key);
    std::string out = v ? reinterpret_cast<const char*>(v) : "";
    if (v) xmlFree(v);
    return trim(out);
}

std::string originOf(const std::string& url) {
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos) return {};
    const size_t slash = url.find('/', scheme + 3);
    return slash == std::string::npos ? url : url.substr(0, slash);
}

std::string hostOf(const std::string& url) {
    std::string host = originOf(url);
    const size_t scheme = host.find("://");
    if (scheme != std::string::npos) host = host.substr(scheme + 3);
    const size_t colon = host.find(':');
    if (colon != std::string::npos) host = host.substr(0, colon);
    if (startsWith(host, "www.")) host = host.substr(4);
    return lower(host);
}

std::string resolveUrl(const std::string& base, const std::string& href) {
    if (href.empty()) return {};
    if (startsWith(href, "http://") || startsWith(href, "https://")) return href;
    const std::string origin = originOf(base);
    if (startsWith(href, "//")) {
        const size_t scheme = base.find("://");
        return scheme == std::string::npos ? "https:" + href
                                           : base.substr(0, scheme) + ":" + href;
    }
    if (href[0] == '/') return origin + href;
    std::string dir = base.substr(0, base.find_first_of("?#"));
    const size_t slash = dir.rfind('/');
    dir = slash == std::string::npos ? origin + "/" : dir.substr(0, slash + 1);
    return dir + href;
}

// Path without query, fragment or trailing slash, for comparing and deduping.
std::string pathOf(const std::string& url) {
    std::string path = url;
    if (const size_t scheme = path.find("://"); scheme != std::string::npos) {
        if (const size_t slash = path.find('/', scheme + 3); slash != std::string::npos)
            path = path.substr(slash);
        else
            path = "/";
    }
    path = path.substr(0, path.find_first_of("?#"));
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    return path;
}

bool hasAssetExtension(const std::string& path) {
    static const char* const kExt[] = {".png", ".jpg", ".jpeg", ".gif", ".svg", ".webp", ".ico",
                                       ".css", ".js",  ".json", ".xml", ".pdf",  ".zip",
                                       ".mp3", ".mp4", ".gz",   ".woff", ".woff2"};
    const std::string lower_path = lower(path);
    for (const char* e : kExt)
        if (lower_path.size() > std::strlen(e) &&
            lower_path.compare(lower_path.size() - std::strlen(e), std::strlen(e), e) == 0)
            return true;
    return false;
}

bool isChromePath(const std::string& path) {
    static const char* const kSegments[] = {
        "/tag/",   "/tags/",       "/category/", "/categories/", "/author/",   "/authors/",
        "/page/",  "/search",      "/login",     "/signup",      "/signin",    "/about",
        "/contact", "/privacy",    "/terms",     "/cookies",     "/feed",      "/rss",
        "/atom",   "/sitemap",     "/wp-admin",  "/wp-login",    "/cart",      "/account",
    };
    const std::string p = lower(path);
    for (const char* s : kSegments)
        if (p.find(s) != std::string::npos) return true;
    return false;
}

std::unique_ptr<xmlDoc, DocFree> parseHtml(const std::string& html) {
    return std::unique_ptr<xmlDoc, DocFree>(htmlReadMemory(
        html.c_str(), static_cast<int>(html.size()), nullptr, "utf-8",
        HTML_PARSE_RECOVER | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING | HTML_PARSE_NONET));
}

// Walks the document, reporting each element with its nesting depth.
struct Walker {
    std::vector<std::pair<xmlNode*, bool>> stack;  // node, inside <article>

    template <typename Fn>
    void walk(xmlNode* root, Fn&& fn) {
        for (xmlNode* n = root; n; n = n->next) {
            if (n->type != XML_ELEMENT_NODE) continue;
            const bool article = name(n) == "article" || inArticle();
            stack.emplace_back(n, article);
            fn(n, article);
            walk(n->children, fn);
            stack.pop_back();
        }
    }

    bool inArticle() const { return !stack.empty() && stack.back().second; }
};

std::optional<long long> jsonDate(const std::string& html) {
    static const char* const kKeys[] = {"datePublished", "published_date", "publishedAt",
                                        "date_published"};
    for (const char* key : kKeys) {
        size_t at = html.find(key);
        while (at != std::string::npos) {
            const size_t colon = html.find(':', at);
            const size_t quote = colon == std::string::npos ? std::string::npos : html.find('"', colon);
            const size_t end = quote == std::string::npos ? std::string::npos : html.find('"', quote + 1);
            if (end != std::string::npos && end > quote + 1) {
                if (auto t = fetch::parseTime(html.substr(quote + 1, end - quote - 1))) return t;
            }
            at = html.find(key, at + 1);
        }
    }
    return std::nullopt;
}

const char* const kMonths[] = {"january", "february", "march",     "april",   "may",      "june",
                               "july",    "august",   "september", "october", "november", "december"};

std::optional<long long> monthNameDate(const std::string& text) {
    const std::string s = lower(text);

    // Reads "<month> <day>, <year>" starting at at, month already matched.
    auto parse_at = [&](size_t at, size_t month_len, int month) -> std::optional<long long> {
        size_t i = at + month_len;
        while (i < s.size() && (s[i] == ' ' || s[i] == '.')) ++i;
        const size_t day_start = i;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
        if (i == day_start) return std::nullopt;
        const std::string day = s.substr(day_start, i - day_start);
        while (i < s.size() && (s[i] == ',' || s[i] == ' ')) ++i;
        const size_t year_start = i;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
        const std::string year = s.substr(year_start, i - year_start);
        if (year.size() != 4) return std::nullopt;

        const std::string month_name = kMonths[month];
        return fetch::parseTime(day + " " + month_name.substr(0, 3) + " " + year);
    };

    for (int m = 0; m < 12; ++m) {
        const std::string full = kMonths[m];
        for (size_t at = s.find(full); at != std::string::npos; at = s.find(full, at + 1))
            if (auto t = parse_at(at, full.size(), m)) return t;

        const std::string abbr = full.substr(0, 3);
        for (size_t at = s.find(abbr); at != std::string::npos; at = s.find(abbr, at + 1)) {
            if (at + 3 < s.size() && std::isalpha(static_cast<unsigned char>(s[at + 3]))) continue;
            if (auto t = parse_at(at, 3, m)) return t;
        }
    }
    return std::nullopt;
}

std::optional<long long> dateInText(const std::string& text) {
    if (auto t = monthNameDate(text)) return t;
    for (size_t i = 0; i + 10 <= text.size(); ++i) {
        const std::string_view window(text.data() + i, 10);
        const bool iso = std::isdigit(static_cast<unsigned char>(window[0])) &&
                         std::isdigit(static_cast<unsigned char>(window[1])) &&
                         std::isdigit(static_cast<unsigned char>(window[2])) &&
                         std::isdigit(static_cast<unsigned char>(window[3])) && window[4] == '-' &&
                         std::isdigit(static_cast<unsigned char>(window[5])) &&
                         std::isdigit(static_cast<unsigned char>(window[6])) && window[7] == '-' &&
                         std::isdigit(static_cast<unsigned char>(window[8])) &&
                         std::isdigit(static_cast<unsigned char>(window[9]));
        if (!iso) continue;
        if (auto t = fetch::parseTime(std::string(window))) return t;
    }
    return std::nullopt;
}

// Article headers usually read "<title> <author> | <date> | <n> min read"; the
// author is the field just before the date, once the title is off the front.
std::string authorFromHeader(const std::string& text, const std::string& title) {
    static const char* const kSeparators[] = {"|", "\u2022", "\u00b7", "\u2014", "\u2013", " - "};

    std::string head = text;
    if (!title.empty()) {
        const size_t at = head.find(title);
        if (at != std::string::npos) head.erase(at, title.size());
    }

    std::vector<std::string> fields;
    std::string field;
    for (size_t i = 0; i < head.size();) {
        const std::string rest = head.substr(i);
        const char* matched = nullptr;
        for (const char* sep : kSeparators)
            if (rest.rfind(sep, 0) == 0) {
                matched = sep;
                break;
            }
        // A lone capital "I" between spaces is Zomato's separator.
        const bool pipe = !matched && head[i] == 'I' && i > 0 && i + 1 < head.size() &&
                          head[i - 1] == ' ' &&
                          (head[i + 1] == ' ' || head[i + 1] == ',');
        if (matched || pipe) {
            fields.push_back(trim(field));
            field.clear();
            i += matched ? std::strlen(matched) : 1;
            continue;
        }
        field += head[i++];
    }
    fields.push_back(trim(field));

    size_t date_field = fields.size();
    for (size_t i = 0; i < fields.size(); ++i)
        if (dateInText(fields[i])) {
            date_field = i;
            break;
        }
    if (date_field == 0 || date_field == fields.size()) return {};

    // Drop the section label the header puts in front of the name.
    std::string name = fields[date_field - 1];
    while (!name.empty()) {
        const size_t space = name.find(' ');
        if (space == std::string::npos) break;
        const std::string word = name.substr(0, space);
        if (word.empty()) break;
        const bool lower_word = std::islower(static_cast<unsigned char>(word[0])) != 0;
        if (!lower_word) break;
        name = trim(name.substr(space + 1));
    }

    if (name.size() < 3 || name.size() > 48) return {};
    int words = 0;
    bool start = true;
    for (char c : name) {
        if (c == ' ') {
            start = true;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) return {};
        if (!std::isalpha(static_cast<unsigned char>(c)) && c != '.' && c != '-' && c != '\'')
            return {};
        if (start) {
            if (!std::isupper(static_cast<unsigned char>(c))) return {};
            ++words;
            start = false;
        }
    }
    return words ? name : std::string();
}

using PageMeta = feedgen::Meta;

void collectMeta(xmlNode* n, PageMeta& meta, std::string& headText, std::string& pageText,
                 std::optional<long long>& timeTag, std::optional<long long>& timeAttr,
                 std::string& h1, int headerDepth) {
    for (xmlNode* c = n; c; c = c->next) {
        if (c->type == XML_TEXT_NODE) {
            const std::string t = trim(c->content ? reinterpret_cast<const char*>(c->content) : "");
            if (!t.empty()) {
                pageText += " " + t;
                if (headerDepth > 0) headText += " " + t;
            }
            continue;
        }
        if (c->type != XML_ELEMENT_NODE) continue;

        const std::string tag = name(c);
        if (tag == "script" || tag == "style") continue;

        if (tag == "meta") {
            std::string key = lower(prop(c, "property"));
            if (key.empty()) key = lower(prop(c, "name"));
            const std::string value = prop(c, "content");
            if (value.empty()) continue;
            if (key == "og:title" || key == "twitter:title" || key == "og:site_name") {
                if (meta.title.empty() || key == "og:title") meta.title = value;
            } else if (key == "author" || key == "article:author" || key == "twitter:creator") {
                if (meta.author.empty()) meta.author = value;
            } else if (key == "article:published_time" || key == "date" || key == "pubdate" ||
                       key == "publish_date" || key == "dc.date" || key == "dc.date.issued" ||
                       key == "article:modified_time") {
                if (!meta.date) meta.date = fetch::parseTime(value);
            }
        } else if (tag == "title") {
            if (meta.title.empty()) meta.title = textOf(c);
        } else if (tag == "h1") {
            if (h1.empty()) h1 = textOf(c);
        } else if (tag == "time") {
            if (auto t = fetch::parseTime(prop(c, "datetime"))) timeAttr = t;
            if (auto t = fetch::parseTime(textOf(c))) timeTag = t;
        } else if (tag == "header") {
            collectMeta(c->children, meta, headText, pageText, timeTag, timeAttr, h1,
                        headerDepth + 1);
            continue;
        }
        collectMeta(c->children, meta, headText, pageText, timeTag, timeAttr, h1, headerDepth);
    }
}

PageMeta readMeta(const std::string& html) {
    PageMeta meta;
    std::unique_ptr<xmlDoc, DocFree> doc = parseHtml(html);
    if (!doc) return meta;

    std::string headText, pageText, h1;
    std::optional<long long> timeTag, timeAttr;
    collectMeta(xmlDocGetRootElement(doc.get()), meta, headText, pageText, timeTag, timeAttr, h1, 0);

    if (meta.title.empty()) meta.title = h1;
    if (!meta.date) meta.date = timeAttr;
    if (!meta.date) meta.date = timeTag;
    if (!meta.date) meta.date = dateInText(headText);
    if (!meta.date) meta.date = dateInText(pageText);
    if (!meta.date) meta.date = jsonDate(html);
    if (meta.author.empty() && meta.date) meta.author = authorFromHeader(headText, meta.title);

    // Article pages usually suffix their own name onto <title>.
    for (const char* sep : {" | ", " - ", " — ", " – ", " :: "}) {
        const size_t at = meta.title.find(sep);
        if (at != std::string::npos && at > 3) {
            meta.title = trim(meta.title.substr(0, at));
            break;
        }
    }
    return meta;
}

struct Link {
    std::string url;
    std::string text;
    bool in_article = false;
};

std::vector<Link> linksIn(const std::string& html, const std::string& base) {
    std::unique_ptr<xmlDoc, DocFree> doc = parseHtml(html);
    if (!doc) throw std::runtime_error("page is not valid HTML");

    const std::string host = hostOf(base);
    const std::string base_path = pathOf(base);

    std::vector<Link> out;
    Walker walker;
    walker.walk(xmlDocGetRootElement(doc.get()), [&](xmlNode* n, bool in_article) {
        if (name(n) != "a") return;
        const std::string href = prop(n, "href");
        if (href.empty() || href[0] == '#' || startsWith(href, "mailto:") ||
            startsWith(href, "javascript:") || startsWith(href, "tel:"))
            return;

        std::string url = resolveUrl(base, href);
        url = url.substr(0, url.find('#'));
        if (!startsWith(url, "http://") && !startsWith(url, "https://")) return;
        if (hostOf(url) != host) return;

        const std::string path = pathOf(url);
        if (path == base_path || path == "/" || hasAssetExtension(path) || isChromePath(path))
            return;

        const std::string text = textOf(n);
        if (text.size() < kMinAnchorText) return;

        out.push_back(Link{url, text, in_article});
    });

    std::vector<Link> ordered;
    std::set<std::string> seen;
    for (bool want_article : {true, false}) {
        for (const Link& l : out) {
            if (l.in_article != want_article) continue;
            if (!seen.insert(pathOf(l.url)).second) continue;
            ordered.push_back(l);
        }
    }
    return ordered;
}

}  // namespace

namespace feedgen {

Meta meta(const std::string& html) { return readMeta(html); }

std::vector<std::string> advertised(const std::string& html, const std::string& base_url) {
    std::vector<std::string> out;
    std::unique_ptr<xmlDoc, DocFree> doc = parseHtml(html);
    if (!doc) return out;

    Walker walker;
    walker.walk(xmlDocGetRootElement(doc.get()), [&](xmlNode* n, bool) {
        if (name(n) != "link") return;
        const std::string rel = lower(prop(n, "rel"));
        const std::string type = lower(prop(n, "type"));
        if (rel.find("alternate") == std::string::npos) return;
        if (type.find("rss") == std::string::npos && type.find("atom") == std::string::npos &&
            type.find("xml") == std::string::npos)
            return;
        const std::string url = resolveUrl(base_url, prop(n, "href"));
        if (url.empty()) return;
        if (std::find(out.begin(), out.end(), url) == out.end()) out.push_back(url);
    });
    return out;
}

std::vector<std::string> candidates(const std::string& html, const std::string& base_url) {
    std::vector<std::string> out;
    for (const Link& l : linksIn(html, base_url)) out.push_back(l.url);
    return out;
}

FetchedFeed generate(const std::string& url, const std::string& html, const Progress& progress) {
    const std::vector<Link> links = linksIn(html, url);
    if (links.empty())
        throw std::runtime_error("no article links found on the page");

    FetchedFeed out;
    out.title = readMeta(html).title;
    if (out.title.empty()) out.title = hostOf(url);

    size_t failures = 0;
    const size_t limit = std::min(links.size(), kMaxPosts);
    for (size_t i = 0; i < limit; ++i) {
        if (progress) {
            progress("Scraping " + std::to_string(i + 1) + "/" + std::to_string(limit) + ": " +
                     links[i].url);
        }

        std::string article_html;
        try {
            article_html = fetch::download(links[i].url);
        } catch (const std::exception&) {
            ++failures;
            continue;
        }

        const PageMeta meta = readMeta(article_html);

        Post p;
        p.url = links[i].url;
        p.guid = p.url;
        p.title = meta.title.empty() ? links[i].text : meta.title;
        p.author = meta.author;
        p.published_at = meta.date;
        try {
            p.content = scrape::extract(article_html);
        } catch (const std::exception&) {
            p.content = article_html;
        }
        out.posts.push_back(std::move(p));
    }

    if (out.posts.empty())
        throw std::runtime_error("no article could be read");
    if (progress && failures)
        progress("Skipped " + std::to_string(failures) + " unreadable page(s).");
    return out;
}

FetchedFeed generate(const std::string& url, const Progress& progress) {
    std::string final_url;
    const std::string html = fetch::download(url, &final_url);
    return generate(final_url, html, progress);
}

}  // namespace feedgen
