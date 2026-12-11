#include <cstdio>
#include <string>
#include <vector>

#include "feedgen.h"

static int failures = 0;

static void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

static bool has(const std::vector<std::string>& v, const std::string& needle) {
    for (const auto& s : v)
        if (s == needle) return true;
    return false;
}

static void testAdvertised() {
    const std::string html =
        "<html><head>"
        "<link rel=\"alternate\" type=\"application/rss+xml\" href=\"/feed.xml\">"
        "<link rel=\"alternate\" type=\"application/atom+xml\" href=\"https://blog.example.org/atom\">"
        "<link rel=\"stylesheet\" href=\"/style.css\">"
        "</head><body></body></html>";

    const auto feeds = feedgen::advertised(html, "https://example.org/blog/");
    check(feeds.size() == 2, "advertised finds both feed links");
    check(feeds.size() > 0 && feeds[0] == "https://example.org/feed.xml",
          "advertised resolves a root-relative href");
    check(has(feeds, "https://blog.example.org/atom"), "advertised keeps an absolute href");
}

static void testCandidates() {
    const std::string html =
        "<html><body>"
        "<nav><a href=\"/about-us-page\">About the company</a></nav>"
        "<main>"
        "<article><a href=\"/blog/first-post\"><h2>A first post worth reading</h2></a></article>"
        "<article><a href=\"/blog/second-post\">A second post worth reading</a></article>"
        "<a href=\"/blog/first-post#comments\">A first post worth reading</a>"
        "<a href=\"/blog/third-post\">A third post worth reading</a>"
        "<a href=\"https://elsewhere.example/blog/nope\">A post on another site</a>"
        "<a href=\"/blog/tags/rss\">Some tag page nobody wants</a>"
        "<a href=\"/blog/image.png\">A picture of a post</a>"
        "<a href=\"/blog/tiny\">tiny</a>"
        "</main></body></html>";

    const auto urls = feedgen::candidates(html, "https://example.org/blog/");
    check(urls.size() == 3, "candidates keep only article-like links");
    check(urls.size() > 0 && urls[0] == "https://example.org/blog/first-post",
          "candidates prefer links inside an article element");
    check(urls.size() > 1 && urls[1] == "https://example.org/blog/second-post",
          "candidates keep document order");
    check(has(urls, "https://example.org/blog/third-post"), "candidates resolve a body link");
    check(!has(urls, "https://example.org/blog/tags/rss"), "candidates drop chrome paths");
    check(!has(urls, "https://elsewhere.example/blog/nope"), "candidates stay on the host");
    check(!has(urls, "https://example.org/blog/image.png"), "candidates drop assets");
}

static void testFragmentDedupe() {
    const std::string html =
        "<html><body>"
        "<article><a href=\"/blog/one\">A post linked with a fragment</a></article>"
        "<a href=\"/blog/one?utm=x\">A post linked with a query</a>"
        "</body></html>";
    const auto urls = feedgen::candidates(html, "https://example.org/blog/");
    check(urls.size() == 1, "candidates dedupe a repeated path");
}

static void testMeta() {
    const std::string html =
        "<html><head><meta property=\"og:title\" content=\"Hello World\">"
        "<title>Hello World | Example</title></head><body>"
        "<header><h1>Hello World</h1>"
        "<span>Jane Roe</span><span>I</span><span>December 2, 2026</span>"
        "<span>I</span><span>7 mins read</span></header>"
        "<p>Body text.</p></body></html>";

    const feedgen::Meta meta = feedgen::meta(html);
    check(meta.title == "Hello World", "meta prefers og:title");
    check(meta.author == "Jane Roe", "meta reads the author before the date");
    check(meta.date.has_value(), "meta finds a month-name date");
    if (meta.date) check(*meta.date == 1796169600LL, "meta converts the date to unix time");
}

static void testMetaFallbacks() {
    const std::string html =
        "<html><head>"
        "<meta name=\"author\" content=\"Sam Poe\">"
        "<meta property=\"article:published_time\" content=\"2024-03-05T10:00:00Z\">"
        "</head><body><h1>Only a heading</h1></body></html>";

    const feedgen::Meta meta = feedgen::meta(html);
    check(meta.title == "Only a heading", "meta falls back to h1");
    check(meta.author == "Sam Poe", "meta reads a meta author");
    check(meta.date.has_value(), "meta reads article:published_time");
}

int main() {
    testAdvertised();
    testCandidates();
    testFragmentDedupe();
    testMeta();
    testMetaFallbacks();

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("feedgen: all checks passed\n");
    return 0;
}
