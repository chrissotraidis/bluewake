// SPDX-License-Identifier: GPL-3.0-or-later
// Mouse buttons and keyboard keys for the GameCube buttons, for the desktop
// menus (Mac and Windows). The mouse part is plain C, for mouse_camera.c,
// which presses the chosen buttons while the mouse is the camera; the keyboard
// part and the menu rows are C++.
//
//   BLUEWAKE_MOUSE_BUTTONS=A,-,B,-,-   left, middle, right, back and forward
//                                      side buttons: A B X Y Z L R Start or -
//                                      (nothing); "" is the default, left A
//   BLUEWAKE_KEY_MAP=13,14,24,12,20,8,21,40,26,22,4,7,23,10,9,11,82,81,80,79,44,225
//                                      SDL scancodes for A B X Y Z L R Start,
//                                      Move (up/down/left/right), Camera
//                                      (up/down/left/right), D-pad
//                                      (up/down/left/right), Jump and Sprint;
//                                      "" is the default, -1 is no key; older
//                                      8-key values are upgraded in place.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

enum { BW_MOUSE_BUTTONS = 5, BW_MOUSE_CHOICES = 9 };

// Mouse button i is SDL button i + 1 (SDL_BUTTON_LEFT, _MIDDLE, _RIGHT, _X1, _X2).
static inline const char* bw_mouse_button_name(int i) {
    static const char* const names[BW_MOUSE_BUTTONS] = {"Left button", "Middle button (wheel click)",
                                                        "Right button", "Back side button",
                                                        "Forward side button"};
    return i >= 0 && i < BW_MOUSE_BUTTONS ? names[i] : "";
}
static inline const char* bw_mouse_choice_token(int c) {
    static const char* const tokens[BW_MOUSE_CHOICES] = {"-", "A", "B", "X", "Y", "Z", "L", "R", "Start"};
    return c >= 0 && c < BW_MOUSE_CHOICES ? tokens[c] : "-";
}
// The GameCube pad bits (PAD_BUTTON_A ...): A B X Y, Z, L, R, Start.
static inline unsigned short bw_mouse_choice_pad(int c) {
    static const unsigned short bits[BW_MOUSE_CHOICES] = {0x0000, 0x0100, 0x0200, 0x0400, 0x0800,
                                                          0x0010, 0x0040, 0x0020, 0x1000};
    return c >= 0 && c < BW_MOUSE_CHOICES ? bits[c] : 0;
}

typedef struct {
    int choice[BW_MOUSE_BUTTONS];
} BwMouseMap;

static inline BwMouseMap bw_mouse_map_default(void) {
    BwMouseMap map = {{1, 0, 0, 0, 0}};  // left click is A, as it has been
    return map;
}

static inline bool bw_mouse_map_is_default(const BwMouseMap* map) {
    const BwMouseMap fallback = bw_mouse_map_default();
    return memcmp(map, &fallback, sizeof fallback) == 0;
}

// NULL, "" or a malformed value: the default (and false).
static inline bool bw_mouse_map_parse(const char* text, BwMouseMap* map) {
    *map = bw_mouse_map_default();
    if (text == NULL || text[0] == '\0')
        return false;
    BwMouseMap parsed;
    const char* at = text;
    for (int i = 0; i < BW_MOUSE_BUTTONS; i++) {
        const char* end = strchr(at, ',');
        const size_t length = end != NULL ? (size_t)(end - at) : strlen(at);
        if ((end == NULL) != (i == BW_MOUSE_BUTTONS - 1))
            return false;
        parsed.choice[i] = -1;
        for (int c = 0; c < BW_MOUSE_CHOICES; c++)
            if (strlen(bw_mouse_choice_token(c)) == length && strncmp(at, bw_mouse_choice_token(c), length) == 0)
                parsed.choice[i] = c;
        if (parsed.choice[i] < 0)
            return false;
        at = end != NULL ? end + 1 : at + length;
    }
    *map = parsed;
    return true;
}

// The default is written as nothing.
static inline void bw_mouse_map_format(const BwMouseMap* map, char* out, size_t size) {
    if (size == 0)
        return;
    out[0] = '\0';
    if (bw_mouse_map_is_default(map))
        return;
    snprintf(out, size, "%s,%s,%s,%s,%s", bw_mouse_choice_token(map->choice[0]),
             bw_mouse_choice_token(map->choice[1]), bw_mouse_choice_token(map->choice[2]),
             bw_mouse_choice_token(map->choice[3]), bw_mouse_choice_token(map->choice[4]));
}

