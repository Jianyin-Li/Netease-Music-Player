#pragma once

#include <string>

namespace nmp {

/// Synchronous, thread-safe configuration shared by every frontend.
///
/// The on-disk format is a single JSON document; the TUI tool and both GUIs
/// read and write the same file through this interface.
class IConfigService {
public:
    virtual ~IConfigService() = default;

    virtual std::string getString(const std::string& key,
                                  const std::string& defaultValue = {}) const = 0;
    virtual int getInt(const std::string& key, int defaultValue = 0) const = 0;
    virtual bool getBool(const std::string& key, bool defaultValue = false) const = 0;

    virtual void setString(const std::string& key, const std::string& value) = 0;
    virtual void setInt(const std::string& key, int value) = 0;
    virtual void setBool(const std::string& key, bool value) = 0;

    /// Flush to disk. Called automatically on set* unless batching is enabled.
    virtual bool save() = 0;
    virtual bool reload() = 0;

    virtual std::string filePath() const = 0;
    virtual std::string cacheDir() const = 0;

    /// "libmpv" (default) | "mpv-ipc" | "mpd" (planned backends).
    virtual std::string playerBackend() const = 0;
    virtual void setPlayerBackend(const std::string& backend) = 0;
};

} // namespace nmp
