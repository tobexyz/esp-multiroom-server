#include "playlist.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>

namespace mr {

namespace {
const size_t kMaxUrls = 32;
const size_t kMaxUrl = 300;

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

std::string lower(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}
}  // namespace

PlaylistResult parsePlaylist(const std::string& input) {
    PlaylistResult r;
    std::string text = input;
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
    std::vector<std::string> lines;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        lines.push_back(trim(text.substr(pos, end - pos)));
        pos = end + 1;
    }
    size_t first = 0;
    while (first < lines.size() && lines[first].empty()) first++;
    bool pls = first < lines.size() && lower(lines[first]) == "[playlist]";
    if (pls) {
        std::map<int, std::string> files;
        for (const std::string& line : lines) {
            if (line.size() < 6 || lower(line.substr(0, 4)) != "file") continue;
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            int n = atoi(line.substr(4, eq - 4).c_str());
            std::string url = trim(line.substr(eq + 1));
            if (n > 0 && !url.empty() && url.size() <= kMaxUrl) files[n] = url;
        }
        for (const auto& f : files) {
            if (r.urls.size() >= kMaxUrls) break;
            r.urls.push_back(f.second);
        }
        return r;
    }
    for (const std::string& line : lines) {
        if (line.empty()) continue;
        if (line[0] == '#') {
            if (line.compare(0, 7, "#EXT-X-") == 0) r.hls = true;
            continue;
        }
        if (line.size() > kMaxUrl || r.urls.size() >= kMaxUrls) continue;
        r.urls.push_back(line);
    }
    if (r.hls) r.urls.clear();  // the lines are segments
    return r;
}

}  // namespace mr