#ifdef __cplusplus
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_scancode.h>
#include <dolphin/pad.h>
#include <climits>
#include <cstdlib>
#include <string>

enum BwKeyControl {
    // Existing 8 GameCube buttons kept in indices 0..7 so older 8-value
    // BLUEWAKE_KEY_MAP settings upgrade without losing custom bindings.
    BW_KEY_A = 0,
    BW_KEY_B = 1,
    BW_KEY_X = 2,
    BW_KEY_Y = 3,
    BW_KEY_Z = 4,
    BW_KEY_L = 5,
    BW_KEY_R = 6,
    BW_KEY_START = 7,
    BW_KEY_MOVE_UP = 8,
    BW_KEY_MOVE_DOWN = 9,
    BW_KEY_MOVE_LEFT = 10,
    BW_KEY_MOVE_RIGHT = 11,
    BW_KEY_CAM_UP = 12,
    BW_KEY_CAM_DOWN = 13,
    BW_KEY_CAM_LEFT = 14,
    BW_KEY_CAM_RIGHT = 15,
    BW_KEY_DPAD_UP = 16,
    BW_KEY_DPAD_DOWN = 17,
    BW_KEY_DPAD_LEFT = 18,
    BW_KEY_DPAD_RIGHT = 19,
    BW_KEY_JUMP = 20,
    BW_KEY_SPRINT = 21,
    BW_KEY_COUNT = 22,
};

enum { BW_KEY_BUTTONS = 8 };

inline const char* const kBwKeyLabels[BW_KEY_COUNT] = {
    "GameCube A",   "GameCube B",   "GameCube X",   "GameCube Y",   "GameCube Z",  "GameCube L",
    "GameCube R",   "GameCube Start",
    "Move up",      "Move down",    "Move left",    "Move right",
    "Camera up",    "Camera down",  "Camera left",  "Camera right",
    "D-pad up",     "D-pad down",   "D-pad left",   "D-pad right",
    "Jump",         "Sprint",
};
inline constexpr PADButton kBwKeyPad[BW_KEY_BUTTONS] = {PAD_BUTTON_A,  PAD_BUTTON_B,  PAD_BUTTON_X,
                                                        PAD_BUTTON_Y,  PAD_TRIGGER_Z, PAD_TRIGGER_L,
                                                        PAD_TRIGGER_R, PAD_BUTTON_START};
// Today's keyboard defaults (aurora_input.cpp, jump_button.c, sprint.c).
inline constexpr int kBwKeyDefault[BW_KEY_COUNT] = {
    SDL_SCANCODE_J,     SDL_SCANCODE_K,      SDL_SCANCODE_U,    SDL_SCANCODE_I,
    SDL_SCANCODE_Q,     SDL_SCANCODE_E,      SDL_SCANCODE_R,    SDL_SCANCODE_RETURN,
    SDL_SCANCODE_W,     SDL_SCANCODE_S,      SDL_SCANCODE_A,    SDL_SCANCODE_D,
    SDL_SCANCODE_T,     SDL_SCANCODE_G,      SDL_SCANCODE_F,    SDL_SCANCODE_H,
    SDL_SCANCODE_UP,    SDL_SCANCODE_DOWN,   SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT,
    SDL_SCANCODE_SPACE, SDL_SCANCODE_LSHIFT,
};

struct BwKeyMap {
    int scancode[BW_KEY_COUNT];
};

enum BwKeyClearReason {
    BW_KEY_OK = 0,
    BW_KEY_UNBOUND = 1,       // explicitly saved as -1 (PAD_KEY_INVALID)
    BW_KEY_BAD_RESERVED = 2,  // saved key is reserved or out of range
    BW_KEY_BAD_DUPLICATE = 3, // saved key duplicates an earlier control
};

enum BwKeyPickResult {
    BW_KEY_PICK_RESERVED = 0,
    BW_KEY_PICK_UNCHANGED = 1,
    BW_KEY_PICK_APPLIED = 2,
    BW_KEY_PICK_CONFLICT = 3,
};

struct BwKeyConflict {
    int target = -1;
    int holder = -1;
    int scancode = PAD_KEY_INVALID;
};

inline BwKeyMap bw_key_map_default() {
    BwKeyMap map;
    for (int i = 0; i < BW_KEY_COUNT; i++)
        map.scancode[i] = kBwKeyDefault[i];
    return map;
}

