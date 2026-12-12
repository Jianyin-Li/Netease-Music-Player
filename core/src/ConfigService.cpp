#include "ConfigService.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSaveFile>
#include <QStandardPaths>

#include <utility>

namespace nmp {
namespace {

QString xdgPath(const char* env, const char* fallback, const char* suffix)
{
    QString base = qEnvironmentVariable(env);
    if (base.isEmpty()) {
        base = QDir::homePath() + QLatin1Char('/') + QLatin1String(fallback);
    }
    return QDir(base + QLatin1String(suffix)).absolutePath();
}

QJsonObject defaultRoot()
{
    QJsonObject root;
    root.insert(QStringLiteral("player.backend"), QStringLiteral("libmpv"));
    root.insert(QStringLiteral("playback.volume"), 80);
    root.insert(QStringLiteral("music.level"), QStringLiteral("exhigh"));
    return root;
}

} // namespace

ConfigService::ConfigService(std::string filePath)
    : filePath_(std::move(filePath))
    , cacheDir_(defaultCacheDir())
    , root_(defaultRoot())
{
    if (filePath_.empty()) {
        filePath_ = defaultFilePath();
    }
}

std::string ConfigService::defaultFilePath()
{
    const QString override = qEnvironmentVariable("NMP_CONFIG_PATH");
    if (!override.isEmpty()) {
        return override.toStdString();
    }

    const QString dir = xdgPath("XDG_CONFIG_HOME", ".config", "/simple-ne-music");
    const QString path = dir + QStringLiteral("/config.json");

    // One-time migration of the pre-rename config (volume, cookie, level) so
    // upgrading does not look like a fresh install and log the user out.
    const QString oldPath =
        xdgPath("XDG_CONFIG_HOME", ".config", "/nmp") + QStringLiteral("/config.json");
    if (!QFile::exists(path) && QFile::exists(oldPath)) {
        QDir().mkpath(dir);
        QFile::copy(oldPath, path);
    }
    return path.toStdString();
}

std::string ConfigService::defaultCacheDir()
{
    return xdgPath("XDG_CACHE_HOME", ".cache", "/simple-ne-music").toStdString();
}

bool ConfigService::load()
{
    QFile file(QString::fromStdString(filePath_));
    if (!file.exists()) {
        return save();
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        // Keep the defaults instead of failing the whole app on a corrupt file;
        // the next save() rewrites a valid document.
        return false;
    }

    const QJsonObject defaults = defaultRoot();
    QJsonObject merged = doc.object();
    for (auto it = defaults.begin(); it != defaults.end(); ++it) {
        if (!merged.contains(it.key())) {
            merged.insert(it.key(), it.value());
        }
    }

    std::lock_guard<std::mutex> lock(mutex_);
    root_ = merged;
    return true;
}

bool ConfigService::save()
{
    QJsonObject snapshot;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        snapshot = root_;
    }

    const QString path = QString::fromStdString(filePath_);
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        return false;
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(QJsonDocument(snapshot).toJson(QJsonDocument::Indented));
    return file.commit();
}

bool ConfigService::reload()
{
    return load();
}

std::string ConfigService::getString(const std::string& key, const std::string& defaultValue) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto value = root_.value(QString::fromStdString(key));
    if (value.isUndefined() || value.isNull()) {
        return defaultValue;
    }
    return value.toVariant().toString().toStdString();
}

int ConfigService::getInt(const std::string& key, int defaultValue) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto value = root_.value(QString::fromStdString(key));
    if (value.isUndefined() || value.isNull()) {
        return defaultValue;
    }
    return value.toVariant().toInt();
}

bool ConfigService::getBool(const std::string& key, bool defaultValue) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto value = root_.value(QString::fromStdString(key));
    if (value.isUndefined() || value.isNull()) {
        return defaultValue;
    }
    return value.toVariant().toBool();
}

void ConfigService::setString(const std::string& key, const std::string& value)
{
    setVariant(key, QJsonValue(QString::fromStdString(value)));
}

void ConfigService::setInt(const std::string& key, int value)
{
    setVariant(key, QJsonValue(value));
}

void ConfigService::setBool(const std::string& key, bool value)
{
    setVariant(key, QJsonValue(value));
}

void ConfigService::setVariant(const std::string& key, const QJsonValue& value)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        root_.insert(QString::fromStdString(key), value);
    }
    save();
}

std::string ConfigService::filePath() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return filePath_;
}

std::string ConfigService::cacheDir() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return cacheDir_;
}

std::string ConfigService::playerBackend() const
{
    return getString("player.backend", "libmpv");
}

void ConfigService::setPlayerBackend(const std::string& backend)
{
    setString("player.backend", backend);
}

} // namespace nmp
