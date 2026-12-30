// Endless Keeper launcher: the release list from GitHub, downloads, and installing an update.
#include "net.h"
#include "json.h"
#ifdef _WIN32
#include "migrate.h"
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <tlhelp32.h>
#else
#include <cstring>
#include <strings.h>
#define _stricmp strcasecmp
#endif
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <set>
#include <limits>

namespace fs = std::filesystem;

#ifdef _WIN32
std::wstring widen(const std::string &s)
{
    if (s.empty())
        return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string narrow(const std::wstring &w)
{
    if (w.empty())
        return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

#endif
std::vector<int> version_numbers(const std::string &text)
{
    std::vector<int> v;
    for (size_t i = 0; i < text.size();)
    {
        if (isdigit((unsigned char)text[i]))
        {
            int n = 0;
            while ((i < text.size()) && isdigit((unsigned char)text[i]))
            {
                const int digit = text[i++] - '0';
                if (n > (std::numeric_limits<int>::max() - digit) / 10) return {};
                n = n * 10 + digit;
            }
            v.push_back(n);
        } else
            i++;
    }
    return v;
}

bool version_newer(const std::vector<int> &a, const std::vector<int> &b)
{
    for (size_t i = 0; i < std::max(a.size(), b.size()); i++)
    {
        const int x = (i < a.size()) ? a[i] : 0, y = (i < b.size()) ? b[i] : 0;
        if (x != y)
            return x > y;
    }
    return false;
}

namespace {

#ifdef _WIN32
struct Handle {
    HINTERNET h = nullptr;
    ~Handle() { if (h != nullptr) WinHttpCloseHandle(h); }
};

std::string win_error(const char *what)
{
    char buf[96];
    snprintf(buf, sizeof(buf), "%s (error %lu)", what, (unsigned long)GetLastError());
    return buf;
}

/** GET; every piece of the answer goes to sink (false from it stops). total: the Content-Length, or 0. */
bool http_request(const std::string &url, const std::function<bool(const char *, size_t, long long)> &sink, std::string &why)
{
    const std::wstring wurl = widen(url);
    URL_COMPONENTS uc;
    memset(&uc, 0, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256], path[2048];
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc))
    {
        why = "bad address";
        return false;
    }
    Handle session, connect, request;
    session.h = WinHttpOpen(L"EndlessKeeperLauncher", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session.h == nullptr)
        session.h = WinHttpOpen(L"EndlessKeeperLauncher", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session.h == nullptr)
    {
        why = win_error("no internet session");
        return false;
    }
    {
        /* TLS 1.2 or later (audit 2026-11-28): WinHTTP on Windows 7 SP1 offers TLS 1.0 unless asked (GitHub refuses it);
           1.2 with 1.3 is refused where 1.3 is unknown, so then 1.2 alone. Without KB3140245 both fail: as before. */
        DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | 0x00002000u /* WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 */;
        if (!WinHttpSetOption(session.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols)))
        {
            protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
            WinHttpSetOption(session.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
        }
    }
    WinHttpSetTimeouts(session.h, 8000, 8000, 15000, 30000);
    connect.h = WinHttpConnect(session.h, host, uc.nPort, 0);
    if (connect.h == nullptr)
    {
        why = win_error("can't connect");
        return false;
    }
    request.h = WinHttpOpenRequest(connect.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
        (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0);
    if (request.h == nullptr)
    {
        why = win_error("can't open the request");
        return false;
    }
    static const wchar_t headers[] = L"Accept: application/vnd.github+json, application/octet-stream;q=0.9, */*;q=0.5\r\n";
    if (!WinHttpSendRequest(request.h, headers, (DWORD)-1, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.h, nullptr))
    {
        why = win_error("no answer");
        return false;
    }
    DWORD status = 0, len = sizeof(status);
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &len,
        WINHTTP_NO_HEADER_INDEX);
    if (status != 200)
    {
        char buf[64];
        snprintf(buf, sizeof(buf), "the server answered %lu", (unsigned long)status);
        why = buf;
        return false;
    }
    long long total = 0;
    {
        wchar_t text[32];
        DWORD tl = sizeof(text);
        if (WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, text, &tl, WINHTTP_NO_HEADER_INDEX))
            total = _wtoi64(text);
    }
    std::vector<char> buf(64 * 1024);
    for (;;)
    {
        DWORD got = 0;
        if (!WinHttpReadData(request.h, buf.data(), (DWORD)buf.size(), &got))
        {
            why = win_error("the download broke off");
            return false;
        }
        if (got == 0)
            break;
        if (!sink(buf.data(), got, total))
        {
            if (why.empty())
                why = "stopped";
            return false;
        }
    }
    return true;
}