// Reserve only what has to stay reserved: Esc for the menu, F1-F12 for
// BlueWake's hotkeys, and Alt / Cmd (Win) for system shortcuts (#683).
inline bool bw_key_allowed(int scancode) {
    if (scancode <= SDL_SCANCODE_UNKNOWN || scancode >= SDL_SCANCODE_COUNT)
        return false;
    if (scancode >= SDL_SCANCODE_F1 && scancode <= SDL_SCANCODE_F12)
        return false;
    switch (scancode) {
    case SDL_SCANCODE_ESCAPE:
    case SDL_SCANCODE_LALT:
    case SDL_SCANCODE_RALT:
    case SDL_SCANCODE_LGUI:
    case SDL_SCANCODE_RGUI:
        return false;
    default:
        return true;
    }
}

inline int bw_key_map_find(const BwKeyMap& map, int scancode, int except_index = -1) {
    if (scancode == PAD_KEY_INVALID)
        return -1;
    for (int i = 0; i < BW_KEY_COUNT; i++)
        if (i != except_index && map.scancode[i] == scancode)
            return i;
    return -1;
}

// "" or a malformed value: the default (and false). Accepts either the full
// 22-control map or the older 8-button map (keeping defaults for movement,
// camera, D-pad, jump and sprint unless one of the saved 8 buttons claimed
// that key). A reserved key or a duplicate leaves only that control with no
// key (PAD_KEY_INVALID); the others keep theirs (#683).
inline bool bw_key_map_parse(const std::string& text, BwKeyMap* map, BwKeyClearReason* reasons = nullptr) {
    *map = bw_key_map_default();
    if (reasons != nullptr)
        for (int i = 0; i < BW_KEY_COUNT; i++)
            reasons[i] = BW_KEY_OK;
    if (text.empty())
        return false;

    int parsed[BW_KEY_COUNT];
    int count = 0;
    const char* cursor = text.c_str();
    while (count < BW_KEY_COUNT) {
        if (*cursor == '\0' || *cursor == ',' || *cursor == ' ' || *cursor == '\t')
            return false;
        char* end = nullptr;
        const long value = std::strtol(cursor, &end, 10);
        if (end == cursor || value < INT_MIN || value > INT_MAX)
            return false;
        parsed[count++] = static_cast<int>(value);
        if (*end == '\0') {
            cursor = end;
            break;
        }
        if (*end != ',')
            return false;
        cursor = end + 1;
        if (*cursor == '\0')
            return false;
    }
    if (*cursor != '\0' || (count != BW_KEY_COUNT && count != BW_KEY_BUTTONS))
        return false;

    auto assign_slot = [&](int i, int value) {
        if (value == PAD_KEY_INVALID) {
            map->scancode[i] = PAD_KEY_INVALID;
            if (reasons != nullptr)
                reasons[i] = BW_KEY_UNBOUND;
            return;
        }
        if (!bw_key_allowed(value)) {
            map->scancode[i] = PAD_KEY_INVALID;
            if (reasons != nullptr)
                reasons[i] = BW_KEY_BAD_RESERVED;
            return;
        }
        for (int j = 0; j < i; j++) {
            if (map->scancode[j] == value) {
                map->scancode[i] = PAD_KEY_INVALID;
                if (reasons != nullptr)
                    reasons[i] = BW_KEY_BAD_DUPLICATE;
                return;
            }
        }
        map->scancode[i] = value;
        if (reasons != nullptr)
            reasons[i] = BW_KEY_OK;
    };

    for (int i = 0; i < count; i++)
        assign_slot(i, parsed[i]);

    // Legacy 8-button map: keep defaults for 8..21 unless an explicit saved
    // button in 0..7 claimed that default key.
    if (count == BW_KEY_BUTTONS) {
        for (int i = BW_KEY_BUTTONS; i < BW_KEY_COUNT; i++) {
            for (int j = 0; j < BW_KEY_BUTTONS; j++) {
                if (map->scancode[j] != PAD_KEY_INVALID && map->scancode[j] == map->scancode[i]) {
                    map->scancode[i] = PAD_KEY_INVALID;
                    if (reasons != nullptr)
                        reasons[i] = BW_KEY_BAD_DUPLICATE;
                    break;
                }
            }
        }
    }
    return true;
}

