#include "editor.h"

#include <sys/wait.h>
#include <unistd.h>

#include <cstdlib>
#include <stdexcept>

namespace {

bool onPath(const char* name) {
    const std::string cmd = "command -v " + std::string(name) + " >/dev/null 2>&1";
    return std::system(cmd.c_str()) == 0;
}

}  // namespace

namespace editor {

std::vector<std::string> splitCommand(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    bool inSingle = false, inDouble = false, esc = false, has = false;
    for (char c : s) {
        if (esc) { cur += c; esc = false; has = true; continue; }
        if (c == '\\' && !inSingle) { esc = true; has = true; continue; }
        if (c == '\'' && !inDouble) { inSingle = !inSingle; has = true; continue; }
        if (c == '"' && !inSingle) { inDouble = !inDouble; has = true; continue; }
        if ((c == ' ' || c == '\t') && !inSingle && !inDouble) {
            if (has || !cur.empty()) { out.push_back(cur); cur.clear(); has = false; }
            continue;
        }
        cur += c;
        has = true;
    }
    if (has || !cur.empty()) out.push_back(cur);
    return out;
}

std::string preferred() {
    if (const char* e = std::getenv("NOTES_EDITOR"); e && *e) return e;
    if (const char* e = std::getenv("EDITOR"); e && *e) return e;
    if (onPath("nvim")) return "nvim";
    return "vi";
}

bool openInEditor(const std::string& path, const std::string& editorCmd) {
    auto argvWords = splitCommand(editorCmd);
    if (argvWords.empty()) return false;
    argvWords.push_back(path);

    const pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        std::vector<char*> av;
        av.reserve(argvWords.size() + 1);
        for (auto& w : argvWords) av.push_back(w.data());
        av.push_back(nullptr);
        execvp(av[0], av.data());
        _exit(127);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        // EINTR: keep waiting
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

}  // namespace editor
