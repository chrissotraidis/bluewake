#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <cstddef>
#include <cstring>
#include <set>
#include <string>
#include "../runtime/host/src/settings_table.h"

using namespace bw_settings;

// Every setting once, in the order the table gives: the order the menus draw
// each tab in, and the order the settings file is written in. A key that moves
// changes where its line sits in the file, never what the file says.
static const char* const kFileOrder[] = {
    "DOL_AURORA_TEXTURE_PACK", "BLUEWAKE_TEXTURE_PACK_KEEP_TABLES", "BLUEWAKE_TEXTURE_DUMPS", "BLUEWAKE_ASPECT", "BLUEWAKE_NATIVE_CUTSCENE_FRAMING",
    "BLUEWAKE_HD_LOOK", "BLUEWAKE_HD_DISTANT_ISLANDS", "BLUEWAKE_HD_AO",
    "BLUEWAKE_HD_CLOUD_SHADOWS", "BLUEWAKE_HD_EDGE_LIGHT", "BLUEWAKE_HD_TORCH_LIGHT", "BLUEWAKE_HD_FAR_BLUR", "BLUEWAKE_HD_BLOOM",
    "BLUEWAKE_HD_CLOUDS", "BLUEWAKE_HD_SKY", "BLUEWAKE_HD_SKY_MODELS", "BLUEWAKE_HD_SKY_LINEAR", "BLUEWAKE_HD_SUNLIGHT",
    "BLUEWAKE_HD_SUN_SHADOWS", "BLUEWAKE_HD_SHADOW_STRENGTH", "BLUEWAKE_HD_LIGHT", "BLUEWAKE_HD_LIGHT_SHADOWS",
    "BLUEWAKE_HD_LIGHT_CHARACTERS", "BLUEWAKE_HD_LIGHT_BLOOM", "BLUEWAKE_HD_LIGHT_AO", "BLUEWAKE_HD_LIGHT_CLOUD_SHADOWS",
    "BLUEWAKE_HD_LIGHT_RIM", "BLUEWAKE_HD_LIGHT_FAR_BLUR", "DOL_AURORA_SHOW_FPS", "BLUEWAKE_PERF_OVERLAY",
    "DOL_AURORA_ASPECT_FIT", "BLUEWAKE_PICTO_CROP", "BLUEWAKE_LOOSE_REL_RETRACES",
    "BLUEWAKE_PAUSE_UNFOCUSED", "BLUEWAKE_SHADERS_FIRST", "DOL_AURORA_FULLSCREEN", "DOL_AURORA_RENDER_SCALE",
    "DOL_AURORA_FRAME_INTERP", "DOL_AURORA_FRAME_INTERP_STEPS", "DOL_AURORA_FRAME_INTERP_PACING",
    "DOL_AURORA_FPS_POSITION", "DOL_AURORA_FORCE_ANISO", "DOL_AURORA_EDGE_SMOOTHING", "DOL_AURORA_GAME_DOF",
    "DOL_AURORA_GAME_DOF_START",
    "BLUEWAKE_MODS", "BLUEWAKE_OPTIONS", "BLUEWAKE_HUD_UPPER_LEFT", "BLUEWAKE_HUD_UPPER_RIGHT",
    "BLUEWAKE_HUD_LOWER_LEFT", "BLUEWAKE_HUD_LOWER_RIGHT", "BLUEWAKE_HUD_DYNAMIC",
    "BLUEWAKE_STAGE_SELECT_TOGGLE", "BLUEWAKE_FOREST_WATER_KEEP_TREES",
    "BLUEWAKE_FOREST_WATER_30_MINUTES", "BLUEWAKE_FADE_FRAMES", "BLUEWAKE_FAST_FORWARD", "BLUEWAKE_QUICK_DOORS", "BLUEWAKE_SAIL_ON_Z",
    "BLUEWAKE_CLIMB", "BLUEWAKE_CLIMB_STAMINA", "BLUEWAKE_JUMP_BUTTON", "BLUEWAKE_SPRINT_SPEED",
    "BLUEWAKE_SPRINT_CHOICE", "BLUEWAKE_TURBO", "BLUEWAKE_TURBO_SPEED", "BLUEWAKE_PAD_SWAP_AB", "BLUEWAKE_PAD_LAYOUT_PENDING", "BLUEWAKE_PAD_SWAP_LR",
    "BLUEWAKE_DPAD_MENUS", "BLUEWAKE_BACKGROUND_INPUT", "BLUEWAKE_BUTTON_MAP", "BLUEWAKE_KEY_MAP", "BLUEWAKE_MOUSE_CAMERA",
    "BLUEWAKE_MOUSE_SENSITIVITY", "BLUEWAKE_MOUSE_INVERT_Y", "BLUEWAKE_MOUSE_BUTTONS", "BLUEWAKE_STICK_CAMERA",
    "BLUEWAKE_STICK_CAMERA_SPEED", "BLUEWAKE_STICK_AIM", "BLUEWAKE_STICK_AIM_SPEED", "BLUEWAKE_STICK_ZOOM", "BLUEWAKE_STICK_ZOOM_SPEED",
    "BLUEWAKE_STICK_CAMERA_INVERT_X", "BLUEWAKE_STICK_CAMERA_INVERT_Y", "BLUEWAKE_AIM_INVERT_Y",
    "BLUEWAKE_GYRO_AIM", "BLUEWAKE_GYRO_AIM_SPEED", "BLUEWAKE_HAPTICS", "BLUEWAKE_HAPTICS_STRENGTH",
    "BLUEWAKE_HAPTICS_TRIGGERS", "BLUEWAKE_DSP_MODE", "DOL_AURORA_EFFICIENT_EFFECTS", "BLUEWAKE_GATHER_PIPE_BATCH",
    "BLUEWAKE_DIRECT_GATE", "BLUEWAKE_MODULE_HUGEPAGES", "DOL_AURORA_CLOUD_NOISE_TEXTURE",
    "DOL_AURORA_AO_PACKED", "BLUEWAKE_PRESENT_MAILBOX", "BLUEWAKE_NO_GAMESCOPE_WSI",
    "DOL_AURORA_GAME_DOF_FAST", "DOL_AURORA_EFFECT_MASK_FAST", "BLUEWAKE_ART_FIXES", "BLUEWAKE_INPUT_REFRESH",
    "BLUEWAKE_MENU_PAUSES",
    "BLUEWAKE_MENU_TEXT_SIZE",
    "BLUEWAKE_MENU_CONTRAST", "BLUEWAKE_MENU_PLACE", "BLUEWAKE_MENU_SIZE", "BLUEWAKE_TEXTURE_PACK_FOLDER",
    "BLUEWAKE_DOLPHIN_SAVE_FOLDER", "DOL_AURORA_WINDOW", "BLUEWAKE_WINDOW_POSITION",
};