inline std::string bw_key_map_format(const BwKeyMap& map) {
    bool is_default = true;
    for (int i = 0; i < BW_KEY_COUNT; i++) {
        if (map.scancode[i] != kBwKeyDefault[i]) {
            is_default = false;
            break;
        }
    }
    if (is_default)
        return "";
    std::string out;
    out.reserve(BW_KEY_COUNT * 4);
    for (int i = 0; i < BW_KEY_COUNT; i++) {
        if (i > 0)
            out.push_back(',');
        out += std::to_string(map.scancode[i]);
    }
    return out;
}

// Give control `index` the key, swapping with whichever control already held it.
inline void bw_key_map_set(BwKeyMap* map, int index, int scancode) {
    if (index < 0 || index >= BW_KEY_COUNT)
        return;
    const int previous = map->scancode[index];
    if (scancode != PAD_KEY_INVALID) {
        for (int i = 0; i < BW_KEY_COUNT; i++)
            if (i != index && map->scancode[i] == scancode)
                map->scancode[i] = previous;
    }
    map->scancode[index] = scancode;
}

// Clear a single control to no key.
inline void bw_key_map_clear(BwKeyMap* map, int index) {
    if (index >= 0 && index < BW_KEY_COUNT)
        map->scancode[index] = PAD_KEY_INVALID;
}

// Try to assign `scancode` to `target`. If another control holds `scancode`,
// leave the map unchanged and fill `conflict` so the UI can offer Swap or Clear.
inline BwKeyPickResult bw_key_map_pick(BwKeyMap* map, int target, int scancode, BwKeyConflict* conflict) {
    if (conflict != nullptr)
        *conflict = {};
    if (target < 0 || target >= BW_KEY_COUNT || !bw_key_allowed(scancode))
        return BW_KEY_PICK_RESERVED;
    if (map->scancode[target] == scancode)
        return BW_KEY_PICK_UNCHANGED;
    const int holder = bw_key_map_find(*map, scancode, target);
    if (holder >= 0) {
        if (conflict != nullptr) {
            conflict->target = target;
            conflict->holder = holder;
            conflict->scancode = scancode;
        }
        return BW_KEY_PICK_CONFLICT;
    }
    map->scancode[target] = scancode;
    return BW_KEY_PICK_APPLIED;
}

inline bool bw_key_map_resolve_swap(BwKeyMap* map, BwKeyConflict* conflict) {
    if (conflict == nullptr || conflict->target < 0 || conflict->target >= BW_KEY_COUNT ||
        conflict->holder < 0 || conflict->holder >= BW_KEY_COUNT || !bw_key_allowed(conflict->scancode))
        return false;
    const int previous = map->scancode[conflict->target];
    map->scancode[conflict->target] = conflict->scancode;
    map->scancode[conflict->holder] = previous;
    *conflict = {};
    return true;
}

inline bool bw_key_map_resolve_clear(BwKeyMap* map, BwKeyConflict* conflict) {
    if (conflict == nullptr || conflict->target < 0 || conflict->target >= BW_KEY_COUNT ||
        conflict->holder < 0 || conflict->holder >= BW_KEY_COUNT || !bw_key_allowed(conflict->scancode))
        return false;
    map->scancode[conflict->target] = conflict->scancode;
    map->scancode[conflict->holder] = PAD_KEY_INVALID;
    *conflict = {};
    return true;
}

// Keep Right Shift working as a secondary Sprint key when Sprint stays on
// Left Shift and no other control has claimed Right Shift.
inline int bw_key_map_sprint_alt(const BwKeyMap& map) {
    if (map.scancode[BW_KEY_SPRINT] == SDL_SCANCODE_LSHIFT &&
        bw_key_map_find(map, SDL_SCANCODE_RSHIFT) < 0)
        return SDL_SCANCODE_RSHIFT;
    return PAD_KEY_INVALID;
}

inline const char* bw_key_name(int scancode) {
    if (scancode == PAD_KEY_INVALID)
        return "None";
    const char* name = SDL_GetScancodeName(static_cast<SDL_Scancode>(scancode));
    return name != nullptr && name[0] != '\0' ? name : "?";
}

