#include "update.h"

#include <cctype>

namespace drivingoverhaul {

bool parseVersion(std::string_view text, Version& out) {
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V'))
        text.remove_prefix(1);

    int parts[3] = {0, 0, 0};
    int part = 0;
    bool seenDigit = false;
    for (char c : text) {
        if (c >= '0' && c <= '9') {
            if (part >= 3)
                return false;
            parts[part] = parts[part] * 10 + (c - '0');
            seenDigit = true;
        } else if (c == '.' && part < 2) {
            if (!seenDigit)
                return false;
            ++part;
            seenDigit = false;
        } else {
            break;
        }
    }
    if (!seenDigit)
        return false;

    out.major = parts[0];
    out.minor = parts[1];
    out.patch = parts[2];
    return true;
}

bool isNewer(std::string_view candidate, std::string_view current) {
    Version a{};
    Version b{};
    if (!parseVersion(candidate, a) || !parseVersion(current, b))
        return false;
    if (a.major != b.major)
        return a.major > b.major;
    if (a.minor != b.minor)
        return a.minor > b.minor;
    return a.patch > b.patch;
}

std::string tagFromReleaseJson(std::string_view json) {
    const std::string key = "\"tag_name\"";
    const std::size_t keyPos = json.find(key);
    if (keyPos == std::string_view::npos)
        return {};

    std::size_t pos = json.find(':', keyPos + key.size());
    if (pos == std::string_view::npos)
        return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string_view::npos)
        return {};
    const std::size_t end = json.find('"', pos + 1);
    if (end == std::string_view::npos)
        return {};
    return std::string(json.substr(pos + 1, end - pos - 1));
}

}  // namespace drivingoverhaul
