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
#include <fstream>
#include <locale>
#include <mutex>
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
pid_t spawn(std::vector<std::string> args, int output, const std::vector<std::string> &environment)
{
    std::vector<char *> argv;
    for (auto &arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    std::vector<char *> env;
    if (!environment.empty())
    {
        for (char **p = environ; *p; ++p) env.push_back(*p);
        for (const auto &entry : environment) env.push_back(const_cast<char *>(entry.c_str()));
        env.push_back(nullptr);
    }
    posix_spawn_file_actions_t actions;
    int err = posix_spawn_file_actions_init(&actions);
    if (err) { errno = err; return 0; }
    if (output >= 0) err = posix_spawn_file_actions_adddup2(&actions, output, STDOUT_FILENO);
    pid_t pid = 0;
    if (!err) err = posix_spawn(&pid, argv[0], &actions, nullptr, argv.data(), env.empty() ? environ : env.data());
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

pid_t play(const std::wstring &exe, const std::string &options, std::string &error, const std::vector<std::string> &environment)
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
    pid_t pid = spawn(std::move(args), -1, environment);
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

namespace linux_launcher {
// Linux filesystems are case-sensitive. Match the engine's handling of CD
// assets (DATA/BLUEPAL.DAT, Sound/Sound.dat, etc.), preferring exact names.
std::string data_path(const std::string &dir, const std::string &relative)
{
    fs::path path(dir);
    std::error_code ec;
    for (const auto &part : fs::path(relative))
    {
        auto next = path / part;
        if (!fs::exists(next, ec))
        {
            fs::directory_iterator it(path, ec), end;
            for (; !ec && it != end; it.increment(ec))
                if (!strcasecmp(it->path().filename().c_str(), part.c_str()))
                {
                    next = it->path();
                    break;
                }
        }
        path = next;
    }
    return path.string();
}

static bool present(const std::string &dir, const std::string &name)
{
    std::error_code ec;
    const auto path = data_path(dir, name);
    return fs::is_regular_file(path, ec) && fs::file_size(path, ec) > 0 && !ec && !access(path.c_str(), R_OK);
}

static bool need_originals, need_base;
static std::string setup_error;

bool check_data(const std::string &dir)
{
    need_base = !present(dir, "sound/sound.dat") || !present(dir, "ldata/front.pal") || !present(dir, "data/loading64.pal");
    std::ifstream list(resources + "/ek-launcher-data/linux-originals.txt");
    need_originals = false;
    std::string name;
    if (!list)
    {
        setup_error = "Missing ek-launcher-data/linux-originals.txt. Unpack the complete Linux archive.";
        return false;
    }
    while (std::getline(list, name))
        if (!present(dir, name)) need_originals = true;
    return !need_base && !need_originals;
}

static std::mutex setup_mutex;
static bool browsing, installing, completed;
static char source[4096];
static std::string stage;
static float progress;
static std::atomic<bool> cancel_setup;

static void SDLCALL folder_chosen(void *, const char *const *files, int)
{
    std::lock_guard lock(setup_mutex);
    browsing = false;
    if (!files) setup_error = "Cannot open the folder picker. Paste the folder path instead.";
    else if (*files) SDL_strlcpy(source, *files, sizeof(source));
}

// Called in the shared launcher's main window. Only start sound and the live
// background once the new files have been checked on the UI thread.
bool setup_window(SDL_Window *window, const std::string &dir, float w, float h, float scale, bool &show)
{
    constexpr auto title = "Set up Endless Keeper";
    if (!ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    ImGui::SetNextWindowPos({w * 0.5f, h * 0.5f}, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({std::min(w - 40 * scale, 550 * scale), 0});
    ImGui::SetNextWindowSizeConstraints({0, 0}, {w, h - 24 * scale});
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize))
        return false;
    std::unique_lock lock(setup_mutex);
    bool ready = false;
    if (completed)
    {
        completed = false;
        ready = check_data(dir);
        if (!ready && setup_error.empty()) setup_error = "Some game files are still missing or unreadable. Check the folder permissions.";
    }
    if (ready)
    {
        show = false;
        ImGui::CloseCurrentPopup();
    }
    else if (installing)
    {
        ImGui::Text("%s...", stage.c_str());
        ImGui::ProgressBar(progress, {-1, 0}, stage == "Downloading" ? nullptr : "");
        if (stage == "Downloading" && ImGui::Button("Cancel")) cancel_setup = true;
    }
    else
    {
        if (need_originals)
        {
            ImGui::TextWrapped("Choose your Dungeon Keeper or KeeperFX folder. It should contain DATA and SOUND. Setup copies the original files and any music into this game folder.");
            ImGui::Spacing();
            ImGui::BeginDisabled(browsing);
            ImGui::SetNextItemWidth(-110 * scale);
            ImGui::InputTextWithHint("##source", "Dungeon Keeper folder", source, sizeof(source));
            ImGui::SameLine();
            if (ImGui::Button("Browse...", {100 * scale, 0}))
            {
                browsing = true;
                lock.unlock(); // SDL may deliver the result synchronously
                SDL_ShowOpenFolderDialog(folder_chosen, nullptr, window, nullptr, false);
                lock.lock();
            }
            ImGui::EndDisabled();
            ImGui::Spacing();
        }
        if (need_base)
            ImGui::TextWrapped("Setup will download and verify the KeeperFX base game (about 360 MB). Your saves and settings will stay in place.");
        if (!setup_error.empty())
        {
            ImGui::Spacing();
            ImGui::TextWrapped("%s", setup_error.c_str());
        }
        ImGui::Spacing();
        ImGui::BeginDisabled(browsing || (need_originals && !source[0]));
        if (ImGui::Button("Install", {135 * scale, 0}))
        {
            setup_error.clear();
            installing = true;
            cancel_setup = false;
            stage = "Checking files";
            progress = 0;
            launch_worker([dir, folder = std::string(source), base = need_base] {
                std::string result, error;
                bool ok = run_helper({"setup", folder, base ? "base" : "originals", dir}, result, error,
                    [](const char *what, float amount) {
                        std::lock_guard guard(setup_mutex);
                        stage = what;
                        progress = amount;
                    }, &cancel_setup);
                std::lock_guard guard(setup_mutex);
                installing = false;
                completed = ok;
                setup_error = error;
            });
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Later", {110 * scale, 0}))
        {
            show = false;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndPopup();
    return ready;
}
} // namespace linux_launcher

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
        return run_helper({rel.keep_launcher ? "switch" : "game", a.url, a.digest, narrow(dir)}, result, why, progress, &cancel);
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