bool sha256_file(const std::wstring &file, std::string &hex)
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    bool ok = false;
    FILE *f = _wfopen(file.c_str(), L"rb");
    if (f == nullptr)
        return false;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0)
    {
        if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0)
        {
            std::vector<unsigned char> buf(256 * 1024);
            size_t n;
            ok = true;
            while (ok && ((n = fread(buf.data(), 1, buf.size(), f)) > 0))
                ok = BCryptHashData(hash, buf.data(), (ULONG)n, 0) == 0;
            unsigned char out[32];
            ok = ok && (BCryptFinishHash(hash, out, 32, 0) == 0);
            if (ok)
            {
                char text[65];
                for (int i = 0; i < 32; i++)
                    snprintf(text + i * 2, 3, "%02x", out[i]);
                hex = text;
            }
            BCryptDestroyHash(hash);
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    fclose(f);
    return ok;
}

/** Runs a program without a window and waits for it. Its exit code, or -1. */
int run_hidden(const std::wstring &command, const std::wstring &cwd)
{
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    std::wstring cmd = command;
    if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, cwd.empty() ? nullptr : cwd.c_str(), &si, &pi))
        return -1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = (DWORD)-1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)code;
}

std::wstring tar_exe()
{
    wchar_t win[MAX_PATH];
    GetWindowsDirectoryW(win, MAX_PATH);
    /* a 32-bit program's System32 is SysWOW64: the 64-bit tar is under Sysnative */
    for (const wchar_t *sub : {L"\\Sysnative\\tar.exe", L"\\System32\\tar.exe"})
    {
        const std::wstring p = std::wstring(win) + sub;
        if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES)
            return p;
    }
    return L"";
}

#endif
bool ends_with(const std::string &s, const char *tail)
{
    const size_t n = strlen(tail);
    return (s.size() >= n) && (_stricmp(s.c_str() + s.size() - n, tail) == 0);
}

/* Ignore setup, set pieces and packages for other platforms. */
const ReleaseAsset *patch_asset(const Release &rel)
{
#ifdef _WIN32
    const char *tails[] = {"-patch.zip", "-patch.7z", "-Alpha.7z"};
#else
    const char *tails[] = {"-linux_x86_64.tar.gz"};
#endif
    for (const char *tail : tails)
        for (const ReleaseAsset &a : rel.assets)
            if (a.name.rfind("endless-keeper-", 0) == 0 && ends_with(a.name, tail)
                && a.name.find("setpieces") == std::string::npos)
                return &a;
    return nullptr;
}

#ifdef _WIN32
/** What an update leaves alone: the player's settings and saves. */
bool keep_players_own(const fs::path &rel, const fs::path &dest)
{
    const std::wstring first = rel.begin()->wstring(), name = rel.filename().wstring();
    if ((_wcsicmp(first.c_str(), L"save") == 0) || (_wcsicmp(name.c_str(), L"endlesskeeper-launcher.cfg") == 0))
        return true;
    if (migrate_bridge_file(rel.wstring()))
        return true; /* the bridge keeperfx.exe: only launchers of 18.1 and older need it (migrate.cpp) */
    return (_wcsicmp(rel.wstring().c_str(), L"keeperfx.cfg") == 0) && fs::exists(dest);
}

#endif
} // namespace

#ifdef _WIN32
bool http_get(const std::string &url, std::string &out, std::string &why)
{
    out.clear();
    return http_request(url, [&](const char *data, size_t n, long long) {
        out.append(data, n);
        return out.size() < 64u * 1024 * 1024;
    }, why);
}

