#pragma once

#include <string>

enum class ENotice {
    Warning,
    Error,
};

// A Hyprland notification; safe in a paused copy too.
void notify(ENotice kind, const std::string& text);
