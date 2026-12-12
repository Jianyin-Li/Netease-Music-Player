#include "core/Lyric.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>

namespace nmp {
namespace {

std::string trim(const std::string& value)
{
    std::size_t begin = 0;
    std::size_t end = value.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(value[begin])) != 0) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0) {
        --end;
    }
    return value.substr(begin, end - begin);
}

/// `mm:ss` or `mm:ss.xxx` / `mm:ss:xxx` -> milliseconds, or -1 when malformed.
int parseTimestamp(const std::string& tag)
{
    const std::size_t colon = tag.find(':');
    if (colon == std::string::npos) {
        return -1;
    }

    const std::string minutesText = trim(tag.substr(0, colon));
    const std::string rest = trim(tag.substr(colon + 1));
    if (minutesText.empty() || rest.empty()
        || std::all_of(minutesText.begin(), minutesText.end(), [](unsigned char c) {
               return std::isdigit(c) != 0;
           })
               == false) {
        return -1;
    }

    int minutes = 0;
    for (const char c : minutesText) {
        minutes = minutes * 10 + (c - '0');
    }

    // Seconds may carry a fractional part after '.' (most common) or ':'.
    std::size_t split = rest.find_first_of(".:");
    std::string secondsText = split == std::string::npos ? rest : rest.substr(0, split);
    std::string fractionText = split == std::string::npos ? std::string() : rest.substr(split + 1);

    if (secondsText.empty()
        || std::all_of(secondsText.begin(), secondsText.end(), [](unsigned char c) {
               return std::isdigit(c) != 0;
           })
               == false) {
        return -1;
    }

    int seconds = 0;
    for (const char c : secondsText) {
        seconds = seconds * 10 + (c - '0');
    }

    int fraction = 0;
    if (!fractionText.empty()) {
        int scale = 1;
        for (std::size_t i = 0; i < fractionText.size() && i < 3; ++i) {
            const char c = fractionText[i];
            if (std::isdigit(static_cast<unsigned char>(c)) == 0) {
                break;
            }
            fraction = fraction * 10 + (c - '0');
            scale *= 10;
        }
        while (scale < 1000) {
            fraction *= 10;
            scale *= 10;
        }
    }

    return minutes * 60 * 1000 + seconds * 1000 + fraction;
}

/// Splits "[00:01.00][00:05.00]text" into timestamps and the trailing text.
void splitLine(const std::string& line, std::vector<int>& times, std::string& text)
{
    std::size_t cursor = 0;
    while (cursor < line.size() && line[cursor] == '[') {
        const std::size_t close = line.find(']', cursor);
        if (close == std::string::npos) {
            break;
        }
        const int time = parseTimestamp(line.substr(cursor + 1, close - cursor - 1));
        if (time < 0) {
            break; // metadata tag like [ti:...] -- stop, keep the rest as text
        }
        times.push_back(time);
        cursor = close + 1;
    }
    text = trim(line.substr(cursor));
}

} // namespace

std::vector<LyricLine> parseLyric(const std::string& lrc, const std::string& translatedLrc)
{
    std::vector<LyricLine> lines;

    // Collect the translated texts so both tracks can be shown together. The
    // translation file repeats the same timestamps, so matching by original
    // text would fail; match by insertion order of timestamps instead.
    std::vector<std::pair<int, std::string>> translations;
    {
        std::size_t cursor = 0;
        while (cursor <= translatedLrc.size()) {
            const std::size_t newline = translatedLrc.find('\n', cursor);
            const std::string line = translatedLrc.substr(
                cursor, newline == std::string::npos ? std::string::npos : newline - cursor);
            std::vector<int> times;
            std::string text;
            splitLine(line, times, text);
            for (const int time : times) {
                if (!text.empty()) {
                    translations.emplace_back(time, text);
                }
            }
            if (newline == std::string::npos) {
                break;
            }
            cursor = newline + 1;
        }
    }

    std::size_t cursor = 0;
    while (cursor <= lrc.size()) {
        const std::size_t newline = lrc.find('\n', cursor);
        const std::string line =
            lrc.substr(cursor, newline == std::string::npos ? std::string::npos : newline - cursor);

        std::vector<int> times;
        std::string text;
        splitLine(line, times, text);
        for (const int time : times) {
            if (text.empty()) {
                continue;
            }
            LyricLine entry;
            entry.timeMs = time;
            entry.text = text;
            for (const auto& [translationTime, translationText] : translations) {
                if (translationTime == time) {
                    entry.translation = translationText;
                    break;
                }
            }
            lines.push_back(std::move(entry));
        }

        if (newline == std::string::npos) {
            break;
        }
        cursor = newline + 1;
    }

    std::stable_sort(lines.begin(), lines.end(), [](const LyricLine& lhs, const LyricLine& rhs) {
        return lhs.timeMs < rhs.timeMs;
    });
    return lines;
}

int lyricIndexAt(const std::vector<LyricLine>& lines, double positionSec)
{
    if (lines.empty()) {
        return -1;
    }
    const int positionMs = static_cast<int>(positionSec * 1000.0);
    if (positionMs < lines.front().timeMs) {
        return -1;
    }

    int low = 0;
    int high = static_cast<int>(lines.size()) - 1;
    int found = -1;
    while (low <= high) {
        const int mid = low + (high - low) / 2;
        if (lines[static_cast<std::size_t>(mid)].timeMs <= positionMs) {
            found = mid;
            low = mid + 1;
        } else {
            high = mid - 1;
        }
    }
    return found;
}

} // namespace nmp