bool http_download(const std::string &url, const std::wstring &file, const std::function<void(long long, long long)> &progress,
    const std::atomic<bool> &cancel, std::string &why)
{
    FILE *f = _wfopen(file.c_str(), L"wb");
    if (f == nullptr)
    {
        why = "can't write the download";
        return false;
    }
    long long done = 0;
    const bool ok = http_request(url, [&](const char *data, size_t n, long long total) {
        if (cancel.load() || (fwrite(data, 1, n, f) != n))
            return false;
        done += (long long)n;
        progress(done, total);
        return true;
    }, why);
    fclose(f);
    if (!ok)
        DeleteFileW(file.c_str());
    return ok;
}

#endif
static bool read_pages(const std::string &url, const std::function<bool(const JVal &)> &visit, std::string &why)
{
    for (int page = 1; ; ++page)
    {
        std::string text;
        if (!http_get(url + "?per_page=100&page=" + std::to_string(page), text, why)) return false;
        JVal root;
        if (!json_parse(text, root) || root.t != JVal::Arr || root.a.size() > 100)
        {
            why = "the release list could not be read";
            return false;
        }
        bool advanced = false;
        for (const auto &item : root.a)
            if (item.t == JVal::Obj && visit(item)) advanced = true;
        if (root.a.size() < 100) return true;
        if (!advanced)
        {
            why = "the release list repeated a page";
            return false;
        }
    }
}

static ReleaseAsset read_asset(const JVal &a)
{
    return {a.str("name"), a.str("browser_download_url"), a.str("digest"), a.inum("size")};
}

static bool trusted_patch(Release &r, const std::string &base)
{
    const auto *a = patch_asset(r);
    if (!a) return false;
    r.download_bytes = a->size;
    return a->name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") == std::string::npos
        && a->url == base + "/" + a->name && a->size > 0
        && a->digest.size() == 71 && a->digest.rfind("sha256:", 0) == 0
        && a->digest.find_first_not_of("0123456789abcdefABCDEF", 7) == std::string::npos;
}

bool fetch_releases(const std::string &repo, std::vector<Release> &out, std::string &why)
{
    const std::string api = "https://api.github.com/repos/" + repo + "/releases";
    const std::string download = "https://github.com/" + repo + "/releases/download/";
    std::set<std::string> tags;
    long long holder = 0;
    std::vector<Release> list;
    if (!read_pages(api, [&](const JVal &r) {
        Release rel;
        rel.tag = r.str("tag_name");
        if (rel.tag.empty() || !tags.insert(rel.tag).second) return false;
        if (r.boolean("draft")) return true;
        if (rel.tag == "alpha-builds")
        {
            holder = r.inum("id");
            return true;
        }
        rel.version = version_numbers(rel.tag);
        if (rel.tag.front() != 'v' || rel.version.size() < 4) return true;
        rel.title = r.str("name");
        if (rel.title.empty()) rel.title = rel.tag;
        rel.url = r.str("html_url");
        rel.body = r.str("body");
        rel.date = r.str("published_at").substr(0, 10);
        const JVal *assets = r.get("assets");
        if (assets && assets->t == JVal::Arr)
            for (const auto &a : assets->a) rel.assets.push_back(read_asset(a));
        if (trusted_patch(rel, download + rel.tag)) list.push_back(std::move(rel));
        return true;
    }, why)) return false;

    /* One prerelease holds the CI archives. Its embedded asset array may be incomplete. */
    std::set<std::string> names;
    if (holder > 0 && !read_pages(api + "/" + std::to_string(holder) + "/assets", [&](const JVal &a) {
        Release rel;
        rel.assets.push_back(read_asset(a));
        const std::string &name = rel.assets.front().name;
        if (!names.insert(name).second) return false;
        if (!trusted_patch(rel, download + "alpha-builds")) return true;
        const size_t end = name.find("-Alpha-");
        const size_t start = sizeof("endless-keeper-") - 1;
        if (end == std::string::npos || end <= start) return true;
        std::string version = name.substr(start, end - start);
        if (version.find_first_not_of("0123456789._-") != std::string::npos) return true;
        std::replace(version.begin(), version.end(), '_', '.');
        rel.version = version_numbers(version);
        if (rel.version.size() != 5) return true;
        rel.alpha = true;
        rel.tag = "alpha-" + version;
        rel.title = "Endless Keeper " + version + " Alpha";
        // The Alpha archive stays append-only. Match only the known edition
        // prefix on this platform's asset, never arbitrary release markup.
        if (a.str("label").rfind("Deathmatch - ", 0) == 0)
            rel.title += " - Deathmatch";
        else if (a.str("label").rfind("Hellhound - ", 0) == 0)
            rel.title += " - Hellhound";
        rel.url = "https://github.com/" + repo + "/releases/tag/alpha-builds";
        rel.date = a.str("created_at").substr(0, 10);
        if (tags.insert(rel.tag).second) list.push_back(std::move(rel));
        return true;
    }, why)) return false;
    std::stable_sort(list.begin(), list.end(), [](const Release &a, const Release &b) { return version_newer(a.version, b.version); });
    out.swap(list);
    return true;
}

