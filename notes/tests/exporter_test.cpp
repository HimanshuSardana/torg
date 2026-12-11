#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "exporter.h"
#include "editor.h"

namespace fs = std::filesystem;

static std::string readAll(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static bool onPath(const char* n) {
    return std::system(("command -v " + std::string(n) + " >/dev/null 2>&1").c_str()) == 0;
}

int main() {
    auto dir = fs::temp_directory_path() / "notes-export-test";
    fs::remove_all(dir);
    fs::create_directories(dir);

    const std::string src = (dir / "hello.md").string();
    {
        std::ofstream out(src);
        out << "# Hello\n\nSome *text* here.\n";
    }

    // md: plain copy, no external tools.
    const std::string mdDest = (dir / "hello.md.out.md").string();
    exporter::exportNote(src, mdDest, ExportFormat::Markdown);
    assert(fs::exists(mdDest));
    assert(readAll(mdDest) == readAll(src));

    if (onPath("pandoc")) {
        const std::string htmlDest = (dir / "hello.html").string();
        exporter::exportNote(src, htmlDest, ExportFormat::Html);
        assert(fs::exists(htmlDest));
        const std::string html = readAll(htmlDest);
        assert(html.find("Hello") != std::string::npos);

        if (onPath("typst")) {
            const std::string pdfDest = (dir / "hello.pdf").string();
            exporter::exportNote(src, pdfDest, ExportFormat::Pdf);
            assert(fs::exists(pdfDest));
            const std::string pdf = readAll(pdfDest);
            assert(pdf.rfind("%PDF", 0) == 0);
            // intermediate .typ removed
            assert(!fs::exists((dir / "hello.typ").string()));
        }
    }

    // shellQuote: embedded quote and spaces survive.
    assert(exporter::shellQuote("a'b") == "'a'\\''b'");
    assert(exporter::shellQuote("plain") == "'plain'");

    // Editor command splitting.
    auto v = editor::splitCommand("nvim -p");
    assert(v.size() == 2 && v[0] == "nvim" && v[1] == "-p");
    v = editor::splitCommand("  code   --wait ");
    assert(v.size() == 2 && v[0] == "code" && v[1] == "--wait");
    v = editor::splitCommand("\"my editor\" --flag");
    assert(v.size() == 2 && v[0] == "my editor");
    v = editor::splitCommand("");
    assert(v.empty());

    fs::remove_all(dir);
    std::puts("exporter tests passed");
    return 0;
}
