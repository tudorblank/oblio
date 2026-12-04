#pragma once

#include <array>
#include <string>
#include <string_view>
#include <format>
#include <utility>

// Whether the Hyprland headers oblio_glass was built against describe the
// running Hyprland. No Hyprland include, so it builds and tests standalone.
namespace HyprlandIdentity {

// "" and "unknown" name no build.
[[nodiscard]] constexpr bool isTag(std::string_view tag) noexcept {
    return !tag.empty() && tag != "unknown";
}

[[nodiscard]] constexpr bool isCommitHash(std::string_view hash) noexcept {
    if (hash.size() != 40)
        return false;
    for (const char character : hash)
        if (!((character >= '0' && character <= '9') || (character >= 'a' && character <= 'f')))
            return false;
    return true;
}

enum class EVerdict {
    Match,
    Mismatch,
    Unknown, // no usable tag or commit on one side
};

// Only the exact build: the same commit when both name one, else the same full tag
// (a patch release can change the ABI). commitOnly: Nix builds of hyprland-git report
// "v" + VERSION as their tag, so a build whose API changes between commits needs the commit.
[[nodiscard]] constexpr EVerdict compare(std::string_view builtTag, std::string_view builtHash, std::string_view runningTag, std::string_view runningHash,
                                         bool commitOnly = false) noexcept {
    if (isCommitHash(builtHash) && isCommitHash(runningHash))
        return builtHash == runningHash ? EVerdict::Match : EVerdict::Mismatch;
    if (commitOnly)
        return isCommitHash(builtHash) ? EVerdict::Mismatch : EVerdict::Unknown;
    if (isTag(builtTag) && isTag(runningTag))
        return builtTag == runningTag ? EVerdict::Match : EVerdict::Mismatch;
    return EVerdict::Unknown;
}

// "v0.57.2 (11cbc6c577b8)", or whichever half is known.
[[nodiscard]] inline std::string describe(std::string_view tag, std::string_view hash) {
    const std::string commit = isCommitHash(hash) ? std::string(hash.substr(0, 12)) : std::string();
    if (isTag(tag))
        return commit.empty() ? std::string(tag) : std::format("{} ({})", tag, commit);
    return commit.empty() ? std::string("unknown") : commit;
}

// "<commit>_aq_0.15_hu_0.14_hg_0.5_hc_0.1_hlg_0.6" -> "_aq_0.15_…": the
// library versions, without the commit.
[[nodiscard]] constexpr std::string_view dependencySuffix(std::string_view apiHash) noexcept {
    const auto at = apiHash.find("_aq_");
    return at == std::string_view::npos ? apiHash : apiHash.substr(at);
}

// Keys carry both underscores, so "_hg_" never matches inside "_hlg_".
[[nodiscard]] constexpr std::string_view dependencyVersion(std::string_view suffix, std::string_view key) noexcept {
    const auto at = suffix.find(key);
    if (at == std::string_view::npos)
        return {};
    const auto value = suffix.substr(at + key.size());
    return value.substr(0, value.find('_'));
}

// "aquamarine 0.15 -> 0.16, hyprlang 0.6 -> 0.7"
[[nodiscard]] inline std::string dependencyDifferences(std::string_view builtSuffix, std::string_view runningSuffix) {
    constexpr std::array<std::pair<std::string_view, std::string_view>, 5> LIBRARIES = {{
        {"_aq_", "aquamarine"}, {"_hu_", "hyprutils"}, {"_hg_", "hyprgraphics"}, {"_hc_", "hyprcursor"}, {"_hlg_", "hyprlang"},
    }};
    std::string out;
    for (const auto& [key, name] : LIBRARIES) {
        const auto built   = dependencyVersion(builtSuffix, key);
        const auto running = dependencyVersion(runningSuffix, key);
        if (built == running)
            continue;
        if (!out.empty())
            out += ", ";
        out += std::format("{} {} -> {}", name, built, running);
    }
    return out;
}

} // namespace HyprlandIdentity
