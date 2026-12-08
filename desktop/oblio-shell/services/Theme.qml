// SPDX-License-Identifier: GPL-3.0-or-later
// Oblio's look: light/dark mode, accent, the palette for both modes, fonts. The shell reads
// it directly; SystemTheme pushes it to GTK, icons, fonts, the terminal and Hyprland.
pragma Singleton

import QtQuick
import Quickshell

Singleton {
    id: t

    readonly property string defaultAccent: SettingsSchema.option("accent").default
    // the accent colors Settings offers (any other one through the picker)
    readonly property list<string> accentChoices: [defaultAccent, "#5b9cf5", "#a78bfa", "#f472b6", "#ef5350", "#fb923c", "#facc15", "#2dd4bf", "#e4e4e7"]
    readonly property bool dark: Settings.opts.themeMode !== "light"
    readonly property color accent: /^#[0-9a-fA-F]{6}$/.test(Settings.opts.accent) ? Settings.opts.accent : defaultAccent
    readonly property string accentHex: String(accent).slice(0, 7)
    // dark text on light accents, white on dark ones (apply-theme gets the same, for GTK)
    readonly property string accentFgHex: luminance(accent) > 0.45 ? "#1a1a1d" : "#ffffff"
    readonly property color accentFg: accentFgHex
    readonly property color accentHover: Qt.lighter(accent, 1.12)
    // the accent as text or an icon on the theme's surfaces: darkened when it's too light to read
    readonly property color accentText: !dark && luminance(accent) > 0.35 ? Qt.darker(accent, 1.9) : accent

    function luminance(c: color): real {
        const f = v => v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
        return 0.2126 * f(c.r) + 0.7152 * f(c.g) + 0.0722 * f(c.b)
    }
    function tint(c: color, a: real): color { return Qt.rgba(c.r, c.g, c.b, a) }

    // one size for every control (buttons, fields, dropdowns, segmented, chips), and how a
    // disabled one looks
    readonly property int controlHeight: 30
    readonly property real disabledOpacity: 0.4
    // motion: how long the shell's moves take at the animation speed set in Settings (0 with
    // animations off): ms(t) for a move that takes t ms at the shell's own pace; controls/Anim.qml
    // uses motionNormal, with one easing
    // speedFactor: how long animations take against their own pace (also Hyprland's, HyprConfig)
    readonly property real speedFactor: 100 / Math.max(10, Settings.opts.animationSpeed)
    readonly property real motion: Settings.opts.animations ? speedFactor : 0
    function ms(time: real): int { return Math.round(time * t.motion) }
    readonly property int motionQuick: ms(150)
    readonly property int motionNormal: ms(220)
    // type scale for the shell's own text
    readonly property int textCaption: 11
    readonly property int textLabel: 12
    readonly property int textBody: 13
    readonly property int textTitle: 14
    readonly property int textLarge: 16
    readonly property int textHeading: 22

    // edge panels' corners: roundness 0..100 % of fully round ends, for a thickness
    function rounded(percent: real, thick: real): int { return Math.round(percent / 100 * thick / 2) }

    // the settings' cards of rows (SettingGroup)
    readonly property int groupRadius: 14

    // spacing: steps of 4 px for new layouts; the named ones are the settings' own
    function space(n: real): real { return n * 4 }
    readonly property int pagePadding: 28       // a settings page from the panel's edges
    readonly property int groupSpacing: 22      // between the groups of a page
    readonly property int rowInset: 16          // a row's content from its card's edges
    readonly property int rowPadding: 13        // above and below a row's content

    // popup and menu rows: their heights, the room of their icon/text from the row's edge, and a
    // row's room from the card's edge; popup cards by width
    readonly property int popupRowHeight: 36
    readonly property int popupHeadingHeight: 26
    readonly property int popupItemHeight: 32   // a dropdown's choices
    readonly property int listRowHeight: 40     // rows with a subtitle or a control (ListRow)
    readonly property int popupRowInset: 12
    readonly property int popupInset: 8
    readonly property int popupWidthS: 240
    readonly property int popupWidthM: 320
    readonly property int popupWidthL: 380
    readonly property int popupWidthPower: 230  // the bar's power menu
    readonly property int menuWidthBar: 220     // the bar's right-click menu

    // corners of the shell's cards (settings, popovers, notifications, search); something
    // inside a card, padding away from its edge, follows the same curve with inner(padding)
    readonly property int radius: 22
    function inner(padding: real): real { return Math.max(4, t.radius - padding) }

    // surfaces: window-like backgrounds; card/hover/hairline sit on top of them. The shell's own
    // surfaces (bar, dock, menus ...) take theirs from their style (Styles.qml), in solid's color
    // unless the style has a tint of its own; popup is for lists and labels drawn inside them
    readonly property color background: dark ? "#141417" : "#f4f4f6"
    readonly property color solidDark: "#1c1c20"
    readonly property color solidLight: "#f2f2f4"
    readonly property color solid: dark ? solidDark : solidLight
    readonly property color popup: dark ? "#f4161619" : "#f8fbfbfc"
    readonly property color card: dark ? "#0dffffff" : "#b3ffffff"
    readonly property color hover: dark ? "#0fffffff" : "#0c000000"
    readonly property color hairline: dark ? "#17ffffff" : "#16000000"
    readonly property color border: dark ? "#24ffffff" : "#1f000000"
    readonly property color control: dark ? "#3a3a42" : "#d2d2d8"
    readonly property color knob: "#ffffff"
    readonly property color text: dark ? "#f2f2f5" : "#1c1c21"
    readonly property color subtext: dark ? "#9b9ba5" : "#6a6a74"
    readonly property color danger: dark ? "#ff8a8d" : "#d23a40"
    // filled danger buttons (close on a preview tile, trash): the same in both modes
    readonly property color dangerFill: "#e5484d"
    readonly property color dangerText: "#ffffff"
    readonly property color scrim: dark ? "#4d000000" : "#33000000"
    // the border Hyprland draws around windows (HyprConfig), also drawn by the dock's flights (Genie)
    readonly property color windowBorderActive: tint(accent, 0xee / 255)
    readonly property color windowBorderInactive: dark ? "#aa595959" : "#aab4b4bc"
    // text drawn straight on the wallpaper (the desktop's icon names): light in both modes, over a
    // soft dark shadow, like macOS
    readonly property color onWallpaper: "#ffffff"
    readonly property color wallpaperShadow: "#000000"

    // the font chosen in Settings, or Inter when it isn't installed (services/Fonts.qml)
    function installed(name: string, fallback: string): string { return Fonts.installed(name, fallback) }
    readonly property string fontUi: installed(Settings.opts.fontUi, "Inter")
    readonly property string fontMono: installed(Settings.opts.fontMono, "monospace")
    readonly property int fontSize: Settings.opts.fontSize
    // numbers (1920 × 1080, 165.01 Hz, 60 %, 90°) read best in the mono font
    function fontFor(text: string): string {
        return /^[-+]?\d[\d.,:×x ]*\s*(%|°|Hz|px|s|ms|pt)?$/.test(text.trim()) ? t.fontMono : t.fontUi
    }

    // ttf-nerd-fonts-symbols, or any other Nerd Font (Qt doesn't fall back to them by itself)
    readonly property string iconFont: Fonts.families.includes("Symbols Nerd Font") ? "Symbols Nerd Font" : Fonts.families.find(f => f.includes("Nerd Font")) ?? ""
}
