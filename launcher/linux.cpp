// Native Linux services for the shared launcher UI.
#include "linux.h"
#include "imgui.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <codecvt>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <locale>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>

namespace fs = std::filesystem;
namespace ll = linux_launcher;

std::wstring widen(const std::string &text)
{
    return std::wstring_convert<std::codecvt_utf8<wchar_t>>().from_bytes(text);
}

std::string narrow(const std::wstring &text)
{
    return std::wstring_convert<std::codecvt_utf8<wchar_t>>().to_bytes(text);
}

namespace linux_launcher {
std::string resources;
std::vector<std::string> extra;
static std::vector<std::thread> workers;
static std::atomic<bool> stopping{false};

void launch_worker(std::function<void()> task)
{
    workers.emplace_back(std::move(task));
}

void stop_workers()
{
    stopping = true;
    for (auto &thread : workers) thread.join();
}

bool init(std::wstring &exe, std::wstring &dir)
{
    std::error_code ec;
    const auto path = fs::read_symlink("/proc/self/exe", ec);
    if (ec) return false;
    resources = path.parent_path().string();
    exe = widen(path.string());
    dir = widen(resources);
    setenv("EK_FROM_LAUNCHER", "1", 1);
    return true;
}

// posix_spawn avoids running allocator or SDL code after fork in a threaded process.
pid_t spawn(std::vector<std::string> args, int output)
{
    std::vector<char *> argv;
    for (auto &arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    int err = posix_spawn_file_actions_init(&actions);
    if (err) { errno = err; return 0; }
    if (output >= 0) err = posix_spawn_file_actions_adddup2(&actions, output, STDOUT_FILENO);
    pid_t pid = 0;
    if (!err) err = posix_spawn(&pid, argv[0], &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (err) { errno = err; return 0; }
    return pid;
}

bool finished(pid_t pid, int &status)
{
    status = 0;
    const pid_t result = waitpid(pid, &status, WNOHANG);
    return result == pid || (result < 0 && errno == ECHILD);
}

pid_t play(const std::wstring &exe, const std::string &options, std::string &error)
{
    // Preserve quoted values and escaped spaces. Never interpret options as a shell command.
    std::vector<std::string> args{narrow(exe)};
    std::string token;
    char quote = 0;
    bool active = false;
    for (size_t i = 0; i < options.size(); ++i)
    {
        char c = options[i];
        if (!quote && std::isspace(static_cast<unsigned char>(c)))
        {
            if (active) args.push_back(token);
            token.clear();
            active = false;
            continue;
        }
        active = true;
        if (c == quote) quote = 0;
        else if (!quote && (c == '\'' || c == '"')) quote = c;
        else if (c == '\\' && quote != '\'' && i + 1 < options.size()) token += options[++i];
        else token += c;
    }
    if (quote) { error = "Unclosed quote in Game launch options."; return 0; }
    if (active) args.push_back(token);
    args.insert(args.end(), extra.begin(), extra.end());
    pid_t pid = spawn(std::move(args));
    if (!pid) error = std::string("Cannot start endlesskeeper. ") + strerror(errno);
    return pid;
}

void fonts(ImFontAtlas *atlas, ImFont *&head, ImFont *&body)
{
    auto face = [atlas](std::initializer_list<const char *> files) {
        ImFont *font = nullptr;
        for (const auto file : files)
            if (!access(file, R_OK) && (font = atlas->AddFontFromFileTTF(file, 17))) break;
        if (!font) font = atlas->AddFontDefault();
        ImFontConfig cfg;
        cfg.MergeMode = true;
        for (const auto file : {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                                "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
                                "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc"})
            if (!access(file, R_OK) && atlas->AddFontFromFileTTF(file, 17, &cfg)) break;
        return font;
    };
    head = face({"/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf", "/usr/share/fonts/TTF/DejaVuSerif-Bold.ttf",
                 "/usr/share/fonts/truetype/liberation2/LiberationSerif-Bold.ttf"});
    body = face({"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
                 "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf"});
}
} // namespace linux_launcher

using Progress = std::function<void(const char *, float)>;

// Helper stdout carries the release JSON or line-oriented progress. The child
// installs only after verification. Let a transaction finish on window close.
static bool run_helper(std::vector<std::string> args, std::string &text, std::string &why,
                       const Progress &progress = {}, const std::atomic<bool> *cancel = nullptr)
{
    int pipefd[2];
    if (pipe2(pipefd, O_CLOEXEC)) { why = strerror(errno); return false; }
    args.insert(args.begin(), {"/usr/bin/python3", "-I", "-u", ll::resources + "/ek-launcher-data/update_linux.py"});
    const pid_t child = ll::spawn(std::move(args), pipefd[1]);
    close(pipefd[1]);
    if (!child)
    {
        close(pipefd[0]);
        why = "The Linux updater needs Python 3.";
        return false;
    }
    std::string pending;
    bool sent = false;
    for (;;)
    {
        if (!sent && (ll::stopping || (cancel && *cancel)))
        {
            kill(child, SIGTERM);
            sent = true;
        }
        pollfd p{pipefd[0], POLLIN, 0};
        const int ready = poll(&p, 1, 120);
        if (ready == 0 || (ready < 0 && errno == EINTR)) continue;
        if (ready < 0) break;
        char buf[8192];
        const ssize_t n = read(pipefd[0], buf, sizeof(buf));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        pending.append(buf, n);
        if (!progress) continue;
        for (size_t end; (end = pending.find('\n')) != std::string::npos;)
        {
            std::string line = pending.substr(0, end);
            pending.erase(0, end + 1);
            const auto sep = line.find(' ');
            if (line.starts_with("result ")) text = line.substr(7);
            else if (line.starts_with("error ")) why = line.substr(6);
            else if (sep != std::string::npos) progress(line.substr(0, sep).c_str(), std::atof(line.c_str() + sep + 1));
        }
    }
    close(pipefd[0]);
    int status = 0;
    pid_t waited;
    do { waited = waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
    if (waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0)
    {
        if (!progress) text = std::move(pending);
        return true;
    }
    if (sent) why = "The download was cancelled.";
    else if (pending.starts_with("error ")) why = pending.substr(6);
    else if (why.empty()) why = "The Linux update helper failed. Check Python 3 and ek-launcher-data.";
    return false;
}

bool http_get(const std::string &url, std::string &out, std::string &why)
{
    return run_helper({"list", url}, out, why);
}

std::vector<std::string> programs_open_in(const std::wstring &dir)
{
    std::vector<std::string> names;
    std::error_code ec;
    const std::string prefix = narrow(dir) + "/";
    for (const auto &entry : fs::directory_iterator("/proc", ec))
    {
        const auto pid = entry.path().filename().string();
        if (pid.empty() || !isdigit(pid[0]) || atoi(pid.c_str()) == getpid()) continue;
        const auto path = fs::read_symlink(entry.path() / "exe", ec);
        if (!ec && path.string().starts_with(prefix)) names.push_back(path.filename().string());
    }
    return names;
}

bool install_release(const Release &rel, const std::wstring &dir, const std::wstring &,
    const Progress &progress, const std::atomic<bool> &cancel, std::string &why)
{
    for (const auto &a : rel.assets)
    {
        if (!a.name.starts_with("endless-keeper-") || !a.name.ends_with("-linux_x86_64.tar.gz")) continue;
        for (;;)
        {
            if (cancel || ll::stopping) { why = "Update cancelled."; return false; }
            const auto names = programs_open_in(dir);
            if (names.empty()) break;
            progress(("Close:" + names.front()).c_str(), 0);
            SDL_Delay(300);
        }
        std::string result;
        return run_helper({"game", a.url, a.digest, narrow(dir)}, result, why, progress, &cancel);
    }
    why = "This release has no Linux x86-64 archive.";
    return false;
}

SetPiecesResult install_setpieces(const Release &rel, const std::wstring &dir,
    const Progress &progress, const std::atomic<bool> &cancel, int &count, std::string &why)
{
    const auto *asset = setpieces_asset(rel);
    if (!asset) return SP_NONE_IN_RELEASE;
    std::string result;
    if (!run_helper({"pieces", asset->url, asset->digest, narrow(dir)}, result, why, progress, &cancel))
        return SP_FAILED;
    count = atoi(result.c_str());
    return result.ends_with(" current") ? SP_LATEST_ALREADY : SP_INSTALLED;
}
