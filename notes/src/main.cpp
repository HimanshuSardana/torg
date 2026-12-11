#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "app.h"
#include "store.h"

namespace {

const char* const kUsage =
    "usage: notes [--dir DIR] [-h|--help]\n"
    "\n"
    "  notes              browse folders and notes under the notes root\n"
    "  notes --dir DIR    use DIR instead of $NOTES_DIR (else ~/notes)\n"
    "\n"
    "Notes are plain .md files: <root>/<folder>/<note>.md.\n"
    "Press e on a note to edit it in nvim (or $NOTES_EDITOR / $EDITOR).\n";

std::string defaultRootFromEnv() { return store::defaultRoot(); }

}  // namespace

int main(int argc, char** argv) {
    std::setlocale(LC_ALL, "");

    std::string root = defaultRootFromEnv();
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            std::fputs(kUsage, stdout);
            return 0;
        }
        if (arg == "--dir") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "notes: --dir needs a directory\n%s", kUsage);
                return 2;
            }
            root = argv[++i];
        } else if (arg.rfind("--dir=", 0) == 0) {
            root = arg.substr(6);
        } else {
            std::fprintf(stderr, "notes: unknown argument: %s\n%s", arg.c_str(), kUsage);
            return 2;
        }
    }

    try {
        App app(root);
        app.run();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "notes: %s\n", e.what());
        return 1;
    }
    return 0;
}
