#pragma once

#include <optional>
#include <utility>

#include <QString>

// Lightweight error-carrying return types so worker threads never throw through Qt slots.
struct Status {
    QString error;
    bool isCancelled = false;

    bool ok() const { return error.isEmpty() && !isCancelled; }
    explicit operator bool() const { return ok(); }

    static Status success() { return {}; }
    static Status failure(QString message) { return {std::move(message), false}; }
    static Status cancelled() { return {QStringLiteral("Cancelled"), true}; }
};

template <typename T>
struct Result {
    std::optional<T> value;
    QString error;
    bool isCancelled = false;

    bool ok() const { return value.has_value() && error.isEmpty() && !isCancelled; }
    explicit operator bool() const { return ok(); }

    static Result success(T v) { return {std::move(v), {}, false}; }
    static Result failure(QString message) { return {std::nullopt, std::move(message), false}; }
    static Result cancelled() { return {std::nullopt, {}, true}; }
};