// Each platform's rules, as the menus had them in code before the table held
// them (win_settings.cpp's defaults and waits_for_launch, settings_menu.cpp's
// load): a row that changes one of these changes what a player gets.
static const char* const kWindowsOwnDefaults[][2] = {
    {"DOL_AURORA_ASPECT_FIT", "1"}, {"BLUEWAKE_FAST_FORWARD", "0"}, {"BLUEWAKE_QUICK_DOORS", "0"},
    // The game keeps running under the menu on Windows until pausing is checked there.
    {"BLUEWAKE_MENU_PAUSES", "0"}};
static const char* const kWindowsOnlyNextLaunch[] = {"BLUEWAKE_FAST_FORWARD", "BLUEWAKE_QUICK_DOORS",
                                                     "BLUEWAKE_JUMP_BUTTON", "BLUEWAKE_SPRINT_SPEED"};
static const char* const kFilledEverywhere[] = {"BLUEWAKE_DSP_MODE", "BLUEWAKE_JUMP_BUTTON", "BLUEWAKE_SPRINT_SPEED"};
static const char* const kWindowsOnly[] = {"DOL_AURORA_WINDOW", "BLUEWAKE_WINDOW_POSITION"};
// Linux only: gamescope's frame layer (Steam Deck Game Mode) has no Mac or Windows match.
static const char* const kLinuxOnly[] = {"BLUEWAKE_NO_GAMESCOPE_WSI"};
static const char* const kNotFilled[] = {"DOL_AURORA_FORCE_ANISO", "BLUEWAKE_MENU_PLACE",
                                         "BLUEWAKE_MENU_SIZE", "BLUEWAKE_TEXTURE_PACK_FOLDER",
                                         "BLUEWAKE_DOLPHIN_SAVE_FOLDER", "DOL_AURORA_WINDOW",
                                         "BLUEWAKE_WINDOW_POSITION"};

template <size_t N> static bool listed(const char* const (&list)[N], const char* key) {
    for (const char* k : list)
        if (std::strcmp(k, key) == 0)
            return true;
    return false;
}

