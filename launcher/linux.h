// Linux services for the shared launcher.
#pragma once
#include <cstdio>
#include <string>
#include <vector>
#include <sys/types.h>
#include <strings.h>
#include <unistd.h>
#include "net.h"

#define _stricmp strcasecmp
#define _strnicmp strncasecmp

struct SDL_Window;
struct ImFontAtlas;
struct ImFont;
namespace linux_launcher {
extern std::string resources;
extern std::vector<std::string> extra;
bool init(std::wstring &exe, std::wstring &dir);
pid_t spawn(std::vector<std::string> args, int output = -1, const std::vector<std::string> &environment = {});
bool finished(pid_t pid, int &status);
pid_t play(const std::wstring &exe, const std::string &options, std::string &error, const std::vector<std::string> &environment);
std::string data_path(const std::string &dir, const std::string &relative);
bool check_data(const std::string &dir);
bool setup_window(SDL_Window *window, const std::string &dir, float w, float h, float scale, bool &show);
void fonts(ImFontAtlas *atlas, ImFont *&head, ImFont *&body);
void launch_worker(std::function<void()> task);
void stop_workers();
}
