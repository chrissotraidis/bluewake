// Keyboard remapping (#683): allowed/reserved keys, unified 22-control defaults,
// legacy 8-button upgrade, single-bad-key clearing, conflict swap/clear/cancel,
// RecompCore PAD binding application, and settings.ini persistence.
#ifdef NDEBUG
#undef NDEBUG
#endif
#ifndef TARGET_PC
#define TARGET_PC 1
#endif
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

#include "../runtime/host/src/input_remap.h"

extern "C" const char* bluewake_game_options_describe(uint32_t, const char**, bool*, bool*) { return nullptr; }
#include "../runtime/host/src/desktop_settings.cpp"
namespace bw_platform {
std::string default_pack_folder() { return ""; }
}  // namespace bw_platform

namespace {

bool g_pad_ready = false;
PADKeyButtonBinding g_button_bindings[PAD_BUTTON_COUNT]{};
PADKeyAxisBinding g_axis_bindings[PAD_AXIS_COUNT]{};
int g_button_calls = 0;
int g_axis_calls = 0;

void reset_pad_stubs(bool ready) {
    g_pad_ready = ready;
    g_button_calls = 0;
    g_axis_calls = 0;
    const PADButton buttons[PAD_BUTTON_COUNT] = {
        PAD_BUTTON_A, PAD_BUTTON_B, PAD_BUTTON_X, PAD_BUTTON_Y, PAD_BUTTON_START, PAD_TRIGGER_Z,
        PAD_TRIGGER_L, PAD_TRIGGER_R, PAD_BUTTON_UP, PAD_BUTTON_DOWN, PAD_BUTTON_LEFT, PAD_BUTTON_RIGHT,
    };
    for (int i = 0; i < PAD_BUTTON_COUNT; ++i)
        g_button_bindings[i] = {PAD_KEY_INVALID, buttons[i]};
    for (int i = 0; i < PAD_AXIS_COUNT; ++i)
        g_axis_bindings[i] = {PAD_KEY_INVALID, static_cast<PADAxis>(i), 0};
}

int bound_button(PADButton b) {
    for (int i = 0; i < PAD_BUTTON_COUNT; ++i)
        if (g_button_bindings[i].padButton == b)
            return g_button_bindings[i].scancode;
    return -999;
}

PADKeyAxisBinding bound_axis(PADAxis a) {
    for (int i = 0; i < PAD_AXIS_COUNT; ++i)
        if (g_axis_bindings[i].padAxis == a)
            return g_axis_bindings[i];
    return {-999, a, 0};
}

}  // namespace

extern "C" PADKeyButtonBinding* PADGetKeyButtonBindings(u32 port, u32* buttonCount) {
    if (port != 0 || !g_pad_ready)
        return nullptr;
    if (buttonCount != nullptr)
        *buttonCount = PAD_BUTTON_COUNT;
    return g_button_bindings;
}

extern "C" BOOL PADSetKeyButtonBinding(u32 port, PADKeyButtonBinding binding) {
    if (port != 0 || !g_pad_ready)
        return FALSE;
    ++g_button_calls;
    for (int i = 0; i < PAD_BUTTON_COUNT; ++i) {
        if (g_button_bindings[i].padButton == binding.padButton) {
            g_button_bindings[i].scancode = binding.scancode;
            return TRUE;
        }
    }
    return FALSE;
}

extern "C" BOOL PADSetKeyAxisBinding(u32 port, PADKeyAxisBinding binding) {
    if (port != 0 || !g_pad_ready)
        return FALSE;
    ++g_axis_calls;
    for (int i = 0; i < PAD_AXIS_COUNT; ++i) {
        if (g_axis_bindings[i].padAxis == binding.padAxis) {
            g_axis_bindings[i] = binding;
            return TRUE;
        }
    }
    return FALSE;
}