#ifdef _WIN32
/** What the player calls a program of the game folder (its path under the folder, in small letters). */
static std::string program_name(const std::wstring &rel_path)
{
    const size_t slash = rel_path.find_last_of(L"\\/");
    const std::wstring file = (slash == std::wstring::npos) ? rel_path : rel_path.substr(slash + 1);
    if (file == L"keeperserver.exe")
        return "Keeper Server";
    if ((file == L"endlesskeeper.exe") || (file == L"keeperfx.exe")) /* (the game: keeperfx.exe until 2026-11-28) */
        return "Endless Keeper (the game, or a world that Keeper Server runs)";
    if (file == L"endlessviewer.exe")
        return "Endless World Viewer";
    if (file == L"ek-launcher.exe")
        return "Endless Keeper's launcher (another window of it)";
    return narrow(rel_path);
}

std::vector<std::string> programs_open_in(const std::wstring &game_dir)
{
    std::vector<std::string> names;
    std::wstring dir = game_dir;
    for (wchar_t &c : dir)
        c = (c == L'/') ? L'\\' : (wchar_t)towlower(c);
    while (!dir.empty() && (dir.back() == L'\\'))
        dir.pop_back();
    dir += L'\\';
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return names;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    for (BOOL more = Process32FirstW(snap, &pe); more; more = Process32NextW(snap, &pe))
    {
        if (pe.th32ProcessID == GetCurrentProcessId())
            continue;
        const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        if (h == nullptr)
            continue;
        wchar_t path[1024];
        DWORD len = 1024;
        if (QueryFullProcessImageNameW(h, 0, path, &len))
        {
            std::wstring image(path, len);
            for (wchar_t &c : image)
                c = (wchar_t)towlower(c);
            if (image.compare(0, dir.size(), dir) == 0)
            {
                const std::string name = program_name(image.substr(dir.size()));
                if (std::find(names.begin(), names.end(), name) == names.end())
                    names.push_back(name);
            }
        }
        CloseHandle(h);
    }
    CloseHandle(snap);
    return names;
}

/** Waits until nothing runs out of the game folder any more, telling the player what to close. False: cancelled. */
static bool wait_until_closed(const std::wstring &game_dir, const std::function<void(const char *, float)> &progress,
    const std::atomic<bool> &cancel, std::string &why)
{
    for (int round = 0;; round++)
    {
        const std::vector<std::string> open = programs_open_in(game_dir);
        if (open.empty())
            return true;
        if (cancel.load())
        {
            why = "the update was cancelled; nothing was changed";
            return false;
        }
        if (round >= 2) /* (a program that is just closing gets a moment) */
        {
            std::string stage = "Close:";
            for (size_t i = 0; i < open.size(); i++)
                stage += ((i > 0) ? "|" : "") + open[i];
            progress(stage.c_str(), 0.0f);
        }
        Sleep(300);
    }
}

