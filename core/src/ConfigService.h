#pragma once

#include <mutex>
#include <string>

#include <QJsonObject>
#include <QJsonValue>

#include "core/IConfigService.h"

namespace nmp {

/// JSON-backed configuration.
///
/// Flat dotted keys ("player.backend", "music.cookie") keep the file readable
/// from the FTXUI tool without a schema library and make `jq`-style edits
/// work. Every setter writes through immediately so a second process sees the
/// change; callers that edit many keys can rely on the atomic rename in save().
class ConfigService final : public IConfigService {
public:
    explicit ConfigService(std::string filePath = {});

    bool load();
    bool save() override;
    bool reload() override;

    std::string getString(const std::string& key,
                          const std::string& defaultValue = {}) const override;
    int getInt(const std::string& key, int defaultValue = 0) const override;
    bool getBool(const std::string& key, bool defaultValue = false) const override;

    void setString(const std::string& key, const std::string& value) override;
    void setInt(const std::string& key, int value) override;
    void setBool(const std::string& key, bool value) override;

    std::string filePath() const override;
    std::string cacheDir() const override;

    std::string playerBackend() const override;
    void setPlayerBackend(const std::string& backend) override;

    static std::string defaultFilePath();
    static std::string defaultCacheDir();

private:
    void setVariant(const std::string& key, const QJsonValue& value);

    mutable std::mutex mutex_;
    std::string filePath_;
    std::string cacheDir_;
    QJsonObject root_;
};

} // namespace nmp
