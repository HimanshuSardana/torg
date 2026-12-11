#pragma once

#include <string>

enum class ExportFormat { Html, Markdown, Pdf };

namespace exporter {

// Human label for a format, e.g. "html".
const char* label(ExportFormat f);

// File extension (without dot).
const char* extension(ExportFormat f);

// Converts src (a .md file) to dest in the given format.
// md  -> plain copy
// html-> pandoc
// pdf -> pandoc (.md -> .typ) then `typst compile`
// Throws std::runtime_error with a short message on failure (missing tool, bad exit…).
void exportNote(const std::string& src, const std::string& dest, ExportFormat f);

// True if the external tools needed for f are on PATH.
bool available(ExportFormat f);

// Shell-quote a single argument for /bin/sh.
std::string shellQuote(const std::string& s);

}  // namespace exporter