// Once the pad's keyboard bindings exist (RecompCore installs the defaults at
// start). L and R are a button and an analog trigger each: both follow.
inline bool bw_apply_key_map(unsigned port, const BwKeyMap& map) {
    u32 count = 0;
    if (PADGetKeyButtonBindings(port, &count) == nullptr)
        return false;
    for (int i = 0; i < BW_KEY_BUTTONS; i++)
        PADSetKeyButtonBinding(port, PADKeyButtonBinding{map.scancode[i], kBwKeyPad[i]});
    PADSetKeyButtonBinding(port, PADKeyButtonBinding{map.scancode[BW_KEY_DPAD_UP], PAD_BUTTON_UP});
    PADSetKeyButtonBinding(port, PADKeyButtonBinding{map.scancode[BW_KEY_DPAD_DOWN], PAD_BUTTON_DOWN});
    PADSetKeyButtonBinding(port, PADKeyButtonBinding{map.scancode[BW_KEY_DPAD_LEFT], PAD_BUTTON_LEFT});
    PADSetKeyButtonBinding(port, PADKeyButtonBinding{map.scancode[BW_KEY_DPAD_RIGHT], PAD_BUTTON_RIGHT});
    PADSetKeyAxisBinding(port, PADKeyAxisBinding{map.scancode[BW_KEY_MOVE_UP], PAD_AXIS_LEFT_Y_POS, 32767});
    PADSetKeyAxisBinding(port, PADKeyAxisBinding{map.scancode[BW_KEY_MOVE_DOWN], PAD_AXIS_LEFT_Y_NEG, 32767});
    PADSetKeyAxisBinding(port, PADKeyAxisBinding{map.scancode[BW_KEY_MOVE_LEFT], PAD_AXIS_LEFT_X_NEG, 32767});
    PADSetKeyAxisBinding(port, PADKeyAxisBinding{map.scancode[BW_KEY_MOVE_RIGHT], PAD_AXIS_LEFT_X_POS, 32767});
    PADSetKeyAxisBinding(port, PADKeyAxisBinding{map.scancode[BW_KEY_CAM_UP], PAD_AXIS_RIGHT_Y_POS, 32767});
    PADSetKeyAxisBinding(port, PADKeyAxisBinding{map.scancode[BW_KEY_CAM_DOWN], PAD_AXIS_RIGHT_Y_NEG, 32767});
    PADSetKeyAxisBinding(port, PADKeyAxisBinding{map.scancode[BW_KEY_CAM_LEFT], PAD_AXIS_RIGHT_X_NEG, 32767});
    PADSetKeyAxisBinding(port, PADKeyAxisBinding{map.scancode[BW_KEY_CAM_RIGHT], PAD_AXIS_RIGHT_X_POS, 32767});
    PADSetKeyAxisBinding(port, PADKeyAxisBinding{map.scancode[BW_KEY_L], PAD_AXIS_TRIGGER_L, 32767});
    PADSetKeyAxisBinding(port, PADKeyAxisBinding{map.scancode[BW_KEY_R], PAD_AXIS_TRIGGER_R, 32767});
    return true;
}

