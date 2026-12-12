#pragma once

#include <string>
#include <utility>

namespace nmp {

/// Framework-agnostic result type.
///
/// Core never returns QVariant / QString / Qt error codes to a frontend, so
/// the GTK and FTXUI frontends do not inherit Qt's error model.
template <typename T>
struct Result {
    bool success = false;
    int code = 0;
    std::string message;
    T value{};

    static Result ok(T v)
    {
        Result r;
        r.success = true;
        r.value = std::move(v);
        return r;
    }

    static Result fail(int c, std::string msg)
    {
        Result r;
        r.success = false;
        r.code = c;
        r.message = std::move(msg);
        return r;
    }
};

template <>
struct Result<void> {
    bool success = false;
    int code = 0;
    std::string message;

    static Result ok()
    {
        Result r;
        r.success = true;
        return r;
    }

    static Result fail(int c, std::string msg)
    {
        Result r;
        r.success = false;
        r.code = c;
        r.message = std::move(msg);
        return r;
    }
};

} // namespace nmp
