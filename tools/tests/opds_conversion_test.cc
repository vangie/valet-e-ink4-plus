#include "opds_client.h"

#include <cassert>
#include <string>

namespace reader {
std::string DecodeHtmlEntities(const std::string& text) { return text; }
}

int main() {
    using namespace valet::opds;
    const std::string base = "https://library.example/opds/demo/search?q=pdf";
    const auto feedFor = [&](const std::string& links) {
        Feed feed;
        const auto xml = "<feed><entry><title>Fixture</title>"
            "<link rel='http://opds-spec.org/acquisition' type='application/pdf' href='/book.pdf'/>" +
            links + "</entry></feed>";
        assert(ParseFeed(xml, base, feed));
        assert(feed.entries.size() == 1);
        return feed.entries.front();
    };
    const auto convert = [](const char* href) {
        return std::string("<link rel='urn:valet:opds:convert-pdf' type='application/json' href='") + href + "'/>";
    };
    auto entry = feedFor(convert("/opds/demo/books/1/convert"));
    assert(!entry.Best());
    assert(entry.conversion_url == "https://library.example/opds/demo/books/1/convert");
    assert(feedFor("").conversion_url.empty());
    assert(feedFor(convert("//other.example/convert")).conversion_url.empty());
    assert(feedFor(convert("http://library.example/convert")).conversion_url.empty());
    assert(!SameHttpOrigin(base, "https://library.example@other.example/convert"));
    assert(!SameHttpOrigin(base, "https://library.example:123/convert"));
    entry = feedFor(convert("/convert") +
        "<link rel='http://opds-spec.org/acquisition' type='application/epub+zip' href='/book.epub'/>");
    assert(entry.Best() && entry.Best()->ext == "epub");
}
