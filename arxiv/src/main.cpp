#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "app.h"

namespace {

const char* const kUsage =
    "usage: arxiv [--download-dir DIR] [search terms...]\n"
    "\n"
    "  arxiv                              open the search UI\n"
    "  arxiv quantum error correction     search on startup\n"
    "  arxiv ti:attention au:vaswani      arXiv field prefixes pass through\n"
    "\n"
    "Downloads go to --download-dir, else $TORG_DOWNLOAD_DIR, else ~/Downloads.\n";

std::string defaultDownloadDir() {
    if (const char* env = std::getenv("TORG_DOWNLOAD_DIR"); env && *env)
        return env;
    const char* home = std::getenv("HOME");
    return home ? std::string(home) + "/Downloads" : std::string(".");
}

}  // namespace

int main(int argc, char** argv) {
    std::setlocale(LC_ALL, "");

    std::string query;
    std::string downloadDir = defaultDownloadDir();
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            std::fputs(kUsage, stdout);
            return 0;
        }
        if (arg == "--download-dir") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "arxiv: --download-dir needs a directory\n%s", kUsage);
                return 2;
            }
            downloadDir = argv[++i];
        } else if (arg.rfind("--download-dir=", 0) == 0) {
            downloadDir = arg.substr(15);
        } else {
            if (!query.empty())
                query += ' ';
            query += arg;
        }
    }

    App app(query, downloadDir);
    app.run();
    return 0;
}
