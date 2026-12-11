#include <cassert>
#include <iostream>

#include "arxiv.h"

int main() {
    const char* xml = R"(<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns="http://www.w3.org/2005/Atom" xmlns:arxiv="http://arxiv.org/schemas/atom">
 <entry>
  <id>https://arxiv.org/abs/2103.12345v2</id>
  <title>Attention Is All You Need</title>
  <summary>We propose a new architecture.</summary>
  <published>2017-06-12T17:57:34Z</published>
  <updated>2017-06-13T01:44:00Z</updated>
  <author><name>Ashish Vaswani</name></author>
  <author><name>Noam Shazeer</name></author>
  <link href="https://arxiv.org/abs/2103.12345v2" rel="alternate" type="text/html"/>
  <link href="https://arxiv.org/pdf/2103.12345v2" rel="related" title="pdf" type="application/pdf"/>
  <arxiv:primary_category term="cs.CL"/>
  <category term="cs.CL"/><category term="cs.LG"/>
  <arxiv:comment>15 pages</arxiv:comment>
  <arxiv:doi>10.48550/arXiv.2103.12345</arxiv:doi>
 </entry>
 <entry>
  <id>https://arxiv.org/abs/cs/0501001v1</id>
  <title>Old &amp; New</title>
  <summary>Legacy id.</summary>
  <published>2005-01-01T00:00:00Z</published>
  <updated>2005-01-01T00:00:00Z</updated>
  <author><name>Jane Doe</name></author>
  <link href="https://arxiv.org/abs/cs/0501001v1" rel="alternate"/>
 </entry>
</feed>)";

    auto papers = arxiv::parse(xml);
    assert(papers.size() == 2);
    const auto& p = papers[0];
    assert(p.id == "2103.12345");
    assert(p.title == "Attention Is All You Need");
    assert(p.authors.size() == 2 && p.authors[0] == "Ashish Vaswani");
    assert(p.published == "2017-06-12" && p.updated == "2017-06-13");
    assert(p.categories.size() == 2 && p.categories[1] == "cs.LG");
    assert(p.comment == "15 pages");
    assert(p.doi == "10.48550/arXiv.2103.12345");
    assert(p.pdfUrl.find("arxiv.org/pdf/2103.12345") != std::string::npos);
    assert(papers[1].id == "cs/0501001");
    assert(papers[1].title == "Old & New");
    assert(papers[1].pdfUrl == "https://arxiv.org/pdf/cs/0501001");

    auto url = arxiv::buildQueryUrl("quantum error correction", 25, 10, SortBy::SubmittedDate);
    assert(url.find("search_query=all:quantum+AND+all:error+AND+all:correction") != std::string::npos);
    assert(url.find("start=25") != std::string::npos);
    assert(url.find("max_results=10") != std::string::npos);
    assert(url.find("sortBy=submittedDate") != std::string::npos);

    auto url2 = arxiv::buildQueryUrl("ti:attention au:vaswani", 0, 25, SortBy::Relevance);
    assert(url2.find("search_query=ti:attention+AND+au:vaswani") != std::string::npos);

    assert(arxiv::urlEncode("a+b c/d") == "a%2Bb+c%2Fd");
    assert(arxiv::fileNameFor(p) == "2103.12345_attention-is-all-you-need.pdf");
    assert(arxiv::fileNameFor(papers[1]) == "cs_0501001_old-new.pdf");

    std::cout << "parse_test ok\n";
    return 0;
}
