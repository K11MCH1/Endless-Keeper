// Offline: g++ -std=c++17 launcher/{test_branches,net}.cpp -o /tmp/test_branches
#include "net.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>

static const std::string repo = "K11MCH1/Endless-Keeper";
static const std::string api = "https://api.github.com/repos/" + repo + "/releases";
static const std::string page = "?per_page=100&page=";
static std::map<std::string, std::string> responses;
bool http_get(const std::string &url, std::string &out, std::string &why)
{
    const auto it = responses.find(url);
    if (it == responses.end()) { why = "unexpected request " + url; return false; }
    out = it->second;
    return true;
}

static std::string asset(const std::string &tag, const std::string &number, bool valid = true, const std::string &label = {})
{
    const auto file = "endless-keeper-1_4_0-" + number + "-Alpha-linux_x86_64.tar.gz";
    return "{\"label\":\"" + label + "\",\"name\":\"" + file + "\",\"browser_download_url\":\"https://github.com/" + repo +
        "/releases/download/" + tag + "/" + file + "\",\"size\":50,\"digest\":\"sha256:" +
        std::string(valid ? 64 : 24, 'a') + "\"}";
}

int main(int argc, char **argv)
{
    std::vector<Release> list;
    std::string why;
    if (argc > 1)
    {
        std::ifstream file(argv[1]);
        responses[api + page + "1"] = std::string(std::istreambuf_iterator<char>(file), {});
        assert(fetch_releases(repo, list, why) && !list.empty());
        std::cout << "Available: " << list.size() << ", " << list.front().tag << " to " << list.back().tag << "\n";
    }
    const std::string tag = "v1.4.0-39-alpha";
    const auto assets = api + "/123/assets" + page;
    std::string first = "[", builds = "[";
    for (int i = 1; i <= 100; ++i)
    {
        first += "{\"tag_name\":\"draft" + std::to_string(i) + "\",\"draft\":true},";
        builds += asset("alpha-builds", "41." + std::to_string(i)) + ",";
    }
    first.back() = builds.back() = ']';
    responses[api + page + "1"] = first;
    responses[api + page + "2"] = "[{\"tag_name\":\"alpha-builds\",\"id\":123},"
        "{\"tag_name\":\"" + tag + "\",\"assets\":[" + asset(tag, "39") + "]},"
        "{\"tag_name\":\"v1.4.0-40-alpha\",\"assets\":[" + asset(tag, "40") + "]}]";
    responses[assets + "1"] = builds;
    responses[assets + "2"] = "[" + asset("alpha-builds", "41.101", true, "Hellhound - example") + "," + asset("alpha-builds", "41.7")
        + "," + asset("alpha-builds", "41.102", false) + "," + asset("alpha-builds", "41.103", true, "Deathmatch - example") + "]";
    assert(fetch_releases(repo, list, why) && list.size() == 103);
    assert(list.front().alpha && list.front().tag == "alpha-1.4.0-41.103");
    assert(list.front().title == "Endless Keeper 1.4.0-41.103 Alpha - Deathmatch");
    assert(list[1].title == "Endless Keeper 1.4.0-41.101 Alpha - Hellhound");
    assert(list[2].title == "Endless Keeper 1.4.0-41.100 Alpha");
    assert(!list.back().alpha && list.back().tag == tag);
    assert(list[92].tag == "alpha-1.4.0-41.10");
    responses[assets + "2"] = builds;
    assert(!fetch_releases(repo, list, why) && list.size() == 103);
    responses[api + page + "2"] = "{}";
    assert(!fetch_releases(repo, list, why));
    assert(version_numbers("1.4.0-99999999999999999999999").empty());
    std::cout << "Branch, pagination, filtering and sorting checks passed\n";
}
