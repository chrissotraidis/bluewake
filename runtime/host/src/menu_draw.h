// SPDX-License-Identifier: GPL-3.0-or-later
// Drawing a tab from settings_table.h, shared by every desktop menu: the Mac
// and Linux one (settings_menu.cpp) and the Windows one (win_settings.cpp).
//
// The table says what a setting is and how it is drawn; this says how to draw
// it. What differs between the two menus is behind five hooks each one
// defines: reading and writing a setting, saying it changed, drawing the rows
// that have a control of their own, and the shared widgets' own helpers.
#pragma once
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "menu_shared.h"
#include "language.h"
#include "settings_table.h"

namespace bw_menu {

// Defined by each menu, which holds its own settings and its own idea of when
// a change has to be written or waits for the next launch.
std::string get(const char* key, const char* fallback); // the setting's value
void put(const char* key, const std::string& value);    // set it, for the game and the file
void changed(const bw_settings::Setting& setting);      // it was just edited
bool custom(const bw_settings::Setting& setting);       // a row with a control of its own: drawn?
// "(next launch)" beside a row, when this menu takes the setting at the next
// launch: the table's next_launch, and on Windows a few more (win_settings.cpp).
void next_launch_note(const bw_settings::Setting& setting);
// What a list of choices offers: what is shown, what is stored, how many.
// Kept per menu because some of it comes from Aurora's own headers.
bool choices(const char* key, const char* const** shown, const char* const** stored, int* count);

inline bool on(const char* key, bool fallback) {
    return bw_settings::switch_on(get(key, fallback ? "1" : "0").c_str(), fallback);
}

// The setting named `key`, or a complaint and a blank: an unknown name is a
// mistake in the menu, not something a player can reach.
inline const bw_settings::Setting& setting(const char* key) {
    static const bw_settings::Setting kMissing{.label = "?"};
    const bw_settings::Setting* found = bw_settings::find(key);
    if (found == nullptr)
        std::fprintf(stderr, "[settings] %s is not in settings_table.h\n", key);
    return found != nullptr ? *found : kMissing;
}

// A switch with its label and default from the table: true when the player
// moved it, and *value is where it now stands.
inline bool draw_switch(const bw_settings::Setting& s, bool* value) {
    *value = on(s.key, bw_settings::default_on(s));
    if (!bw_menu_checkbox(bw_lang::label(s), value))
        return false;
    put(s.key, *value ? "1" : "0");
    return true;
}

// A slider with its label, default, range and formats from the table.
inline bool draw_slider(const bw_settings::Setting& s) {
    const char* fallback_text = bw_settings::fallback_for(s);
    const float fallback = std::strtof(fallback_text, nullptr);
    float value = std::strtof(get(s.key, fallback_text).c_str(), nullptr);
    if (!(value > 0.f))
        value = fallback;
    const char* format = s.shown != nullptr ? s.shown : "%.2f";
    // A factor's bar moves over the factor shown, a step at a time; the file
    // keeps the stored value nearest it.
    if (s.doubles_every > 0.f) {
        float factor = bw_settings::factor_shown(s, value);
        if (!bw_menu_slider(bw_lang::label(s), &factor, bw_settings::factor_low(s), bw_settings::factor_high(s),
                            format, s.step))
            return false;
        value = bw_settings::factor_stored(s, factor);
    } else if (!bw_menu_slider(bw_lang::label(s), &value, s.low, s.high, format, s.step)) {
        return false;
    }
    char text[24];
    std::snprintf(text, sizeof text, s.stored != nullptr ? s.stored : "%.3f", value);
    put(s.key, text);
    return true;
}

inline void draw_control(const bw_settings::Setting& s);

// Why the row just drawn (a group) is greyed, for the pointer over it: a
// greyed item takes no hovering of its own, so an invisible button over the
// row does. A pad and the keyboard skip greyed rows; the switch that turns
// one on is beside it, or on another tab and named under it (draw_setting).
inline void greyed_why(const char* why) {
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImGui::SetCursorScreenPos(a);
    ImGui::InvisibleButton("##why", ImVec2(std::max(1.f, b.x - a.x), std::max(1.f, b.y - a.y)));
    if (ImGui::IsItemHovered())
        bw_menu_tooltip(why);
}

// What the slip under the list says about a row: its note, and that it is
// experimental. Why a greyed row is greyed is added as it is drawn.
inline std::string help_for(const bw_settings::Setting& s) {
    const char* note = bw_lang::note(s);
    std::string help = note != nullptr ? note : "";
    // The label a catalog gives the Experimental prefix moves with the line.
    if (const char* line = bw_lang::experimental(s))
        help += (help.empty() ? "" : "\n") + std::string(bw_lang::text("menu.experimental", "Experimental")) +
                ": " + line;
    return help;
}
inline const char* title_for(const bw_settings::Setting& s) {
    if (const char* label = bw_lang::label(s))
        return label;
    return s.pane != nullptr ? s.pane : "";
}

// One row: the control the table asks for and its next-launch note, lit when
// the cursor is on it, with its note on the slip. A setting nobody can change
// right now is drawn greyed, so the tab keeps its shape and the setting can be
// found; the slip says what turns it on (or what it is off for).
inline void draw_setting(const bw_settings::Setting& s) {
    if (s.control == bw_settings::Control::None)
        return;
    if (s.label == nullptr && s.control != bw_settings::Control::Custom)
        return;
    // The first switch along s.needs, and what that one needs in turn, that is
    // off: the aim speed needs "aims too", which needs the stick camera.
    const char* off_need = nullptr;
    for (const char* need = s.needs; need != nullptr && off_need == nullptr; need = setting(need).needs)
        if (!on(need, bw_settings::default_on(setting(need))))
            off_need = need;
    if (off_need == nullptr && s.needs_set != nullptr && get(s.needs_set, "").empty())
        off_need = s.needs_set;
    const bool waiting = off_need != nullptr;
    const bool overridden = s.dead_when != nullptr && !get(s.dead_when, "").empty();
    if (const char* heading = bw_lang::group(s)) {
        if (heading[0] == '\0') {
            ImGui::Separator();
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, bluewake_ui::palette::kGold);
            ImGui::SeparatorText(heading);
            ImGui::PopStyleColor();
        }
    }
    // The sentence comes from the catalog, with the switch's name in its one
    // %s: a translator moves that name wherever their language wants it.
    std::string help = help_for(s);
    std::string why;
    if (waiting)
        why = bw_lang::fill("menu.turn_on", "Turn on \"%s\" to change this.",
                            bw_lang::label(setting(off_need)));
    else if (overridden)
        why = bw_lang::fill("menu.off_while", "Off while \"%s\" is set.",
                            bw_lang::label(setting(s.dead_when)));
    if (!why.empty())
        help = why + (help.empty() ? "" : "\n" + help);
    bw_menu_row_begin();
    ImGui::BeginDisabled(waiting || overridden);
    draw_control(s);
    ImGui::EndDisabled();
    bw_menu_row_end(title_for(s), help.c_str());
    // A switch on another tab isn't beside the row, and a pad skips a greyed
    // row, so never lights it: the reason is a quiet line under it as well.
    if (waiting && setting(off_need).tab != s.tab)
        ImGui::TextDisabled("%s", why.c_str());
}