int main() {
    // 1. Only essential keys stay reserved: Esc, F1-F12, Alt, Cmd/Win.
    assert(!bw_key_allowed(SDL_SCANCODE_UNKNOWN));
    assert(!bw_key_allowed(-1));
    assert(!bw_key_allowed(SDL_SCANCODE_COUNT));
    assert(!bw_key_allowed(SDL_SCANCODE_ESCAPE));
    assert(!bw_key_allowed(SDL_SCANCODE_LALT));
    assert(!bw_key_allowed(SDL_SCANCODE_RALT));
    assert(!bw_key_allowed(SDL_SCANCODE_LGUI));
    assert(!bw_key_allowed(SDL_SCANCODE_RGUI));
    for (int f = SDL_SCANCODE_F1; f <= SDL_SCANCODE_F12; ++f)
        assert(!bw_key_allowed(f));

    // Previously reserved gameplay keys are now freely bindable.
    const int allowed[] = {
        SDL_SCANCODE_SPACE, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT, SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL,
        SDL_SCANCODE_W,     SDL_SCANCODE_A,      SDL_SCANCODE_S,      SDL_SCANCODE_D,     SDL_SCANCODE_T,
        SDL_SCANCODE_F,     SDL_SCANCODE_G,      SDL_SCANCODE_H,      SDL_SCANCODE_UP,    SDL_SCANCODE_DOWN,
        SDL_SCANCODE_LEFT,  SDL_SCANCODE_RIGHT,  SDL_SCANCODE_1,      SDL_SCANCODE_2,     SDL_SCANCODE_3,
        SDL_SCANCODE_TAB,   SDL_SCANCODE_RETURN,
    };
    for (int key : allowed)
        assert(bw_key_allowed(key));

    // 2. Defaults match today's keyboard layout and format as "".
    const BwKeyMap defaults = bw_key_map_default();
    assert(defaults.scancode[BW_KEY_A] == SDL_SCANCODE_J);
    assert(defaults.scancode[BW_KEY_B] == SDL_SCANCODE_K);
    assert(defaults.scancode[BW_KEY_X] == SDL_SCANCODE_U);
    assert(defaults.scancode[BW_KEY_Y] == SDL_SCANCODE_I);
    assert(defaults.scancode[BW_KEY_Z] == SDL_SCANCODE_Q);
    assert(defaults.scancode[BW_KEY_L] == SDL_SCANCODE_E);
    assert(defaults.scancode[BW_KEY_R] == SDL_SCANCODE_R);
    assert(defaults.scancode[BW_KEY_START] == SDL_SCANCODE_RETURN);
    assert(defaults.scancode[BW_KEY_MOVE_UP] == SDL_SCANCODE_W);
    assert(defaults.scancode[BW_KEY_MOVE_DOWN] == SDL_SCANCODE_S);
    assert(defaults.scancode[BW_KEY_MOVE_LEFT] == SDL_SCANCODE_A);
    assert(defaults.scancode[BW_KEY_MOVE_RIGHT] == SDL_SCANCODE_D);
    assert(defaults.scancode[BW_KEY_CAM_UP] == SDL_SCANCODE_T);
    assert(defaults.scancode[BW_KEY_CAM_DOWN] == SDL_SCANCODE_G);
    assert(defaults.scancode[BW_KEY_CAM_LEFT] == SDL_SCANCODE_F);
    assert(defaults.scancode[BW_KEY_CAM_RIGHT] == SDL_SCANCODE_H);
    assert(defaults.scancode[BW_KEY_DPAD_UP] == SDL_SCANCODE_UP);
    assert(defaults.scancode[BW_KEY_DPAD_DOWN] == SDL_SCANCODE_DOWN);
    assert(defaults.scancode[BW_KEY_DPAD_LEFT] == SDL_SCANCODE_LEFT);
    assert(defaults.scancode[BW_KEY_DPAD_RIGHT] == SDL_SCANCODE_RIGHT);
    assert(defaults.scancode[BW_KEY_JUMP] == SDL_SCANCODE_SPACE);
    assert(defaults.scancode[BW_KEY_SPRINT] == SDL_SCANCODE_LSHIFT);
    assert(bw_key_map_format(defaults).empty());
    assert(bw_key_map_sprint_alt(defaults) == SDL_SCANCODE_RSHIFT);
    assert(std::strcmp(bw_key_name(PAD_KEY_INVALID), "None") == 0);
    assert(std::strcmp(bw_key_name(SDL_SCANCODE_SPACE), "?") != 0);

    // 3. Conflict detection, Swap, Clear, and arbitrary layout (issue #683 Dusklight layout).
    BwKeyMap map = bw_key_map_default();
    BwKeyConflict conflict{};
    // Reserved key is refused without modifying the map.
    assert(bw_key_map_pick(&map, BW_KEY_A, SDL_SCANCODE_ESCAPE, &conflict) == BW_KEY_PICK_RESERVED);
    assert(bw_key_map_pick(&map, BW_KEY_A, SDL_SCANCODE_F5, &conflict) == BW_KEY_PICK_RESERVED);
    assert(map.scancode[BW_KEY_A] == SDL_SCANCODE_J);

    // Re-picking the same key is a no-op.
    assert(bw_key_map_pick(&map, BW_KEY_A, SDL_SCANCODE_J, &conflict) == BW_KEY_PICK_UNCHANGED);

    // Picking Space for A detects conflict with Jump without overwriting Jump yet.
    assert(bw_key_map_pick(&map, BW_KEY_A, SDL_SCANCODE_SPACE, &conflict) == BW_KEY_PICK_CONFLICT);
    assert(conflict.target == BW_KEY_A);
    assert(conflict.holder == BW_KEY_JUMP);
    assert(conflict.scancode == SDL_SCANCODE_SPACE);
    assert(map.scancode[BW_KEY_A] == SDL_SCANCODE_J && map.scancode[BW_KEY_JUMP] == SDL_SCANCODE_SPACE);

    // Resolving with Swap exchanges A (J) and Jump (Space).
    assert(bw_key_map_resolve_swap(&map, &conflict));
    assert(map.scancode[BW_KEY_A] == SDL_SCANCODE_SPACE);
    assert(map.scancode[BW_KEY_JUMP] == SDL_SCANCODE_J);
    assert(conflict.target == -1 && conflict.holder == -1);

    // Picking J for B detects conflict with Jump; resolving with Clear clears Jump.
    assert(bw_key_map_pick(&map, BW_KEY_B, SDL_SCANCODE_J, &conflict) == BW_KEY_PICK_CONFLICT);
    assert(conflict.holder == BW_KEY_JUMP);
    assert(bw_key_map_resolve_clear(&map, &conflict));
    assert(map.scancode[BW_KEY_B] == SDL_SCANCODE_J);
    assert(map.scancode[BW_KEY_JUMP] == PAD_KEY_INVALID);

    // Unused keys apply directly: X=1, Y=2, Z=3.
    assert(bw_key_map_pick(&map, BW_KEY_X, SDL_SCANCODE_1, &conflict) == BW_KEY_PICK_APPLIED);
    assert(bw_key_map_pick(&map, BW_KEY_Y, SDL_SCANCODE_2, &conflict) == BW_KEY_PICK_APPLIED);
    assert(bw_key_map_pick(&map, BW_KEY_Z, SDL_SCANCODE_3, &conflict) == BW_KEY_PICK_APPLIED);

    // L = Left Shift conflicts with Sprint -> Clear Sprint, then bind Sprint = Left Ctrl.
    assert(bw_key_map_pick(&map, BW_KEY_L, SDL_SCANCODE_LSHIFT, &conflict) == BW_KEY_PICK_CONFLICT);
    assert(conflict.holder == BW_KEY_SPRINT);
    assert(bw_key_map_resolve_clear(&map, &conflict));
    assert(map.scancode[BW_KEY_L] == SDL_SCANCODE_LSHIFT);
    assert(map.scancode[BW_KEY_SPRINT] == PAD_KEY_INVALID);
    assert(bw_key_map_pick(&map, BW_KEY_SPRINT, SDL_SCANCODE_LCTRL, &conflict) == BW_KEY_PICK_APPLIED);
    assert(map.scancode[BW_KEY_SPRINT] == SDL_SCANCODE_LCTRL);
    assert(bw_key_map_sprint_alt(map) == PAD_KEY_INVALID);

    // Binding RShift to another control while Sprint stays on LShift disables the RShift fallback.
    BwKeyMap rshift_map = bw_key_map_default();
    assert(bw_key_map_sprint_alt(rshift_map) == SDL_SCANCODE_RSHIFT);
    assert(bw_key_map_pick(&rshift_map, BW_KEY_Z, SDL_SCANCODE_RSHIFT, &conflict) == BW_KEY_PICK_APPLIED);
    assert(bw_key_map_sprint_alt(rshift_map) == PAD_KEY_INVALID);

    // Round-trip format and parse preserves the full custom layout including None (-1).
    const std::string formatted = bw_key_map_format(map);
    assert(!formatted.empty());
    BwKeyMap parsed{};
    BwKeyClearReason reasons[BW_KEY_COUNT]{};
    assert(bw_key_map_parse(formatted, &parsed, reasons));
    for (int i = 0; i < BW_KEY_COUNT; ++i)
        assert(parsed.scancode[i] == map.scancode[i]);
    assert(reasons[BW_KEY_JUMP] == BW_KEY_UNBOUND);
    assert(reasons[BW_KEY_A] == BW_KEY_OK && reasons[BW_KEY_SPRINT] == BW_KEY_OK);

    // 4. Malformed and empty values fall back to defaults.
    BwKeyMap bad{};
    assert(!bw_key_map_parse("", &bad));
    assert(!bw_key_map_parse("1,2,3", &bad));
    assert(!bw_key_map_parse("13,14,24,12,20,8,21,40,", &bad));
    assert(!bw_key_map_parse("13,14,24,12,20,8,21,abc", &bad));
    assert(!bw_key_map_parse(" 13,14,24,12,20,8,21,40", &bad));
    for (int i = 0; i < BW_KEY_COUNT; ++i)
        assert(bad.scancode[i] == defaults.scancode[i]);

    // 5. Single-bad-key clearing in full 22-key map (reserved key and duplicate).
    BwKeyMap with_bad = map;
    with_bad.scancode[BW_KEY_X] = SDL_SCANCODE_F1;   // reserved
    with_bad.scancode[BW_KEY_Y] = SDL_SCANCODE_SPACE; // duplicate of A
    const std::string bad_text = bw_key_map_format(with_bad);
    assert(bw_key_map_parse(bad_text, &parsed, reasons));
    assert(parsed.scancode[BW_KEY_A] == SDL_SCANCODE_SPACE && reasons[BW_KEY_A] == BW_KEY_OK);
    assert(parsed.scancode[BW_KEY_X] == PAD_KEY_INVALID && reasons[BW_KEY_X] == BW_KEY_BAD_RESERVED);
    assert(parsed.scancode[BW_KEY_Y] == PAD_KEY_INVALID && reasons[BW_KEY_Y] == BW_KEY_BAD_DUPLICATE);
    assert(parsed.scancode[BW_KEY_SPRINT] == SDL_SCANCODE_LCTRL && reasons[BW_KEY_SPRINT] == BW_KEY_OK);

    // 6. Legacy 8-button map upgrade (from #686): Space on A clears only default Jump.
    assert(bw_key_map_parse("44,14,24,12,20,8,21,40", &parsed, reasons));
    assert(parsed.scancode[BW_KEY_A] == SDL_SCANCODE_SPACE && reasons[BW_KEY_A] == BW_KEY_OK);
    assert(parsed.scancode[BW_KEY_MOVE_UP] == SDL_SCANCODE_W && reasons[BW_KEY_MOVE_UP] == BW_KEY_OK);
    assert(parsed.scancode[BW_KEY_JUMP] == PAD_KEY_INVALID && reasons[BW_KEY_JUMP] == BW_KEY_BAD_DUPLICATE);
    assert(parsed.scancode[BW_KEY_SPRINT] == SDL_SCANCODE_LSHIFT && reasons[BW_KEY_SPRINT] == BW_KEY_OK);

    // Legacy 8-button map with a reserved key clears only that button.
    assert(bw_key_map_parse("41,14,24,12,20,8,21,40", &parsed, reasons));
    assert(parsed.scancode[BW_KEY_A] == PAD_KEY_INVALID && reasons[BW_KEY_A] == BW_KEY_BAD_RESERVED);
    assert(parsed.scancode[BW_KEY_B] == SDL_SCANCODE_K && reasons[BW_KEY_B] == BW_KEY_OK);
    assert(parsed.scancode[BW_KEY_JUMP] == SDL_SCANCODE_SPACE && reasons[BW_KEY_JUMP] == BW_KEY_OK);

    // 7. RecompCore PAD binding application (all 12 buttons + all 10 axes).
    reset_pad_stubs(false);
    assert(!bw_apply_key_map(0, map));
    reset_pad_stubs(true);
    // Remap movement, camera, and D-pad too so every slot is verified non-default.
    bw_key_map_clear(&map, BW_KEY_DPAD_UP);
    assert(bw_key_map_pick(&map, BW_KEY_MOVE_UP, SDL_SCANCODE_KP_8, &conflict) == BW_KEY_PICK_APPLIED);
    assert(bw_key_map_pick(&map, BW_KEY_CAM_LEFT, SDL_SCANCODE_KP_4, &conflict) == BW_KEY_PICK_APPLIED);
    assert(bw_apply_key_map(0, map));
    assert(g_button_calls == 12);
    assert(g_axis_calls == 10);
    assert(bound_button(PAD_BUTTON_A) == SDL_SCANCODE_SPACE);
    assert(bound_button(PAD_BUTTON_B) == SDL_SCANCODE_J);
    assert(bound_button(PAD_BUTTON_X) == SDL_SCANCODE_1);
    assert(bound_button(PAD_BUTTON_Y) == SDL_SCANCODE_2);
    assert(bound_button(PAD_TRIGGER_Z) == SDL_SCANCODE_3);
    assert(bound_button(PAD_TRIGGER_L) == SDL_SCANCODE_LSHIFT);
    assert(bound_button(PAD_TRIGGER_R) == SDL_SCANCODE_R);
    assert(bound_button(PAD_BUTTON_START) == SDL_SCANCODE_RETURN);
    assert(bound_button(PAD_BUTTON_UP) == PAD_KEY_INVALID);
    assert(bound_button(PAD_BUTTON_DOWN) == SDL_SCANCODE_DOWN);
    assert(bound_button(PAD_BUTTON_LEFT) == SDL_SCANCODE_LEFT);
    assert(bound_button(PAD_BUTTON_RIGHT) == SDL_SCANCODE_RIGHT);
    assert(bound_axis(PAD_AXIS_LEFT_Y_POS).scancode == SDL_SCANCODE_KP_8 &&
           bound_axis(PAD_AXIS_LEFT_Y_POS).influence == 32767);
    assert(bound_axis(PAD_AXIS_LEFT_Y_NEG).scancode == SDL_SCANCODE_S);
    assert(bound_axis(PAD_AXIS_LEFT_X_NEG).scancode == SDL_SCANCODE_A);
    assert(bound_axis(PAD_AXIS_LEFT_X_POS).scancode == SDL_SCANCODE_D);
    assert(bound_axis(PAD_AXIS_RIGHT_Y_POS).scancode == SDL_SCANCODE_T);
    assert(bound_axis(PAD_AXIS_RIGHT_Y_NEG).scancode == SDL_SCANCODE_G);
    assert(bound_axis(PAD_AXIS_RIGHT_X_NEG).scancode == SDL_SCANCODE_KP_4);
    assert(bound_axis(PAD_AXIS_RIGHT_X_POS).scancode == SDL_SCANCODE_H);
    assert(bound_axis(PAD_AXIS_TRIGGER_L).scancode == SDL_SCANCODE_LSHIFT &&
           bound_axis(PAD_AXIS_TRIGGER_L).influence == 32767);
    assert(bound_axis(PAD_AXIS_TRIGGER_R).scancode == SDL_SCANCODE_R &&
           bound_axis(PAD_AXIS_TRIGGER_R).influence == 32767);

    // 8. settings.ini persistence round-trip via desktop_settings.
    const char* temp = std::getenv("TEMP");
    if (temp == nullptr)
        temp = std::getenv("TMPDIR");
    const std::string ini_path = std::string(temp != nullptr ? temp : "/tmp") + "/bluewake_input_remap_test.ini";
    std::remove(ini_path.c_str());
    bw_desktop::load(ini_path);
    const std::string saved_value = bw_key_map_format(map);
    bw_desktop::set_env("BLUEWAKE_KEY_MAP", saved_value);
    bw_desktop::save();

    bw_desktop::load(ini_path);
    assert(bw_desktop::env("BLUEWAKE_KEY_MAP") == saved_value);
    BwKeyMap reloaded{};
    assert(bw_key_map_parse(bw_desktop::env("BLUEWAKE_KEY_MAP"), &reloaded));
    for (int i = 0; i < BW_KEY_COUNT; ++i)
        assert(reloaded.scancode[i] == map.scancode[i]);

    // Resetting to defaults writes an empty value and reloads defaults.
    bw_desktop::set_env("BLUEWAKE_KEY_MAP", bw_key_map_format(defaults));
    bw_desktop::save();
    bw_desktop::load(ini_path);
    assert(bw_desktop::env("BLUEWAKE_KEY_MAP").empty());
    assert(!bw_key_map_parse(bw_desktop::env("BLUEWAKE_KEY_MAP"), &reloaded));
    for (int i = 0; i < BW_KEY_COUNT; ++i)
        assert(reloaded.scancode[i] == defaults.scancode[i]);
    std::remove(ini_path.c_str());
    return 0;
}
