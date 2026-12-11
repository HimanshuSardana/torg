#pragma once

#include <string>
#include <vector>

namespace editor {

// Splits an editor command string ("nvim -p", "\"code --wait\"") into argv words,
// honouring single/double quotes and backslash escapes rudimentarily.
std::vector<std::string> splitCommand(const std::string& s);

// Preferred editor: $NOTES_EDITOR, else $EDITOR, else "nvim", else "vi".
std::string preferred();

// Runs the editor on path, handing the terminal over (callers suspend curses
// first). Returns true if the editor exited 0.
bool openInEditor(const std::string& path, const std::string& editorCmd);

}  // namespace editor