#ifdef IMGUI_VERSION
// The menu rows for the keyboard: every remappable control in one list, with
// conflict handling (Swap or Clear) instead of blocking keys (#683).
inline bool bw_key_map_ui(BwKeyMap* map) {
    static int capturing = -1, last_frame = -10, done_frame = -10;
    static bool held[SDL_SCANCODE_COUNT];
    static bool refused;
    static BwKeyConflict conflict;
    const int frame = ImGui::GetFrameCount();
    if (last_frame != frame - 1) {
        capturing = -1;  // the menu or this section was closed
        conflict = {};
        refused = false;
    }
    last_frame = frame;
    bool changed = false;
    int count = 0;
    const bool* keys = SDL_GetKeyboardState(&count);
    if (count > SDL_SCANCODE_COUNT)
        count = SDL_SCANCODE_COUNT;
    if (capturing >= 0 && keys != nullptr) {
        for (int key = SDL_SCANCODE_A; key < count; key++) {
            if (keys[key] && !held[key] && capturing >= 0) {
                const BwKeyPickResult result = bw_key_map_pick(map, capturing, key, &conflict);
                if (result == BW_KEY_PICK_APPLIED) {
                    capturing = -1;
                    done_frame = frame;
                    refused = false;
                    changed = true;
                } else if (result == BW_KEY_PICK_UNCHANGED) {
                    capturing = -1;
                    done_frame = frame;
                    refused = false;
                } else if (result == BW_KEY_PICK_CONFLICT) {
                    capturing = -1;
                    done_frame = frame;
                    refused = false;
                } else {
                    refused = true;
                }
            }
            held[key] = keys[key];
        }
    }
    static const struct {
        const char* title;
        int first, last;
    } kGroups[] = {
        {"Buttons", BW_KEY_A, BW_KEY_START},
        {"Movement (Control stick)", BW_KEY_MOVE_UP, BW_KEY_MOVE_RIGHT},
        {"Camera (C-stick)", BW_KEY_CAM_UP, BW_KEY_CAM_RIGHT},
        {"D-pad", BW_KEY_DPAD_UP, BW_KEY_DPAD_RIGHT},
        {"Jump & Sprint", BW_KEY_JUMP, BW_KEY_SPRINT},
    };
    for (const auto& group : kGroups) {
        ImGui::SeparatorText(group.title);
        for (int i = group.first; i <= group.last; i++) {
            ImGui::PushID(i);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(kBwKeyLabels[i]);
            ImGui::SameLine(ImGui::GetFontSize() * 9);
            const char* label = capturing == i ? "Press a key..." : bw_key_name(map->scancode[i]);
            if (ImGui::Button(label, ImVec2(ImGui::GetFontSize() * 9, 0)) && frame != done_frame) {
                capturing = i;
                conflict = {};
                refused = false;
                for (int key = 0; key < SDL_SCANCODE_COUNT; key++)
                    held[key] = keys != nullptr && key < count && keys[key];
            }
            if (map->scancode[i] != PAD_KEY_INVALID) {
                ImGui::SameLine();
                if (ImGui::SmallButton("Clear")) {
                    bw_key_map_clear(map, i);
                    if (capturing == i)
                        capturing = -1;
                    if (conflict.target == i || conflict.holder == i)
                        conflict = {};
                    changed = true;
                }
            }
            ImGui::PopID();
        }
    }
    if (capturing >= 0) {
        ImGui::TextWrapped("%s", refused ? "Esc, F1-F12, Alt and Cmd/Win stay reserved for the menu and system "
                                           "shortcuts. Press another key."
                                         : "Press the key for this control.");
        if (ImGui::SmallButton("Cancel"))
            capturing = -1;
        ImGui::SameLine();
    } else if (conflict.target >= 0 && conflict.holder >= 0) {
        ImGui::Separator();
        ImGui::TextWrapped("%s is already used by %s.", bw_key_name(conflict.scancode),
                           kBwKeyLabels[conflict.holder]);
        char clear_label[96];
        std::snprintf(clear_label, sizeof clear_label, "Clear %s", kBwKeyLabels[conflict.holder]);
        if (map->scancode[conflict.target] != PAD_KEY_INVALID) {
            char swap_label[96];
            std::snprintf(swap_label, sizeof swap_label, "Swap (%s gets %s)", kBwKeyLabels[conflict.holder],
                          bw_key_name(map->scancode[conflict.target]));
            if (ImGui::SmallButton(swap_label)) {
                changed |= bw_key_map_resolve_swap(map, &conflict);
                done_frame = frame;
            }
            ImGui::SameLine();
        }
        if (ImGui::SmallButton(clear_label)) {
            changed |= bw_key_map_resolve_clear(map, &conflict);
            done_frame = frame;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Cancel"))
            conflict = {};
        ImGui::Spacing();
    }
    if (ImGui::SmallButton("Reset keys")) {
        *map = bw_key_map_default();
        capturing = -1;
        conflict = {};
        refused = false;
        changed = true;
    }
    return changed;
}

// The menu rows for the mouse: what each button presses while the mouse is the
// camera. True when the map changed.
inline bool bw_mouse_map_ui(BwMouseMap* map) {
    static const char* const choices[BW_MOUSE_CHOICES] = {"Nothing", "A", "B", "X", "Y",
                                                          "Z", "L", "R", "Start"};
    bool changed = false;
    for (int i = 0; i < BW_MOUSE_BUTTONS; i++) {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9);
        changed |= ImGui::Combo(bw_mouse_button_name(i), &map->choice[i], choices, BW_MOUSE_CHOICES);
    }
    if (ImGui::SmallButton("Reset mouse buttons")) {
        *map = bw_mouse_map_default();
        changed = true;
    }
    return changed;
}

