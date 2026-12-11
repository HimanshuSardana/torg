#include "exporter.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {

bool onPath(const char* name) {
    const std::string cmd = "command -v " + std::string(name) + " >/dev/null 2>&1";
    return std::system(cmd.c_str()) == 0;
}

int run(const std::string& cmd) {
    return std::system(cmd.c_str());
}

std::string stripExt(const std::string& p) {
    return fs::path(p).replace_extension("").string();
}

}  // namespace

namespace exporter {

const char* label(ExportFormat f) {
    switch (f) {
        case ExportFormat::Html: return "html";
        case ExportFormat::Markdown: return "md";
        case ExportFormat::Pdf: return "pdf";
    }
    return "md";
}

const char* extension(ExportFormat f) { return label(f); }

bool available(ExportFormat f) {
    switch (f) {
        case ExportFormat::Markdown: return true;
        case ExportFormat::Html: return onPath("pandoc");
        case ExportFormat::Pdf: return onPath("pandoc") && onPath("typst");
    }
    return false;
}

std::string shellQuote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    out += "'";
    return out;
}

void exportNote(const std::string& src, const std::string& dest, ExportFormat f) {
    const fs::path destPath(dest);
    std::error_code ec;
    if (auto parent = destPath.parent_path(); !parent.empty())
        fs::create_directories(parent, ec);

    switch (f) {
        case ExportFormat::Markdown: {
            if (!onPath("cp")) throw std::runtime_error("cp not found");
            const std::string cmd = "cp -- " + shellQuote(src) + " " + shellQuote(dest);
            if (run(cmd) != 0) throw std::runtime_error("copy failed: " + dest);
            return;
        }
        case ExportFormat::Html: {
            if (!onPath("pandoc")) throw std::runtime_error("pandoc not found (needed for html/pdf export)");
            const std::string cmd = "pandoc -f markdown -t html5 --standalone -o " +
                                    shellQuote(dest) + " -- " + shellQuote(src) +
                                    " 2>/dev/null";
            if (run(cmd) != 0) throw std::runtime_error("pandoc html failed");
            return;
        }
        case ExportFormat::Pdf: {
            if (!onPath("pandoc")) throw std::runtime_error("pandoc not found (needed for html/pdf export)");
            if (!onPath("typst")) throw std::runtime_error("typst not found (needed for pdf export)");
            const std::string typ = stripExt(dest) + ".typ";
            const std::string pandocCmd = "pandoc -f markdown -t typst -o " + shellQuote(typ) +
                                          " -- " + shellQuote(src) + " 2>/dev/null";
            if (run(pandocCmd) != 0) throw std::runtime_error("pandoc typst failed");
            const std::string typstCmd = "typst compile " + shellQuote(typ) + " " +
                                         shellQuote(dest) + " 2>/dev/null";
            const int rc = run(typstCmd);
            std::error_code ec2;
            fs::remove(typ, ec2);
            if (rc != 0) throw std::runtime_error("typst compile failed");
            return;
        }
    }
}

}  // namespace exporter
