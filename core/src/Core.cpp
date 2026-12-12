#include "core/Core.h"

#include <QCoreApplication>

#include <clocale>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ConfigService.h"
#include "Dispatcher.h"
#include "IoExecutor.h"
#include "MpvPlayer.h"
#include "MusicService.h"

namespace nmp {
namespace {

/// QCoreApplication keeps the argv pointers it was constructed with, so the
/// storage has to outlive the application object.
struct ArgvStore {
    int argc = 0;
    std::vector<std::string> strings;
    std::vector<char*> pointers;

    void reset(int sourceArgc, char** sourceArgv)
    {
        strings.clear();
        pointers.clear();

        if (sourceArgc <= 0 || sourceArgv == nullptr) {
            strings.emplace_back("nmp");
        } else {
            strings.reserve(static_cast<std::size_t>(sourceArgc));
            for (int i = 0; i < sourceArgc; ++i) {
                strings.emplace_back(sourceArgv[i] != nullptr ? sourceArgv[i] : "");
            }
        }

        pointers.reserve(strings.size() + 1);
        for (auto& value : strings) {
            pointers.push_back(value.data());
        }
        pointers.push_back(nullptr);
        argc = static_cast<int>(strings.size());
    }

    char** argv() { return pointers.data(); }
};

ArgvStore& argvStore()
{
    static ArgvStore store;
    return store;
}

} // namespace

struct Core::Impl {
    bool initialized = false;
    std::string error;
    bool ownsApplication = false;
    QCoreApplication* application = nullptr;

    std::shared_ptr<detail::Dispatcher> dispatcher = std::make_shared<detail::Dispatcher>();
    detail::IoExecutor io;
    std::unique_ptr<ConfigService> config;
    std::unique_ptr<MusicService> music;
    std::unique_ptr<MpvPlayer> player;
};

Core& Core::instance()
{
    static Core core;
    return core;
}

Core::Core()
    : d_(std::make_unique<Impl>())
{
}

Core::~Core()
{
    shutdown();
}

bool Core::init(int argc, char** argv)
{
    if (d_->initialized) {
        return true;
    }

    // libmpv requires LC_NUMERIC=C. Do it before any frontend can override it.
    std::setlocale(LC_NUMERIC, "C");

    // The GTK and FTXUI frontends have no Qt application object; QCloudMusicApi
    // needs one for its nested event loop.
    if (QCoreApplication::instance() == nullptr) {
        auto& store = argvStore();
        store.reset(argc, argv);
        d_->application = new QCoreApplication(store.argc, store.argv());
        d_->ownsApplication = true;
    }

    d_->config = std::make_unique<ConfigService>();
    if (!d_->config->load()) {
        // A missing or corrupt file is not fatal: defaults are already in place
        // and the next write repairs the file.
    }

    d_->io.start();
    d_->music = std::make_unique<MusicService>(d_->io, d_->dispatcher, *d_->config);
    d_->player = std::make_unique<MpvPlayer>(d_->dispatcher);

    d_->initialized = true;
    return true;
}

void Core::shutdown()
{
    if (!d_ || !d_->initialized) {
        return;
    }

    d_->player.reset();
    d_->io.stop();
    d_->music.reset();

    if (d_->config) {
        d_->config->save();
        d_->config.reset();
    }

    if (d_->ownsApplication && d_->application != nullptr) {
        delete d_->application;
        d_->application = nullptr;
        d_->ownsApplication = false;
    }

    d_->initialized = false;
}

bool Core::initialized() const
{
    return d_->initialized;
}

void Core::setCallbackDispatcher(PostFn post)
{
    d_->dispatcher->set(std::move(post));
}

IMusicService& Core::music()
{
    return *d_->music;
}

IPlayerService& Core::player()
{
    return *d_->player;
}

IConfigService& Core::config()
{
    return *d_->config;
}

const std::string& Core::lastError() const
{
    return d_->error;
}

} // namespace nmp