bool install_release(const Release &rel, const std::wstring &game_dir, const std::wstring &self_exe,
    const std::function<void(const char *, float)> &progress, const std::atomic<bool> &cancel, std::string &why)
{
    /* test hook EKL_TEST_PACKAGE=<file>: that patch instead of the release's download */
    const wchar_t *local_package = _wgetenv(L"EKL_TEST_PACKAGE");
    const ReleaseAsset *asset = (local_package != nullptr) ? nullptr : patch_asset(rel);
    if ((asset == nullptr) && (local_package == nullptr))
    {
        why = "this release has no patch to download";
        return false;
    }
    /* before anything is fetched: programs running out of the game folder must be closed */
    if (!wait_until_closed(game_dir, progress, cancel, why))
        return false;
    std::error_code ec;
    wchar_t tmp[MAX_PATH];
    const DWORD length = GetTempPathW(MAX_PATH, tmp);
    if (!length || length >= MAX_PATH) { why = "no temporary folder"; return false; }
    const fs::path work = fs::path(tmp) / (L"EndlessKeeperUpdate-" + std::to_wstring(GetCurrentProcessId())
        + L"-" + std::to_wstring(GetTickCount()));
    if (!fs::create_directory(work, ec)) { why = "could not create the update folder"; return false; }
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code err; fs::remove_all(path, err); }
    } cleanup{work};
    if (!fs::create_directory(work / L"files", ec)) { why = "could not stage the update"; return false; }
    const fs::path archive = work / ((asset != nullptr) ? widen(asset->name) : fs::path(local_package).filename().wstring());
    progress("Downloading", 0.0f);
    if (asset == nullptr)
    {
        if (!CopyFileW(local_package, archive.c_str(), FALSE))
        {
            why = "the test package could not be read";
            return false;
        }
    } else if (!http_download(asset->url, archive.wstring(), [&](long long done, long long total) {
            const long long all = (total > 0) ? total : asset->size;
            progress("Downloading", (all > 0) ? (float)((double)done / (double)all) : 0.0f);
        }, cancel, why))
        return false;
    progress("Checking", 1.0f);
    if ((asset != nullptr) && (asset->digest.rfind("sha256:", 0) == 0))
    {
        std::string hex;
        if (!sha256_file(archive.wstring(), hex) || (_stricmp(hex.c_str(), asset->digest.c_str() + 7) != 0))
        {
            why = "the download is damaged (its checksum is wrong)";
            return false;
        }
    }
    /* nothing may run out of the game folder now (something may have been started during the download) */
    if (!wait_until_closed(game_dir, progress, cancel, why))
        return false;
    /* and the game's programs must be free to write (a program started from elsewhere that holds them) */
    for (const wchar_t *exe : {L"EndlessKeeper.exe", L"x64\\EndlessKeeper.exe", L"keeperfx.exe", L"x64\\keeperfx.exe"})
    {
        const fs::path p = fs::path(game_dir) / exe;
        if (!fs::exists(p, ec))
            continue;
        const HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE)
        {
            why = "the game (or its server) is running: close it and update again";
            return false;
        }
        CloseHandle(h);
    }
    progress("Unpacking", 1.0f);
    const std::wstring tar = tar_exe();
    if (tar.empty() || (run_hidden(L"\"" + tar + L"\" -xf \"" + archive.wstring() + L"\" -C \"" + (work / L"files").wstring() + L"\"", L"") != 0))
    {
        why = "the update could not be unpacked on this computer";
        return false;
    }
    /* a package with one folder at its top: the files are in it */
    fs::path root = work / L"files";
    {
        int dirs = 0, files = 0;
        fs::path only;
        for (const fs::directory_entry &e : fs::directory_iterator(root, ec))
        {
            if (e.is_directory())
            {
                dirs++;
                only = e.path();
            } else
                files++;
        }
        if ((dirs == 1) && (files == 0))
            root = only;
    }
    const bool legacy = !fs::exists(root / L"ek-launcher.exe", ec) && fs::is_regular_file(root / L"keeperfx.exe", ec);
    if (!legacy && !fs::is_regular_file(root / L"EndlessKeeper.exe", ec))
    {
        why = "the update doesn't look like an Endless Keeper patch";
        return false;
    }
    const fs::path game(game_dir);
    struct Change { fs::path src, dest, backup; };
    std::vector<Change> changes;
    const std::wstring suffix = L".old-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount());
    bool wide = false;
    try
    {
        for (const auto &e : fs::recursive_directory_iterator(root))
        {
            if (e.is_symlink()) { why = "unexpected link in the patch"; return false; }
            if (!e.is_regular_file()) continue;
            fs::path path = e.path().lexically_relative(root);
            // Through 18.1 EndlessKeeper.exe was the launcher, keeperfx.exe the actual game.
            if (legacy)
            {
                if (!_wcsicmp(path.filename().c_str(), L"EndlessKeeper.exe")) continue;
                if (migrate_bridge_file(path.wstring())) path.replace_filename(L"EndlessKeeper.exe");
                if (!_wcsicmp(path.filename().c_str(), L"keeperfx_hvlog.exe")) path.replace_filename(L"EndlessKeeper_hvlog.exe");
            }
            const auto dest = game / path;
            if (keep_players_own(path, dest)) continue;
            if (rel.keep_launcher && (!_wcsicmp(path.c_str(), L"ek-launcher.exe") || fs::equivalent(dest, self_exe, ec)))
                continue;
            if (!_wcsicmp(path.c_str(), L"x64\\EndlessKeeper.exe")) wide = true;
            for (auto p = dest; p != game && p.has_relative_path(); p = p.parent_path())
            {
                const DWORD attr = GetFileAttributesW(p.c_str());
                if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT))
                {
                    why = "the update would replace a linked file or folder";
                    return false;
                }
            }
            changes.push_back({e.path(), dest, {}});
        }
        // A 32-bit-only build must not start the previous build's 64-bit executable.
        const auto x64 = game / L"x64" / L"EndlessKeeper.exe";
        if (!wide && fs::is_regular_file(x64))
        {
            if (GetFileAttributesW(x64.parent_path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
            {
                why = "the x64 folder is linked";
                return false;
            }
            changes.push_back({{}, x64, {}});
        }
    }
    catch (const fs::filesystem_error &e)
    {
        why = e.what();
        return false;
    }
    if (cancel) { why = "the update was cancelled"; return false; }
    if (!wait_until_closed(game_dir, progress, cancel, why)) return false;
    why.clear();
    // Rename originals on their own volume, including in-use DLLs. Keep every original
    // until all copies succeed so a failed switch cannot strand a mixed installation.
    size_t done = 0;
    for (auto &c : changes)
    {
        progress("Installing", (float)done / (float)changes.size());
        fs::create_directories(c.dest.parent_path(), ec);
        if (ec) break;
        const DWORD attr = GetFileAttributesW(c.dest.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) break;
        const auto backup = fs::path(c.dest.wstring() + suffix);
        if (MoveFileW(c.dest.c_str(), backup.c_str()))
            c.backup = backup;
        else if (GetLastError() != ERROR_FILE_NOT_FOUND) break;
        ++done;
        if (!c.src.empty() && !CopyFileW(c.src.c_str(), c.dest.c_str(), TRUE))
        {
            const DWORD error = GetLastError();
            if (c.backup.empty()) --done;
            why = "could not copy " + narrow(c.dest.filename().wstring()) + " (error " + std::to_string(error) + ")";
            break;
        }
    }
    if (done != changes.size() || !why.empty())
    {
        if (why.empty()) why = "could not replace " + narrow(changes[done].dest.filename().wstring());
        while (done)
        {
            const auto &c = changes[--done];
            if (!c.backup.empty())
            {
                if (!MoveFileExW(c.backup.c_str(), c.dest.c_str(), MOVEFILE_REPLACE_EXISTING))
                    why += "; restore " + narrow(c.backup.wstring()) + " manually";
            }
            else if (!c.src.empty()) DeleteFileW(c.dest.c_str());
        }
        return false;
    }
    for (const auto &c : changes)
    {
        if (c.backup.empty() || DeleteFileW(c.backup.c_str())) continue;
        // A running program may still have the old DLL mapped until the next start.
        if (FILE *list = _wfopen((game / L"endlesskeeper-launcher.old").c_str(), L"a"))
        {
            fprintf(list, "%s\n", narrow(c.backup.lexically_relative(game).wstring()).c_str());
            fclose(list);
        }
    }
    return true;
}

