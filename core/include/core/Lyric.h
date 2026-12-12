#pragma once

#include <string>
#include <vector>

namespace nmp {

/// One line of an LRC lyric, already flattened to plain text.
struct LyricLine {
    int timeMs = 0;
    std::string text;
    std::string translation;
};

/// Parses `[mm:ss.xxx]` LRC into time-sorted lines. Metadata tags such as
/// `[ti:...]` and empty lines are dropped. When several timestamps share one
/// line (a common LRC trick for repeated choruses) each timestamp is emitted.
std::vector<LyricLine> parseLyric(const std::string& lrc,
                                  const std::string& translatedLrc = {});

/// Index of the line that should be highlighted at `positionSec`, or -1 before
/// the first timestamp.
int lyricIndexAt(const std::vector<LyricLine>& lines, double positionSec);

} // namespace nmp