// Two columns, what and how, unwrapped: in a tab that wraps its text, columns
// that fit their text otherwise shrink to a letter each.
template <size_t N>
inline void bw_controls_table(const char* id, const char* const (&rows)[N][2]) {
    ImGui::PushTextWrapPos(-1.0f);
    if (ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingFixedFit)) {
        for (const auto& row : rows) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row[0]);
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", row[1]);
        }
        ImGui::EndTable();
    }
    ImGui::PopTextWrapPos();
}

// A controller's own controls (beside the game's), for both desktop menus.
inline void bw_controller_table() {
    static const char* const rows[][2] = {
        {"Jump", "Left bumper"},
        {"Sprint", "Click the left stick (until Link stops)"},
        {"Camera and aiming", "Right stick"},
        {"First person", "Click the right stick (again to come back out)"},
        {"Camera zoom", "Hold the right-stick click and move it up or down, on foot and on the boat (if it's on above)"},
        {"Telescope, Picto Box", "Right stick aims; left stick or D-pad zooms"},
        {"Settings", "Back (View on Xbox, Share or Create on PlayStation), when you let go of it"},
        {"Save state / load it", "Hold Back and press X / Y"},
    };
    bw_controls_table("controller", rows);
}

// The keyboard's controls with the keys as they are now (every remapped control
// shows its current key), for both desktop menus' Controls tab.
inline void bw_keyboard_table(const BwKeyMap& keys) {
    char stick[96], cstick[96], dpad[96], face[96], shoulder[96], sprint[64];
    std::snprintf(stick, sizeof stick, "%s  %s  %s  %s", bw_key_name(keys.scancode[BW_KEY_MOVE_UP]),
                  bw_key_name(keys.scancode[BW_KEY_MOVE_LEFT]), bw_key_name(keys.scancode[BW_KEY_MOVE_DOWN]),
                  bw_key_name(keys.scancode[BW_KEY_MOVE_RIGHT]));
    std::snprintf(cstick, sizeof cstick, "%s  %s  %s  %s", bw_key_name(keys.scancode[BW_KEY_CAM_UP]),
                  bw_key_name(keys.scancode[BW_KEY_CAM_LEFT]), bw_key_name(keys.scancode[BW_KEY_CAM_DOWN]),
                  bw_key_name(keys.scancode[BW_KEY_CAM_RIGHT]));
    std::snprintf(dpad, sizeof dpad, "%s  %s  %s  %s", bw_key_name(keys.scancode[BW_KEY_DPAD_UP]),
                  bw_key_name(keys.scancode[BW_KEY_DPAD_DOWN]), bw_key_name(keys.scancode[BW_KEY_DPAD_LEFT]),
                  bw_key_name(keys.scancode[BW_KEY_DPAD_RIGHT]));
    std::snprintf(face, sizeof face, "%s  %s  %s  %s", bw_key_name(keys.scancode[BW_KEY_A]),
                  bw_key_name(keys.scancode[BW_KEY_B]), bw_key_name(keys.scancode[BW_KEY_X]),
                  bw_key_name(keys.scancode[BW_KEY_Y]));
    std::snprintf(shoulder, sizeof shoulder, "%s  %s  %s", bw_key_name(keys.scancode[BW_KEY_L]),
                  bw_key_name(keys.scancode[BW_KEY_R]), bw_key_name(keys.scancode[BW_KEY_Z]));
    if (keys.scancode[BW_KEY_SPRINT] == PAD_KEY_INVALID)
        std::snprintf(sprint, sizeof sprint, "None");
    else
        std::snprintf(sprint, sizeof sprint, "%s (held)", bw_key_name(keys.scancode[BW_KEY_SPRINT]));
    const char* const rows[][2] = {
        {"Control stick", stick}, {"C-stick", cstick}, {"D-pad", dpad},
        {"A  B  X  Y", face}, {"L  R  Z", shoulder}, {"START", bw_key_name(keys.scancode[BW_KEY_START])},
        {"Jump", bw_key_name(keys.scancode[BW_KEY_JUMP])}, {"Sprint", sprint},
        {"Camera zoom", "Mouse wheel, while the mouse is the camera"},
        {"Settings", "F1 or Esc"}, {"HD look", "F2"}, {"Save state / load it", "F5 / F8"},
        {"Stage select", "F7"}, {"Frame rate", "F9"}, {"Smooth Motion", "F10"},
        {"Fullscreen", "F11 or Alt+Enter"},
    };
    bw_controls_table("keys", rows);
}
#endif  // IMGUI_VERSION
#endif  // __cplusplus