/******************************************************************************/
/* the creator's set pieces (2026-11-25): one zip per release, its folders being the pieces */

#endif
const ReleaseAsset *setpieces_asset(const Release &rel)
{
    for (const ReleaseAsset &a : rel.assets)
        if ((a.name.rfind("endless-keeper-setpieces", 0) == 0) && ends_with(a.name, ".zip"))
            return &a;
    return nullptr;
}

#ifdef _WIN32
static std::string read_small_text(const fs::path &p)
{
    std::string s;
    FILE *f = _wfopen(p.c_str(), L"rb");
    if (f == nullptr)
        return s;
    char buf[256];
    const size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    s.assign(buf, n);
    while (!s.empty() && ((s.back() == '\n') || (s.back() == '\r') || (s.back() == ' ')))
        s.pop_back();
    return s;
}

static int count_pieces(const fs::path &dir)
{
    std::error_code ec;
    int n = 0;
    for (const fs::directory_entry &e : fs::directory_iterator(dir, ec))
        if (e.is_directory() && fs::exists(e.path() / L"setpiece.cfg", ec))
            n++;
    return n;
}

SetPiecesResult install_setpieces(const Release &rel, const std::wstring &game_dir,
    const std::function<void(const char *stage, float fraction)> &progress, const std::atomic<bool> &cancel, int &count,
    std::string &why)
{
    count = 0;
    const ReleaseAsset *asset = setpieces_asset(rel);
    if (asset == nullptr)
        return SP_NONE_IN_RELEASE;
    std::error_code ec;
    const fs::path official = fs::path(game_dir) / L"levels" / L"endless_cfgs" / L"setpieces" / L"official";
    const fs::path stamp = official / L"release.sha256";
    /* the same pieces as the release's: GitHub's checksum of the zip, kept when it was installed */
    if (!asset->digest.empty() && fs::exists(official, ec) && (_stricmp(read_small_text(stamp).c_str(), asset->digest.c_str()) == 0))
    {
        count = count_pieces(official);
        return SP_LATEST_ALREADY;
    }
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    const fs::path work = fs::path(tmp) / L"EndlessKeeperSetPieces";
    fs::remove_all(work, ec);
    fs::create_directories(work / L"files", ec);
    const fs::path archive = work / widen(asset->name);
    progress("Downloading", 0.0f);
    if (!http_download(asset->url, archive.wstring(), [&](long long done, long long total) {
            const long long all = (total > 0) ? total : asset->size;
            progress("Downloading", (all > 0) ? (float)((double)done / (double)all) : 0.0f);
        }, cancel, why))
        return SP_FAILED;
    progress("Checking", 1.0f);
    if (asset->digest.rfind("sha256:", 0) == 0)
    {
        std::string hex;
        if (!sha256_file(archive.wstring(), hex) || (_stricmp(hex.c_str(), asset->digest.c_str() + 7) != 0))
        {
            why = "the download is damaged (its checksum is wrong)";
            fs::remove_all(work, ec);
            return SP_FAILED;
        }
    }
    progress("Unpacking", 1.0f);
    const std::wstring tar = tar_exe();
    if (tar.empty() || (run_hidden(L"\"" + tar + L"\" -xf \"" + archive.wstring() + L"\" -C \"" + (work / L"files").wstring() + L"\"", L"") != 0))
    {
        why = "the set pieces could not be unpacked on this computer";
        fs::remove_all(work, ec);
        return SP_FAILED;
    }
    /* a zip with one folder at its top that is not itself a piece: the pieces are in it */
    fs::path root = work / L"files";
    {
        int dirs = 0, files = 0;
        fs::path only;
        for (const fs::directory_entry &e : fs::directory_iterator(root, ec))
        {
            if (e.is_directory()) { dirs++; only = e.path(); } else files++;
        }
        if ((dirs == 1) && (files == 0) && !fs::exists(only / L"setpiece.cfg", ec))
            root = only;
    }
    count = count_pieces(root);
    if (count <= 0)
    {
        why = "the download holds no set pieces";
        fs::remove_all(work, ec);
        return SP_FAILED;
    }
    progress("Installing", 1.0f);
    /* the old copy aside first, so a failure leaves it as it was */
    const fs::path old = official.wstring() + L".old";
    fs::remove_all(old, ec);
    if (fs::exists(official, ec))
    {
        fs::rename(official, old, ec);
        if (ec)
        {
            why = "the old set pieces could not be moved aside (is the game running?)";
            fs::remove_all(work, ec);
            return SP_FAILED;
        }
    }
    fs::create_directories(official.parent_path(), ec);
    fs::copy(root, official, fs::copy_options::recursive, ec);
    if (ec)
    {
        why = "the set pieces could not be written: " + ec.message();
        fs::remove_all(official, ec);
        fs::rename(old, official, ec);
        fs::remove_all(work, ec);
        return SP_FAILED;
    }
    FILE *f = _wfopen(stamp.c_str(), L"wb");
    if (f != nullptr)
    {
        fputs(asset->digest.c_str(), f);
        fclose(f);
    }
    fs::remove_all(old, ec);
    fs::remove_all(work, ec);
    return SP_INSTALLED;
}
#endif
