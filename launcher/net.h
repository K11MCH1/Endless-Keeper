// Endless Keeper launcher: the release list from GitHub, downloads, and installing an update.
#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <vector>

struct ReleaseAsset {
    std::string name, url, digest; /* digest: "sha256:<hex>" when GitHub gives one */
    long long size = 0;
};

struct Release {
    std::string tag, title, url, body, date;
    std::vector<ReleaseAsset> assets;
    long long download_bytes = 0;
    bool alpha = false; // Distinct from historical main builds labelled Alpha.
    bool keep_launcher = false;
    std::vector<int> version; /* 1.4.0-6.2 -> {1, 4, 0, 6, 2} */
};

std::wstring widen(const std::string &s);
std::string narrow(const std::wstring &s);

/** The numbers of a version text or tag ("v1.4.0-6.2-alpha" -> 1 4 0 6 2). */
std::vector<int> version_numbers(const std::string &text);
/** Is a newer than b? */
bool version_newer(const std::vector<int> &a, const std::vector<int> &b);

/** GET into memory. False with why. */
bool http_get(const std::string &url, std::string &out, std::string &why);
/** GET into a file; progress gets bytes so far and the total (0: unknown). */
bool http_download(const std::string &url, const std::wstring &file, const std::function<void(long long, long long)> &progress,
    const std::atomic<bool> &cancel, std::string &why);
/** The published releases of the repository ("owner/name"), newest first. */
bool fetch_releases(const std::string &repo, std::vector<Release> &out, std::string &why);
/** The programs running out of the game folder besides this launcher (the game, a world Keeper Server runs, Keeper
 *  Server itself, ...), a name for each: an update can't replace the files of a program that runs. */
std::vector<std::string> programs_open_in(const std::wstring &game_dir);
/** Downloads the release's patch, checks it, unpacks it over the game folder (settings and saves are kept) and leaves the
 *  launcher intact for a branch switch or downgrade. stage: what it is doing; while programs run out of the game
 *  folder it is "Close:<name>|<name>..." and the update waits for them to be closed (or for cancel). False with why. */
bool install_release(const Release &rel, const std::wstring &game_dir, const std::wstring &self_exe,
    const std::function<void(const char *stage, float fraction)> &progress, const std::atomic<bool> &cancel, std::string &why);

/** The creator's set pieces (2026-11-25): the release's endless-keeper-setpieces*.zip, or nullptr. */
const ReleaseAsset *setpieces_asset(const Release &rel);
enum SetPiecesResult { SP_FAILED = 0, SP_INSTALLED, SP_LATEST_ALREADY, SP_NONE_IN_RELEASE };
/** Downloads the release's set pieces into levels/endless_cfgs/setpieces/official (the folder is replaced as a whole;
 *  the player's own pieces beside it are never touched), unless the copy there is that one already (its GitHub
 *  checksum is kept in official/release.sha256): SP_LATEST_ALREADY. `count` gets how many pieces it holds. */
SetPiecesResult install_setpieces(const Release &rel, const std::wstring &game_dir,
    const std::function<void(const char *stage, float fraction)> &progress, const std::atomic<bool> &cancel, int &count,
    std::string &why);
