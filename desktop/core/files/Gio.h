// SPDX-License-Identifier: GPL-3.0-or-later
// Small RAII holders for GLib/GIO: a GObject reference, a g_malloc'd string, a GError out-parameter. Header only.
#pragma once

#include <gio/gio.h>

#include <QString>

#include <memory>
#include <utility>

namespace Oblio::Core::Gio {

struct Unref {
    void operator()(gpointer object) const
    {
        if (object != nullptr) {
            g_object_unref(object);
        }
    }
};
// owns one reference
template<typename T>
using Ref = std::unique_ptr<T, Unref>;

// shares a reference: copies take one more, each holder drops its own
template<typename T>
class Shared
{
public:
    Shared() = default;
    // takes over a reference the caller holds
    explicit Shared(T *object)
        : m_object(object)
    {
    }
    Shared(const Shared &other)
        : m_object(other.m_object != nullptr ? static_cast<T *>(g_object_ref(other.m_object)) : nullptr)
    {
    }
    Shared &operator=(const Shared &other)
    {
        if (this != &other) {
            Shared copy(other);
            std::swap(m_object, copy.m_object);
        }
        return *this;
    }
    Shared(Shared &&other) noexcept
        : m_object(std::exchange(other.m_object, nullptr))
    {
    }
    Shared &operator=(Shared &&other) noexcept
    {
        std::swap(m_object, other.m_object);
        return *this;
    }
    ~Shared()
    {
        if (m_object != nullptr) {
            g_object_unref(m_object);
        }
    }
    [[nodiscard]] T *get() const { return m_object; }

private:
    T *m_object = nullptr;
};

struct Free {
    void operator()(gpointer memory) const { g_free(memory); }
};
using Chars = std::unique_ptr<char, Free>;

struct FreeStrv {
    void operator()(char **strv) const { g_strfreev(strv); }
};
using Strv = std::unique_ptr<char *, FreeStrv>;

// a GError** to pass in, freed with the holder
class Error
{
public:
    Error() = default;
    Error(const Error &) = delete;
    Error &operator=(const Error &) = delete;
    Error(Error &&) = delete;
    Error &operator=(Error &&) = delete;
    ~Error() { clear(); }

    GError **out()
    {
        clear();
        return &m_error;
    }
    [[nodiscard]] bool isSet() const { return m_error != nullptr; }
    [[nodiscard]] bool is(GIOErrorEnum code) const { return g_error_matches(m_error, G_IO_ERROR, code) != FALSE; }
    [[nodiscard]] QString message() const { return m_error != nullptr ? QString::fromUtf8(m_error->message) : QString(); }
    void clear()
    {
        if (m_error != nullptr) {
            g_error_free(m_error);
            m_error = nullptr;
        }
    }

private:
    GError *m_error = nullptr;
};

// a file's name bytes as text the way GLib shows them (invalid UTF-8 stays visible, escaped)
inline QString text(const char *utf8) { return utf8 != nullptr ? QString::fromUtf8(utf8) : QString(); }

} // namespace Oblio::Core::Gio
