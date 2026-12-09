#pragma once

#include <cstdint>
#include <string>

enum class ENotice : uint8_t {
    Warning,
    Error,
};

// A Hyprland notification; safe in a paused copy too.
void notify(ENotice kind, const std::string& text);