// The slip's height for a tab at this width: room for its longest note, so
// it doesn't jump as the cursor moves, and at least two lines.
inline float slip_height(bw_settings::Tab tab, float width) {
    const float line = ImGui::GetTextLineHeightWithSpacing();
    float most = line * 2.f;
    for (const bw_settings::Setting& s : bw_settings::kSettings) {
        if (s.tab != tab || s.control == bw_settings::Control::None)
            continue;
        const std::string help = help_for(s);
        float h = ImGui::CalcTextSize(title_for(s), nullptr, false, width).y;
        if (!help.empty())
            h += ImGui::GetStyle().ItemSpacing.y * 0.4f + ImGui::CalcTextSize(help.c_str(), nullptr, false, width).y;
        most = std::max(most, h);
    }
    return most;
}

// The row's control itself, its note and what a change does.
inline void draw_control(const bw_settings::Setting& s) {
    if (s.control == bw_settings::Control::Custom) {
        custom(s);
        return;
    }
    bool edited = false;
    switch (s.control) {
    case bw_settings::Control::Switch: {
        bool value = false;
        edited = draw_switch(s, &value);
        break;
    }
    case bw_settings::Control::Slider:
        edited = draw_slider(s);
        break;
    case bw_settings::Control::Chooser: {
        const char* const* shown = nullptr;
        const char* const* stored = nullptr;
        int count = 0;
        if (!choices(s.key, &shown, &stored, &count) || count <= 0)
            break;
        // A value that is none of the choices reads as the default.
        const std::string now = get(s.key, bw_settings::fallback_for(s));
        int index = 0;
        for (int i = 0; i < count; ++i)
            if (std::string(bw_settings::fallback_for(s)) == stored[i])
                index = i;
        for (int i = 0; i < count; ++i)
            if (now == stored[i])
                index = i;
        if (bw_menu_combo(bw_lang::label(s), &index, shown, count)) {
            put(s.key, stored[index]);
            edited = true;
        }
        break;
    }
    default:
        break;
    }
    next_launch_note(s);
    if (edited)
        changed(s);
}

// Every row of one tab, in the table's order. A pane's rows are drawn inside it,
// set in, while it is open. Experimental rows wait for the Mods tab's last
// section (draw_experimental), unless they are in a pane: there, the slip
// says they are experimental.
inline void draw_tab(bw_settings::Tab tab) {
    const char* pane = nullptr;
    bool open = false;
    for (const bw_settings::Setting& s : bw_settings::kSettings) {
        if (s.tab != tab || (s.experimental != nullptr && s.pane == nullptr))
            continue;
        // A pane's button is a row of its own, its name on the slip.
        if (s.pane != nullptr && (pane == nullptr || std::strcmp(pane, s.pane) != 0)) {
            bw_menu_row_begin();
            open = bw_menu_pane(s.pane);
            bw_menu_row_end(s.pane, "");
        }
        pane = s.pane;
        if (pane == nullptr) {
            draw_setting(s);
            continue;
        }
        if (!open)
            continue;
        ImGui::Indent();
        draw_setting(s);
        ImGui::Unindent();
    }
}

// The Experimental section: every row with an experimental line that is not
// in a pane, the slip saying what has not been checked yet.
inline void draw_experimental() {
    ImGui::PushStyleColor(ImGuiCol_Text, bluewake_ui::palette::kGold);
    ImGui::SeparatorText(bw_lang::text("menu.experimental", "Experimental"));
    ImGui::PopStyleColor();
    ImGui::TextDisabled("%s", bw_lang::text("menu.experimental_note", "Off by default, and still being checked."));
    for (const bw_settings::Setting& s : bw_settings::kSettings) {
        if (s.experimental == nullptr || s.pane != nullptr)
            continue;
        draw_setting(s);
    }
}

} // namespace bw_menu