int main() {
    assert(kCount == static_cast<int>(sizeof kFileOrder / sizeof kFileOrder[0]));
    std::set<std::string> keys;
    for (int i = 0; i < kCount; ++i) {
        const Setting& s = kSettings[i];
        assert(std::strcmp(s.key, kFileOrder[i]) == 0);
        assert(keys.insert(s.key).second);
        assert(find(s.key) == &s);
        for (const Os os : {Os::Windows, Os::Linux, Os::Mac}) {
            const char* fallback = fallback_for(s, os);
            if (s.kind == Kind::Bool)
                assert(std::strcmp(fallback, "0") == 0 || std::strcmp(fallback, "1") == 0);
            // A slider's default sits inside its range.
            if ((s.kind == Kind::Int || s.kind == Kind::Float) && s.label != nullptr && s.high > s.low) {
                const float value = std::strtof(fallback, nullptr);
                assert(value >= s.low && value <= s.high);
            }
        }
        // A switch's default is where it is on: it has no other. Windows' own
        // defaults, and only those, differ from Mac's and Linux's.
        if (s.kind == Kind::Bool)
            assert(s.fallback[0] == '\0');
        else
            assert(s.on == Os::None);
        assert(std::strcmp(fallback_for(s, Os::Mac), fallback_for(s, Os::Linux)) == 0);
        bool own = false;
        for (const auto& pair : kWindowsOwnDefaults)
            if (std::strcmp(pair[0], s.key) == 0) {
                own = true;
                assert(std::strcmp(fallback_for(s, Os::Windows), pair[1]) == 0 &&
                       std::strcmp(fallback_for(s, Os::Mac), pair[1]) != 0);
            }
        if (!own)
            assert(std::strcmp(fallback_for(s, Os::Windows), fallback_for(s, Os::Mac)) == 0);
        // The next launch: the same everywhere, but for Windows' four.
        const bool windows_only = listed(kWindowsOnlyNextLaunch, s.key);
        assert(next_launch_on(s, Os::Windows) == (next_launch_on(s, Os::Mac) || windows_only));
        assert(next_launch_on(s, Os::Mac) == next_launch_on(s, Os::Linux));
        if (windows_only)
            assert(!next_launch_on(s, Os::Mac));
        // Where it exists.
        if (listed(kLinuxOnly, s.key)) {
            assert(exists_on(s, Os::Linux) && !exists_on(s, Os::Mac) && !exists_on(s, Os::Windows));
        } else {
            assert(exists_on(s, Os::Windows));
            assert(exists_on(s, Os::Mac) == !listed(kWindowsOnly, s.key) && exists_on(s, Os::Linux) == exists_on(s, Os::Mac));
        }
        // Windows puts every default in the environment at launch; Mac and Linux
        // only the three whose game default differs.
        assert(filled_on(s, Os::Windows) == !listed(kNotFilled, s.key));
        assert(filled_on(s, Os::Mac) == listed(kFilledEverywhere, s.key));
        assert(filled_on(s, Os::Linux) == filled_on(s, Os::Mac));
    }
    assert(find("BLUEWAKE_NOT_A_SETTING") == nullptr);
    assert(default_on(*find("BLUEWAKE_MOUSE_CAMERA")) && !default_on(*find("BLUEWAKE_HD_LOOK")));
    assert(std::strcmp(find("BLUEWAKE_ASPECT")->old_windows, "aspect") == 0);
    // Edge smoothing (FXAA or SMAA, RecompCore #69): a chooser under Display after Texture filtering, off
    // by default, applied while the game runs.
    const Setting* fxaa = find("DOL_AURORA_EDGE_SMOOTHING");
    assert(fxaa != nullptr && fxaa == find("DOL_AURORA_FORCE_ANISO") + 1 && fxaa->control == Control::Chooser);
    assert(fxaa->kind == Kind::Choice && std::strcmp(fxaa->fallback, "0") == 0 && !next_launch_on(*fxaa, Os::Linux) && !next_launch_on(*fxaa, Os::Windows));
    assert(fxaa->tab == find("DOL_AURORA_FORCE_ANISO")->tab);
    // Where the distance blur starts reads as RecompCore's factor, 2^(3.5 * value / 100)
    // (#598): 1.00x to 10.00x a quarter at a time; the file keeps whole numbers.
    const Setting* dof_start = find("DOL_AURORA_GAME_DOF_START");
    assert(dof_start != nullptr && dof_start->control == Control::Slider && dof_start->step == 0.25f);
    assert(std::fabs(dof_start->doubles_every * 3.5f - 100.f) < 0.01f && std::strcmp(dof_start->stored, "%.0f") == 0);
    assert(factor_low(*dof_start) == 1.f && factor_high(*dof_start) == 10.f);
    // Every step keeps a stored value of its own, in order, that reads back as that step.
    float last = -1.f;
    for (int k = 0; k <= 36; ++k) {
        const float factor = 1.f + 0.25f * static_cast<float>(k);
        const float stored = factor_stored(*dof_start, factor);
        assert(stored > last && stored <= dof_start->high);
        assert(factor_shown(*dof_start, stored) == factor);
        last = stored;
    }
    assert(factor_stored(*dof_start, 10.f) == 95.f);
    // A value saved before the steps (57 was 3.99x; 100, past the new top) shows the nearest step.
    assert(factor_shown(*dof_start, 57.f) == 4.f && factor_shown(*dof_start, 100.f) == 10.f);
    for (const Setting& s : kSettings)
        assert((s.doubles_every == 0.f && s.step == 0.f) || s.control == Control::Slider);
    const Setting* pacing = find("DOL_AURORA_FRAME_INTERP_PACING");
    assert(pacing != nullptr && pacing->kind == Kind::Choice && pacing->control == Control::Chooser);
    assert(std::strcmp(fallback_for(*pacing), "") == 0 && next_launch_on(*pacing));
    const Setting* efficient_effects = find("DOL_AURORA_EFFICIENT_EFFECTS");
    // The Performance section (Config): efficient soft effects heads it, GX batching follows.
    assert(efficient_effects != nullptr && efficient_effects->tab == Tab::Config);
    assert(efficient_effects->group != nullptr && std::strcmp(efficient_effects->group, "Performance") == 0);
    const Setting* batch = find("BLUEWAKE_GATHER_PIPE_BATCH");
    assert(batch != nullptr && batch->tab == Tab::Config && batch->group == nullptr && batch == efficient_effects + 1);
    assert(efficient_effects->experimental == nullptr);
    // Then the direct-call gate (#552), on by default on every desktop where it was
    // measured (#567), and the module on huge pages (#554), off by default; both
    // read when the module loads (huge pages: the host acts on Linux only).
    const Setting* gate = find("BLUEWAKE_DIRECT_GATE");
    assert(gate != nullptr && gate == batch + 1 && gate->tab == Tab::Config && gate->group == nullptr);
    for (const Os os : {Os::Windows, Os::Linux, Os::Mac})
        assert(default_on(*gate, os) && next_launch_on(*gate, os));
    const Setting* huge = find("BLUEWAKE_MODULE_HUGEPAGES");
    assert(huge != nullptr && huge == gate + 1 && huge->tab == Tab::Config && huge->group == nullptr);
    assert(!default_on(*huge) && next_launch_on(*huge));
    // Wind Waker HD's own light: off until turned on, at the next launch, and
    // its parts' switches under it, on with it.
    const Setting* hd_light = find("BLUEWAKE_HD_LIGHT");
    assert(hd_light != nullptr && !default_on(*hd_light) && next_launch_on(*hd_light) &&
           hd_light->experimental != nullptr && std::strcmp(hd_light->needs, "BLUEWAKE_HD_LOOK") == 0);
    for (const char* part : {"BLUEWAKE_HD_LIGHT_SHADOWS", "BLUEWAKE_HD_LIGHT_CHARACTERS", "BLUEWAKE_HD_LIGHT_BLOOM",
                             "BLUEWAKE_HD_LIGHT_AO", "BLUEWAKE_HD_LIGHT_CLOUD_SHADOWS", "BLUEWAKE_HD_LIGHT_RIM",
                             "BLUEWAKE_HD_LIGHT_FAR_BLUR"}) {
        const Setting* s = find(part);
        assert(s != nullptr && default_on(*s) && next_launch_on(*s) && std::strcmp(s->needs, "BLUEWAKE_HD_LIGHT") == 0);
    }
    // Then faster cloud shadows (RecompCore #54): off by default, read when the renderer starts.
    const Setting* clouds = find("DOL_AURORA_CLOUD_NOISE_TEXTURE");
    assert(clouds != nullptr && clouds == huge + 1 && clouds->tab == Tab::Config && clouds->group == nullptr);
    assert(!default_on(*clouds) && next_launch_on(*clouds));
    // Then faster ambient occlusion (RecompCore #54): off by default, read when the renderer starts.
    const Setting* ao = find("DOL_AURORA_AO_PACKED");
    assert(ao != nullptr && ao == clouds + 1 && ao->tab == Tab::Config && ao->group == nullptr);
    assert(!default_on(*ao) && next_launch_on(*ao));
    // Then presenting with Mailbox (main.c): off by default, read when BlueWake starts.
    const Setting* mailbox = find("BLUEWAKE_PRESENT_MAILBOX");
    assert(mailbox != nullptr && mailbox == ao + 1 && mailbox->tab == Tab::Config && mailbox->group == nullptr);
    assert(!default_on(*mailbox) && next_launch_on(*mailbox));
    // Then presenting without gamescope's WSI layer (main.c): off by default, read when BlueWake starts.
    const Setting* no_wsi = find("BLUEWAKE_NO_GAMESCOPE_WSI");
    assert(no_wsi != nullptr && no_wsi == mailbox + 1 && no_wsi->tab == Tab::Config && no_wsi->group == nullptr);
    assert(!default_on(*no_wsi) && next_launch_on(*no_wsi));
    // Then the faster Light distance blur (RecompCore #67): off by default, read when the renderer starts.
    const Setting* dof_fast = find("DOL_AURORA_GAME_DOF_FAST");
    assert(dof_fast != nullptr && dof_fast == no_wsi + 1 && dof_fast->tab == Tab::Config && dof_fast->group == nullptr);
    assert(!default_on(*dof_fast) && next_launch_on(*dof_fast));
    // Then the faster effects mask (RecompCore #68): off by default, read when the renderer starts.
    const Setting* mask_fast = find("DOL_AURORA_EFFECT_MASK_FAST");
    assert(mask_fast != nullptr && mask_fast == dof_fast + 1 && mask_fast->tab == Tab::Config && mask_fast->group == nullptr);
    assert(!default_on(*mask_fast) && next_launch_on(*mask_fast));
    // Then the art fixes (#545), a pane of their own, off by default until each
    // platform is checked, read when the module loads (the "moduleart" mod).
    const Setting* art = find("BLUEWAKE_ART_FIXES");
    assert(art != nullptr && art == mask_fast + 1 && art->tab == Tab::Config && art->group != nullptr &&
           std::strcmp(art->group, "Fixes") == 0);
    for (const Os os : {Os::Windows, Os::Linux, Os::Mac})
        assert(!default_on(*art, os) && next_launch_on(*art, os));
    // Then reading input right before the game's pad latch (main.c, #493), under a heading of its own: off by
    // default, read when BlueWake starts, on every platform's menu.
    const Setting* input_refresh = find("BLUEWAKE_INPUT_REFRESH");
    assert(input_refresh != nullptr && input_refresh == art + 1 && input_refresh->tab == Tab::Config &&
           input_refresh->group != nullptr && std::strcmp(input_refresh->group, "Input") == 0);
    assert(!default_on(*input_refresh) && next_launch_on(*input_refresh));
    // The HUD's rows: every corner shown and Dynamic off, the game's own HUD;
    // taken at once, in the Mods tab under Better Wind Waker, whose site they use.
    const Setting* hud = find("BLUEWAKE_HUD_UPPER_LEFT");
    assert(hud != nullptr && hud == find("BLUEWAKE_OPTIONS") + 1 && std::strcmp(hud->group, "HUD") == 0);
    for (const Setting* s = hud; s != hud + 4; ++s)
        assert(s->kind == Kind::Choice && s->tab == Tab::Mods && std::strcmp(s->fallback, "0") == 0 &&
               !next_launch_on(*s));
    const Setting* dynamic = find("BLUEWAKE_HUD_DYNAMIC");
    assert(dynamic == hud + 4 && !default_on(*dynamic) && !next_launch_on(*dynamic));
    // A switch left empty (KEY= in an older settings file) shows its default,
    // as the game's readers take it: the stick camera is on there, not off.
    const bool stick = default_on(*find("BLUEWAKE_STICK_CAMERA"));
    assert(stick && switch_on("", stick) && switch_on(nullptr, stick) && !switch_on("", false));
    assert(switch_on("1", false) && !switch_on("0", true) && !switch_on("off", true) && !switch_on("false", true));
    return 0;
}
