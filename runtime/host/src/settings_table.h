// SPDX-License-Identifier: GPL-3.0-or-later
// Every desktop setting once, and everything a platform does differently with
// it. Each row is the host's environment name (what the game reads, and the
// settings file's key), the key the old Windows settings file used, its kind,
// its default, its range, its label and tab, how the menu draws it, and sets
// of platforms: where a switch is on by default, where it takes effect only at
// the next launch, where it exists at all, and where its default is put in the
// environment at launch. A feature is off by default until it has been tested
// on a platform (AGENTS.md); turning it on there is adding that platform to
// its row's `on`.
// The order is the menu's and the settings file's. The menu draws its plain
// switches, sliders and lists from it; settings with a control of their own
// (Smooth Motion's rate, Jump & Sprint, the texture pack, the remaps, Better
// Wind Waker's options) take their names and defaults from it. No ImGui here,
// so the host tests can read it.
#pragma once
#include <cmath>
#include <cstring>

namespace bw_settings {

enum class Kind { Bool, Int, Float, Choice, Text };
// How a tab draws the setting. Switch, Slider and Chooser (a list's choices
// as one value with arrows and a dot each, menu_shared.h's bw_menu_combo) are drawn by the shared
// draw_tab; Custom names a drawing function of its own (Smooth Motion's
// rate, the FPS position, the texture pack, the remaps, Better Wind Waker's
// options, the keyboard and controller tables); None is not drawn on its own at all.
enum class Control { None, Switch, Slider, Chooser, Custom };
enum class Tab { Display, Gameplay, Mods, Controls, Config };

// A set of platforms, a bit each.
enum class Os : unsigned { None = 0, Windows = 1, Linux = 2, Mac = 4, All = 7 };
constexpr Os operator|(Os a, Os b) { return static_cast<Os>(static_cast<unsigned>(a) | static_cast<unsigned>(b)); }
constexpr bool includes(Os set, Os os) { return (static_cast<unsigned>(set) & static_cast<unsigned>(os)) != 0; }

// The platform this is built for. BW_SETTINGS_OS (Os::Windows, ...) sets
// another, for the host tests: one platform's rules, compiled on another.
#if defined(BW_SETTINGS_OS)
inline constexpr Os kThisOs = BW_SETTINGS_OS;
#elif defined(_WIN32)
inline constexpr Os kThisOs = Os::Windows;
#elif defined(__APPLE__)
inline constexpr Os kThisOs = Os::Mac;
#else
inline constexpr Os kThisOs = Os::Linux;
#endif

struct Setting {
    const char* key = "";                // environment variable and settings file key
    const char* old_windows = nullptr;   // the old Windows settings file's key, nullptr if none
    Kind kind = Kind::Text;
    const char* fallback = "";           // the default ("" for none); a switch's is `on`
    Os on = Os::None;                    // a switch (Kind::Bool): where it is on by default
    float low = 0.f, high = 0.f;         // Int and Float: the menu's range
    const char* label = nullptr;         // nullptr: drawn as part of another setting's control
    Tab tab = Tab::Display;
    Control control = Control::None;     // how the shared draw_tab draws it; table order is display order
    const char* note = nullptr;          // the quiet line under it
    const char* needs = nullptr;         // a Bool setting that must be on for it to be changed
    const char* needs_set = nullptr;     // and a setting that must have a value (the HD textures' folder)
    const char* group = nullptr;         // a heading drawn before it, "" for a plain line
    // A pane that folds away under this name, closed until it is opened: this
    // row and the ones after it that name it too are drawn inside it. An
    // experimental row in a pane stays there, with its line saying so.
    const char* pane = nullptr;
    const char* shown = nullptr;         // Slider: how its value reads ("%.0f seconds"), nullptr for "%.2f"
    const char* stored = nullptr;        // Slider: how it is written to the file, nullptr for "%.3f"
    // Slider: shown as a factor, 2 to the power of value / doubles_every, read
    // with `shown`; 0 shows the value itself.
    float doubles_every = 0.f;
    // Slider: the bar moves in steps of this much of what it shows (a pad's or
    // key's press is one step); 0 for a twentieth of its range a press.
    float step = 0.f;
    const char* dead_when = nullptr;     // greyed while this setting has a value
    Os next_launch = Os::None;           // where it takes effect only when BlueWake starts again
    Os platforms = Os::All;              // where it exists (the file keeps it, the menu draws it)
    // Where the default is put in the environment at launch, so the game reads
    // it rather than its own: Windows fills every default, as its settings
    // always have; Mac and Linux only where the game's own differs.
    Os fill = Os::Windows;
    // Experimental: drawn at the bottom of the Mods tab under "Experimental",
    // whatever its tab, with this line saying what has not been checked yet.
    // Off by default. Leaving Experimental is removing this line.
    const char* experimental = nullptr;
};

// clang-format off
inline constexpr Setting kSettings[] = {
    {.key = "DOL_AURORA_TEXTURE_PACK", .old_windows = "texture_pack", .label = "HD textures", .tab = Tab::Mods,
     .control = Control::Custom, .next_launch = Os::All},
    // main.c: a pack's files for the game's toon tables (texture_pack_tables.h) left out.
    {.key = "BLUEWAKE_TEXTURE_PACK_KEEP_TABLES", .kind = Kind::Bool, .label = "Keep the game's shading tables",
     .tab = Tab::Mods, .control = Control::Switch,
     .note = "A pack's versions of the tables the game shades with are left out, so Link's hair and metal keep the game's shadows. Hypatia's pack changes them.",
     .needs_set = "DOL_AURORA_TEXTURE_PACK", .next_launch = Os::All},
    // main.c: Aurora's report and dumps of the textures a pack has no file for.
    {.key = "BLUEWAKE_TEXTURE_DUMPS", .kind = Kind::Bool, .label = "Save the textures the pack lacks",
     .tab = Tab::Mods, .control = Control::Switch,
     .note = "For pack makers: each texture the pack has no file for is named in the log and saved once as an editable .dds in texture_dumps, in BlueWake's data folder.",
     .needs_set = "DOL_AURORA_TEXTURE_PACK", .next_launch = Os::All},
    {.key = "BLUEWAKE_ASPECT", .old_windows = "aspect", .kind = Kind::Choice, .fallback = "4:3",
     .label = "Widescreen", .tab = Tab::Mods, .control = Control::Custom, .next_launch = Os::All},
    // letterbox.c: the cutscene's band between the bars zoomed to fill the screen; opening.c: the legend unstretched.
    {.key = "BLUEWAKE_NATIVE_CUTSCENE_FRAMING", .kind = Kind::Bool, .label = "Native cutscene framing",
     .tab = Tab::Mods, .control = Control::Switch,
     .note = "In widescreen, cutscenes fill the screen without black bars, and the opening legend isn't stretched."},
    {.key = "BLUEWAKE_HD_LOOK", .old_windows = "hd_look", .kind = Kind::Bool, .label = "Wind Waker HD look   (F2)",
     .control = Control::Switch,
     .note = "The HD release's look, rebuilt piece by piece. Its settings below turn each piece off on its own. Off by default."},
    // The HD look's parts, on with it (hd_look.c): each can be turned off on
    // its own, and turning the look off takes them all. Folded away under the
    // look, with sun shadows, which are still experimental.
    {.key = "BLUEWAKE_HD_DISTANT_ISLANDS", .kind = Kind::Bool, .on = Os::All,
     .label = "Islands on the horizon from further away", .control = Control::Switch, .needs = "BLUEWAKE_HD_LOOK",
     .pane = "Wind Waker HD look settings"},
    {.key = "BLUEWAKE_HD_AO", .kind = Kind::Bool, .on = Os::All, .label = "Soft shading (ambient occlusion)",
     .control = Control::Switch, .needs = "BLUEWAKE_HD_LOOK",
     .pane = "Wind Waker HD look settings"},
    {.key = "BLUEWAKE_HD_CLOUD_SHADOWS", .kind = Kind::Bool, .label = "Cloud shadows outdoors",
     .control = Control::Switch, .needs = "BLUEWAKE_HD_LOOK",
     .pane = "Wind Waker HD look settings"},
    {.key = "BLUEWAKE_HD_EDGE_LIGHT", .kind = Kind::Bool, .on = Os::All, .label = "Edge light outdoors",
     .control = Control::Switch, .needs = "BLUEWAKE_HD_LOOK",
     .pane = "Wind Waker HD look settings"},
    {.key = "BLUEWAKE_HD_TORCH_LIGHT", .kind = Kind::Bool, .on = Os::All, .label = "Torch light",
     .control = Control::Switch, .needs = "BLUEWAKE_HD_LOOK",
     .pane = "Wind Waker HD look settings"},
    {.key = "BLUEWAKE_HD_FAR_BLUR", .kind = Kind::Bool, .on = Os::All, .label = "A soft distance (far blur)",
     .control = Control::Switch, .needs = "BLUEWAKE_HD_LOOK",
     .pane = "Wind Waker HD look settings"},
    {.key = "BLUEWAKE_HD_BLOOM", .kind = Kind::Bool, .on = Os::All, .label = "Bloom", .control = Control::Switch,
     .needs = "BLUEWAKE_HD_LOOK",
     .pane = "Wind Waker HD look settings"},
    // HD's sky clouds: textures the importer keeps apart (optional/hd-clouds),
    // loaded at launch over the HD textures (hd_look.c).
    {.key = "BLUEWAKE_HD_CLOUDS", .kind = Kind::Bool, .label = "HD's clouds in the sky", .control = Control::Switch,
     .note = "Wind Waker HD's soft sky clouds, from the HD textures. A pack imported before this switch needs importing again.",
     .needs = "BLUEWAKE_HD_LOOK", .needs_set = "DOL_AURORA_TEXTURE_PACK", .pane = "Wind Waker HD look settings",
     .next_launch = Os::All},
    // HD's sky and light (hd_look.c sky()): HD's palettes for every stage, its
    // sunlight for the hour and its light schedule, from the HD textures'
    // optional/hd-sky; with them HD's sky models and its blend in linear
    // light. Each is off until turned on, the HD look on or not; all three
    // follow the menu at once.
    {.key = "BLUEWAKE_HD_SKY", .kind = Kind::Bool, .label = "HD's sky and light", .control = Control::Switch,
     .note = "Wind Waker HD's colours for every place, its brighter sunlight and its earlier sunset. A pack imported before this switch needs importing again.",
     .needs = "BLUEWAKE_HD_LOOK", .needs_set = "DOL_AURORA_TEXTURE_PACK", .pane = "Wind Waker HD look settings",
     .experimental = "Checked on Linux (Vulkan) against Wind Waker HD at Windfall through the day, and at every stage select place once at noon; not yet on Windows or a Mac."},
    {.key = "BLUEWAKE_HD_SKY_MODELS", .kind = Kind::Bool, .label = "HD's taller haze and cloud layers",
     .control = Control::Switch, .needs = "BLUEWAKE_HD_SKY", .pane = "Wind Waker HD look settings"},
    {.key = "BLUEWAKE_HD_SKY_LINEAR", .kind = Kind::Bool, .label = "HD's dawn and dusk colours (blended in linear light)",
     .control = Control::Switch, .needs = "BLUEWAKE_HD_SKY", .pane = "Wind Waker HD look settings"},
    // How strong HD's brighter sunlight is (hd_look.c sky_brightness()): the
    // power its factor for the hour is taken to, as HD's (1/2.2, 1.65 times at
    // noon) or softer, for players who find it too bright.
    {.key = "BLUEWAKE_HD_SUNLIGHT", .kind = Kind::Choice, .fallback = "0.4545", .label = "HD sunlight",
     .control = Control::Chooser, .note = "How much brighter HD's sun makes the scenery and Link.",
     .needs = "BLUEWAKE_HD_SKY", .pane = "Wind Waker HD look settings"},
    {.key = "BLUEWAKE_HD_SUN_SHADOWS", .kind = Kind::Bool, .label = "Sun shadows outdoors (from the HD look)",
     .control = Control::Switch, .needs = "BLUEWAKE_HD_LOOK", .pane = "Wind Waker HD look settings",
     .experimental = "From a shadow map, so what is off screen still casts. Played on Linux (Vulkan) and Windows (Direct3D 12); not yet on a Mac."},
    // How dark the sun shadows are (aurora_set_sun_shadow_strength): HD's, or
    // lighter, for players who find them too dark.
    {.key = "BLUEWAKE_HD_SHADOW_STRENGTH", .kind = Kind::Choice, .fallback = "1", .label = "Sun shadow darkness",
     .control = Control::Chooser, .needs = "BLUEWAKE_HD_SUN_SHADOWS", .pane = "Wind Waker HD look settings"},
    // Wind Waker HD's own light and shadows (hd_look.c bluewake_hd_look_defaults()): HD's versions of the look's
    // parts, with a pack imported from the HD disc (its normals and colours). Off, an imported pack gives the
    // look as it was, on HD's textures. Each part below has its own switch, on with this one.
    {.key = "BLUEWAKE_HD_LIGHT", .kind = Kind::Bool, .label = "Wind Waker HD's own light and shadows",
     .control = Control::Switch,
     .note = "HD's shadows, light on characters, bloom, soft shading, cloud shadows, rim light and far blur, in place of the look's own. Needs HD textures imported from your HD disc.",
     .needs = "BLUEWAKE_HD_LOOK", .needs_set = "DOL_AURORA_TEXTURE_PACK", .pane = "Wind Waker HD look settings",
     .next_launch = Os::All,
     .experimental = "Played on Windows (Direct3D 12) and Linux (Vulkan) against Wind Waker HD in Cemu; not yet on a Mac."},
    {.key = "BLUEWAKE_HD_LIGHT_SHADOWS", .kind = Kind::Bool, .on = Os::All, .label = "HD's sun shadows and shading",
     .control = Control::Switch, .needs = "BLUEWAKE_HD_LIGHT", .pane = "Wind Waker HD look settings",
     .next_launch = Os::All},
    {.key = "BLUEWAKE_HD_LIGHT_CHARACTERS", .kind = Kind::Bool, .on = Os::All, .label = "HD's light on characters",
     .control = Control::Switch, .note = "Needs HD's sky and light for its colours.", .needs = "BLUEWAKE_HD_LIGHT",
     .pane = "Wind Waker HD look settings", .next_launch = Os::All},
    {.key = "BLUEWAKE_HD_LIGHT_BLOOM", .kind = Kind::Bool, .on = Os::All, .label = "HD's bloom",
     .control = Control::Switch, .needs = "BLUEWAKE_HD_LIGHT", .pane = "Wind Waker HD look settings",
     .next_launch = Os::All},
    {.key = "BLUEWAKE_HD_LIGHT_AO", .kind = Kind::Bool, .on = Os::All, .label = "HD's soft shading",
     .control = Control::Switch, .needs = "BLUEWAKE_HD_LIGHT", .pane = "Wind Waker HD look settings",
     .next_launch = Os::All},
    {.key = "BLUEWAKE_HD_LIGHT_CLOUD_SHADOWS", .kind = Kind::Bool, .on = Os::All, .label = "HD's cloud shadows",
     .control = Control::Switch, .needs = "BLUEWAKE_HD_LIGHT", .pane = "Wind Waker HD look settings",
     .next_launch = Os::All},
    {.key = "BLUEWAKE_HD_LIGHT_RIM", .kind = Kind::Bool, .on = Os::All, .label = "HD's rim light",
     .control = Control::Switch, .note = "In place of the edge light, so it needs that on.",
     .needs = "BLUEWAKE_HD_LIGHT", .pane = "Wind Waker HD look settings", .next_launch = Os::All},
    {.key = "BLUEWAKE_HD_LIGHT_FAR_BLUR", .kind = Kind::Bool, .on = Os::All, .label = "HD's far blur",
     .control = Control::Switch, .needs = "BLUEWAKE_HD_LIGHT", .pane = "Wind Waker HD look settings",
     .next_launch = Os::All},
    {.key = "DOL_AURORA_SHOW_FPS", .old_windows = "show_fps", .kind = Kind::Bool,
     .label = "Show the frame rate   (F9)", .control = Control::Switch},
    {.key = "BLUEWAKE_PERF_OVERLAY", .kind = Kind::Choice, .fallback = "off", .label = "Performance panel",
     .control = Control::Chooser,
     .note = "Off, the frame rate alone. Full adds a panel in the corner: the frame times and a graph of them, the "
             "machine's CPU, memory and graphics card load, temperatures, power and clocks, and how the picture is "
             "scaled. F9 cycles all three.",
     .needs = "DOL_AURORA_SHOW_FPS"},
    {.key = "DOL_AURORA_ASPECT_FIT", .old_windows = "keep_aspect", .kind = Kind::Bool, .on = Os::Windows,
     .label = "Keep the picture's shape (black bars rather than stretching)", .control = Control::Custom,
     .next_launch = Os::All},
    // Experimental (the Mods tab's last section).
    {.key = "BLUEWAKE_PICTO_CROP", .old_windows = "picto_crop", .kind = Kind::Bool,
     .label = "Picto Box photos keep their 4:3 shape in widescreen", .tab = Tab::Mods,
     .control = Control::Switch, .next_launch = Os::All,
     .experimental = "Checked on Windows (Direct3D 12) and Linux (Vulkan) at 16:9, 16:10 and 21:9; not yet on a Mac."},
    {.key = "BLUEWAKE_LOOSE_REL_RETRACES", .kind = Kind::Bool,
     .label = "A load time for loose RELs (the stage select's Wind Temple R04 and R08 load)", .tab = Tab::Mods,
     .control = Control::Switch, .next_launch = Os::All,
     .experimental = "Every stage select place checked headless on Windows and Linux; not yet played through, or on a Mac."},
    {.key = "BLUEWAKE_PAUSE_UNFOCUSED", .old_windows = "pause_unfocused", .kind = Kind::Bool,
     .label = "Pause while the window is in the background", .control = Control::Switch},
    {.key = "BLUEWAKE_SHADERS_FIRST", .old_windows = "compile_shaders_first", .kind = Kind::Bool,
     .label = "Compile shaders before playing", .control = Control::Switch,
     .note = "At start, wait until the shaders from earlier play are ready, so nothing is missing from the picture the first time it is drawn. Otherwise they are made while you play.",
     .next_launch = Os::All},
    // Custom: the button that goes fullscreen now is drawn above the switch.
    {.key = "DOL_AURORA_FULLSCREEN", .old_windows = "fullscreen", .kind = Kind::Bool,
     .label = "Start in fullscreen", .control = Control::Custom, .next_launch = Os::All},
    {.key = "DOL_AURORA_RENDER_SCALE", .old_windows = "render_scale", .kind = Kind::Int, .fallback = "0",
     .high = 8.f, .label = "Render resolution", .control = Control::Chooser,
     .note = "Each step draws the game's own picture that many times larger. Window follows the window's pixels. 5x and above need a strong GPU and look sharper mostly on 1440p screens and larger."},
    {.key = "DOL_AURORA_FRAME_INTERP", .old_windows = "smooth_motion", .kind = Kind::Bool,
     .label = "Smooth Motion (experimental)   (F10)", .control = Control::Custom},
    {.key = "DOL_AURORA_FRAME_INTERP_STEPS", .old_windows = "smooth_motion_fps", .kind = Kind::Choice,
     .fallback = "1"},
    {.key = "DOL_AURORA_FRAME_INTERP_PACING", .kind = Kind::Choice,
     .label = "Smooth Motion under sustained load", .control = Control::Chooser,
     .note = "Automatic pauses in-between frames under sustained load. Never pause may turn a presentation stall into a longer hitch. Step down (experimental) drops one in-between frame at a time at 120 Hz and up, instead of stalling.",
     .next_launch = Os::All},
    {.key = "DOL_AURORA_FPS_POSITION", .old_windows = "fps_position", .kind = Kind::Choice,
     .label = "FPS position", .control = Control::Custom, .needs = "DOL_AURORA_SHOW_FPS"},
    {.key = "DOL_AURORA_FORCE_ANISO", .old_windows = "anisotropy", .kind = Kind::Int, .fallback = "1", .low = 1.f,
     .high = 16.f, .label = "Texture filtering", .control = Control::Chooser, .fill = Os::None},
    // Edge smoothing (aurora_set_edge_smoothing, RecompCore #69): over the
    // finished scene before the HUD, FXAA (one pass, 1 to 3) or SMAA (three
    // passes, 4 to 6). A method's levels set how faint an edge it takes and how
    // far along it it looks. Off by default; takes effect at once.
    {.key = "DOL_AURORA_EDGE_SMOOTHING", .kind = Kind::Choice, .fallback = "0", .label = "Edge smoothing",
     .control = Control::Chooser,
     .note = "Smooths jagged edges in the finished picture, before the HUD is drawn. FXAA is cheapest and can "
             "soften fine detail slightly; SMAA keeps detail sharper and costs more. Higher levels smooth "
             "fainter and longer edges. Meant for lower render resolutions."},
    // The game's own distance blur (aurora_set_game_dof): at render scales
    // above 1x it fades, since its half-size copy of the picture is made at the
    // render scale. Default leaves it so; GameCube gives its 1x blur at any
    // scale, Off takes it away.
    {.key = "DOL_AURORA_GAME_DOF", .kind = Kind::Choice, .fallback = "2", .label = "Distance blur",
     .control = Control::Chooser,
     .note = "How soft the game blurs what is far away. Strong and GameCube matter at render scales above 1x."},
    // Where that blur starts (aurora_set_game_dof_start): 0 as the game puts it,
    // each step farther out by the same factor, 2^(3.5 * value / 100). The menu
    // shows that factor (#598), 1.00x to 10.00x a quarter at a time; the file
    // keeps the whole number nearest each (95 for 10x; the game takes up to 100).
    {.key = "DOL_AURORA_GAME_DOF_START", .kind = Kind::Int, .fallback = "0", .high = 95.f,
     .label = "Distance blur starts", .control = Control::Slider,
     .note = "How far out the blur starts, as a multiple of where the game starts it (1.00x), just past what the "
             "camera looks at.",
     .needs = "DOL_AURORA_GAME_DOF", .shown = "%.2fx", .stored = "%.0f", .doubles_every = 100.f / 3.5f,
     .step = 0.25f},
    {.key = "BLUEWAKE_MODS", .old_windows = "betterww", .label = "Better Wind Waker", .tab = Tab::Mods,
     .control = Control::Custom, .next_launch = Os::All},
    {.key = "BLUEWAKE_OPTIONS", .tab = Tab::Mods, .next_launch = Os::All}, // Windows: option.NAME
    // The HUD (game_options.c, hook_hud; through Better Wind Waker's "hud" site,
    // so only with it on): each corner shown or hidden, and Dynamic fading the
    // corners left shown when nothing needs them. All shown, Dynamic off: the
    // game's own HUD. Take effect at once.
    {.key = "BLUEWAKE_HUD_UPPER_LEFT", .kind = Kind::Choice, .fallback = "0", .label = "Upper left: hearts and magic",
     .tab = Tab::Mods, .control = Control::Chooser, .group = "HUD"},
    {.key = "BLUEWAKE_HUD_UPPER_RIGHT", .kind = Kind::Choice, .fallback = "0", .label = "Upper right: the buttons",
     .tab = Tab::Mods, .control = Control::Chooser},
    {.key = "BLUEWAKE_HUD_LOWER_LEFT", .kind = Kind::Choice, .fallback = "0", .label = "Lower left: the minimap",
     .tab = Tab::Mods, .control = Control::Chooser,
     .note = "Map only keeps the minimap and takes away the D-pad cross and its labels."},
    {.key = "BLUEWAKE_HUD_LOWER_RIGHT", .kind = Kind::Choice, .fallback = "0", .label = "Lower right: rupees and keys",
     .tab = Tab::Mods, .control = Control::Chooser},
    {.key = "BLUEWAKE_HUD_DYNAMIC", .kind = Kind::Bool, .label = "Dynamic HUD", .tab = Tab::Mods,
     .control = Control::Switch,
     .note = "The corners left shown fade out when nothing needs them and come back when something does: the hearts "
             "and magic when they change, the buttons when you use an item, both in a fight or locked on; rupees "
             "and keys when you get or spend them; the D-pad cross when you press the D-pad. The minimap stays. "
             "Needs Better Wind Waker on."},
    {.key = "BLUEWAKE_STAGE_SELECT_TOGGLE", .old_windows = "stage_select", .kind = Kind::Bool,
     .label = "Developers' stage select (F7)", .tab = Tab::Gameplay, .control = Control::Custom,
     .note = "F7 during play opens the menu the developers used to jump to any room, from your own file; F7 in the menu goes back. On a controller, Back (View on Xbox, Share or Create on PlayStation) opens these settings and the button below does the same. Off by default.",
     .next_launch = Os::All},
    {.key = "BLUEWAKE_FOREST_WATER_KEEP_TREES", .old_windows = "forest_water_keep_trees", .kind = Kind::Bool,
     .label = "Keep watered trees when time runs out", .tab = Tab::Gameplay, .control = Control::Switch,
     .note = "Forest Water still expires. Refill and continue with the remaining trees.",
     .group = "Forest Water Challenge"},
    {.key = "BLUEWAKE_FOREST_WATER_30_MINUTES", .old_windows = "forest_water_30_minutes", .kind = Kind::Bool,
     .label = "30-minute Forest Water timer", .tab = Tab::Gameplay, .control = Control::Switch,
     .note = "Applies the next time you collect Forest Water. Both options are off by default."},
    // Fast transitions and Jump & Sprint were two settings each (the fades, the
    // sprint's speed). A file holding one half on loads with both off, on every
    // platform (desktop_settings.cpp); the menu's switch sets both halves.
    {.key = "BLUEWAKE_FADE_FRAMES", .old_windows = "fast_transitions", .kind = Kind::Int, .tab = Tab::Gameplay},
    {.key = "BLUEWAKE_FAST_FORWARD", .old_windows = "fast_transitions", .kind = Kind::Bool,
     .on = Os::Linux | Os::Mac, .label = "Fast transitions (short fades, no waiting in the black)",
     .tab = Tab::Gameplay, .control = Control::Switch, .group = "Doors and exits", .next_launch = Os::Windows},
    {.key = "BLUEWAKE_QUICK_DOORS", .old_windows = "quick_doors", .kind = Kind::Bool, .on = Os::Linux | Os::Mac,
     .label = "Quick doors (no walk-in or door closing behind Link)", .tab = Tab::Gameplay,
     .control = Control::Switch, .next_launch = Os::Windows},
    // Sail on Z (mouse_camera.c, sail_on_z_frame): on the boat Z is the sail;
    // the save's Z item is never written. Off by default.
    {.key = "BLUEWAKE_SAIL_ON_Z", .kind = Kind::Bool, .label = "Sail on Z (on the boat, Z raises and lowers the sail)",
     .tab = Tab::Gameplay, .control = Control::Switch,
     .note = "Experimental. Only while Link is on the boat and has the sail. Your Z item stays as you set it, "
             "on the boat and everywhere else, and in your saves. Off by default.",
     .group = "Sailing"},
    {.key = "BLUEWAKE_CLIMB", .old_windows = "climb", .kind = Kind::Bool, .label = "Wall climbing (experimental)",
     .tab = Tab::Gameplay, .control = Control::Switch, .group = "Climbing"},
    {.key = "BLUEWAKE_CLIMB_STAMINA", .old_windows = "climb_stamina", .kind = Kind::Float, .fallback = "12",
     .low = 4.f, .high = 30.f, .label = "Climbing stamina", .tab = Tab::Gameplay, .control = Control::Slider,
     .needs = "BLUEWAKE_CLIMB", .shown = "%.0f seconds", .stored = "%.0f"},
    {.key = "BLUEWAKE_JUMP_BUTTON", .old_windows = "movement_extras", .kind = Kind::Bool,
     .label = "Jump & Sprint (Space or the left bumper jumps; Shift or the left stick click sprints)",
     .tab = Tab::Gameplay, .control = Control::Custom, .group = "Jump & Sprint", .next_launch = Os::Windows,
     .fill = Os::All},
    {.key = "BLUEWAKE_SPRINT_SPEED", .old_windows = "sprint_speed", .kind = Kind::Float, .fallback = "1",
     .tab = Tab::Gameplay, .next_launch = Os::Windows, .fill = Os::All},
    {.key = "BLUEWAKE_SPRINT_CHOICE", .old_windows = "sprint_speed", .kind = Kind::Float, .fallback = "1.5",
     .low = 1.1f, .high = 2.f, .label = "Sprint speed", .tab = Tab::Gameplay, .needs = "BLUEWAKE_JUMP_BUTTON",
     .shown = "%.2fx", .stored = "%.2f"},
    // Holding Tab runs the game faster than realtime; turbo.c divides the
    // retrace pace and skips the sound. Tab only: the right stick's click is
    // first person and its hold is the controller zoom, so the pad stays the
    // game's (the maintainer's review of #629).
    {.key = "BLUEWAKE_TURBO", .kind = Kind::Bool,
     .label = "Speed up while Tab is held",
     .tab = Tab::Gameplay, .control = Control::Custom,
     .note = "Runs the game faster than realtime for as long as Tab is held: the picture keeps up, and "
             "the sound is skipped while it is held and starts again when it is let go. Off by default.",
     .group = "Speed up"},
    {.key = "BLUEWAKE_TURBO_SPEED", .kind = Kind::Float, .fallback = "3", .low = 1.5f, .high = 5.f,
     .label = "Speed-up factor", .tab = Tab::Gameplay, .needs = "BLUEWAKE_TURBO",
     .shown = "%.1fx", .stored = "%.1f"},
    // A and B, and X and Y, swapped (desktop_menu.cpp, apply_controller); the
    // key is the one Swap A and B had, so a file that turned it on keeps it.
    {.key = "BLUEWAKE_PAD_SWAP_AB", .old_windows = "controller_swap_ab", .kind = Kind::Bool,
     .label = "Nintendo button layout", .tab = Tab::Controls, .control = Control::Switch,
     .note = "For Switch controllers and Joy-Cons: A, B, X and Y do what their letters say. On by itself the "
             "first time BlueWake starts with one.",
     .group = "Controller", .dead_when = "BLUEWAKE_BUTTON_MAP"},
    // A new settings file waits for its first controller to choose the Nintendo
    // button layout (desktop_menu.cpp, first_controller_layout); an older file
    // has no such line, so it never waits.
    {.key = "BLUEWAKE_PAD_LAYOUT_PENDING", .kind = Kind::Bool, .tab = Tab::Controls},
    {.key = "BLUEWAKE_PAD_SWAP_LR", .old_windows = "controller_swap_lr", .kind = Kind::Bool,
     .label = "Swap L and R (the triggers)", .tab = Tab::Controls, .control = Control::Switch,
     .dead_when = "BLUEWAKE_BUTTON_MAP"},
    {.key = "BLUEWAKE_DPAD_MENUS", .old_windows = "dpad_menus", .kind = Kind::Bool,
     .label = "D-pad moves the cursor in Items and Quest Status", .tab = Tab::Controls,
     .control = Control::Switch},
    {.key = "BLUEWAKE_BACKGROUND_INPUT", .kind = Kind::Bool,
     .label = "Controller works while another window is in front", .tab = Tab::Controls,
     .control = Control::Switch,
     .note = "The keyboard and mouse stay with the window in front. With Pause while the window is in the "
             "background on, the game waits there anyway."},
    {.key = "BLUEWAKE_BUTTON_MAP", .old_windows = "button_map", .label = "Controller button mapping",
     .tab = Tab::Controls, .control = Control::Custom},
    {.key = "BLUEWAKE_KEY_MAP", .old_windows = "key_map", .label = "Keyboard mapping", .tab = Tab::Controls,
     .control = Control::Custom},
    {.key = "BLUEWAKE_MOUSE_CAMERA", .old_windows = "mouse_camera", .kind = Kind::Bool, .on = Os::All,
     .label = "Mouse camera (click the game to use it)", .tab = Tab::Controls, .control = Control::Switch},
    {.key = "BLUEWAKE_MOUSE_SENSITIVITY", .old_windows = "mouse_sensitivity", .kind = Kind::Float,
     .fallback = "1.0", .low = 0.2f, .high = 3.f, .label = "Mouse sensitivity", .tab = Tab::Controls,
     .control = Control::Slider, .needs = "BLUEWAKE_MOUSE_CAMERA", .shown = "%.2fx", .stored = "%.2f"},
    {.key = "BLUEWAKE_MOUSE_INVERT_Y", .old_windows = "mouse_invert_y", .kind = Kind::Bool,
     .label = "Invert the mouse's up and down", .tab = Tab::Controls, .control = Control::Switch,
     .needs = "BLUEWAKE_MOUSE_CAMERA"},
    {.key = "BLUEWAKE_MOUSE_BUTTONS", .old_windows = "mouse_buttons", .label = "Mouse button mapping",
     .tab = Tab::Controls, .control = Control::Custom, .needs = "BLUEWAKE_MOUSE_CAMERA"},
    {.key = "BLUEWAKE_STICK_CAMERA", .old_windows = "stick_camera", .kind = Kind::Bool, .on = Os::All,
     .label = "Direct right-stick camera and aiming", .tab = Tab::Controls, .control = Control::Switch,
     .note = "On: the right stick turns and tilts the camera at once, with no easing, and its click is first "
             "person. Off: the GameCube camera, where up/down zooms. Still zooming? Press L to center the camera.",
     .group = ""},
    {.key = "BLUEWAKE_STICK_CAMERA_SPEED", .old_windows = "stick_camera_speed", .kind = Kind::Float,
     .fallback = "360", .low = 120.f, .high = 720.f, .label = "Right-stick turn speed", .tab = Tab::Controls,
     .control = Control::Slider, .needs = "BLUEWAKE_STICK_CAMERA", .shown = "%.0f degrees a second",
     .stored = "%.0f"},
    {.key = "BLUEWAKE_STICK_AIM", .kind = Kind::Bool, .on = Os::All,
     .label = "The right stick aims too (first person, items)", .tab = Tab::Controls,
     .control = Control::Switch,
     .note = "Off: the right stick still turns the camera, and first person and items aim with the left stick, "
             "as in the GameCube game.",
     .needs = "BLUEWAKE_STICK_CAMERA"},
    {.key = "BLUEWAKE_STICK_AIM_SPEED", .old_windows = "stick_aim_speed", .kind = Kind::Float, .fallback = "180",
     .low = 60.f, .high = 480.f, .label = "Right-stick aim speed (first person, items)", .tab = Tab::Controls,
     .control = Control::Slider, .needs = "BLUEWAKE_STICK_AIM", .shown = "%.0f degrees a second",
     .stored = "%.0f"},
    {.key = "BLUEWAKE_STICK_ZOOM", .old_windows = "stick_zoom", .kind = Kind::Bool,
     .label = "Hold the right-stick click and move it up/down to zoom", .tab = Tab::Controls,
     .control = Control::Switch,
     .note = "On foot and on the boat; the boat keeps its own distance."},
    {.key = "BLUEWAKE_STICK_ZOOM_SPEED", .old_windows = "stick_zoom_speed", .kind = Kind::Float,
     .fallback = "1.275", .low = 0.25f, .high = 2.f, .label = "Controller zoom speed", .tab = Tab::Controls,
     .control = Control::Slider, .needs = "BLUEWAKE_STICK_ZOOM", .shown = "%.2fx", .stored = "%.3f"},
    // The inverts are not greyed out with the direct camera off. Whether they then
    // reach the game's own camera still differs (desktop_menu.cpp, apply_controller).
    {.key = "BLUEWAKE_STICK_CAMERA_INVERT_X", .old_windows = "controller_invert_x", .kind = Kind::Bool,
     .label = "Invert the right stick's left and right", .tab = Tab::Controls, .control = Control::Switch},
    {.key = "BLUEWAKE_STICK_CAMERA_INVERT_Y", .old_windows = "controller_invert_y", .kind = Kind::Bool,
     .label = "Invert the right stick's up and down", .tab = Tab::Controls, .control = Control::Switch},
    {.key = "BLUEWAKE_AIM_INVERT_Y", .old_windows = "aim_invert_y", .kind = Kind::Bool,
     .label = "Invert the left stick's up and down when aiming (first person, items)", .tab = Tab::Controls,
     .control = Control::Switch},
    {.key = "BLUEWAKE_GYRO_AIM", .old_windows = "gyro_aim", .kind = Kind::Bool,
     .label = "Gyro aiming: move the controller to aim (DualSense, DualShock 4, Switch Pro, Steam Deck)",
     .tab = Tab::Controls, .control = Control::Switch},
    {.key = "BLUEWAKE_GYRO_AIM_SPEED", .old_windows = "gyro_aim_speed", .kind = Kind::Float, .fallback = "1",
     .low = 0.25f, .high = 4.f, .label = "Gyro aim speed", .tab = Tab::Controls, .control = Control::Custom,
     .needs = "BLUEWAKE_GYRO_AIM", .shown = "%.2fx", .stored = "%.2f"},
    {.key = "BLUEWAKE_HAPTICS", .old_windows = "haptics", .kind = Kind::Choice, .fallback = "enhanced",
     .label = "Controller vibration", .tab = Tab::Controls, .control = Control::Custom, .group = "Haptics"},
    {.key = "BLUEWAKE_HAPTICS_STRENGTH", .old_windows = "haptics_strength", .kind = Kind::Int, .fallback = "80",
     .high = 100.f, .label = "Vibration strength", .tab = Tab::Controls},
    {.key = "BLUEWAKE_HAPTICS_TRIGGERS", .old_windows = "haptics_triggers", .kind = Kind::Bool, .on = Os::All,
     .label = "Trigger feedback (Xbox impulse triggers, DualSense trigger vibration)", .tab = Tab::Controls},
    {.key = "BLUEWAKE_DSP_MODE", .old_windows = "lle_audio", .kind = Kind::Choice, .fallback = "hle",
     .tab = Tab::Config, .control = Control::Custom, .group = "Sound", .next_launch = Os::All,
     .fill = Os::All},
    // Performance: the options that trade nothing visible, or very little, for
    // speed, together. Efficient soft effects first (off by default, opt-in).
    // RecompCore #49's soft-effects buffer (aurora_set_efficient_effects), applied live.
    {.key = "DOL_AURORA_EFFICIENT_EFFECTS", .kind = Kind::Bool, .label = "Efficient soft effects",
     .tab = Tab::Config, .control = Control::Switch,
     .note = "Experimental. Draws soft see-through effects, such as haze, smoke, fog and clouds, at lower resolution and blends them in once. Much faster at high render resolutions, slightly softer effects. Off by default; measured on a Steam Deck, not yet on Windows or a Mac.",
     .group = "Performance"},
    // The game's GX commands handed to the renderer a run of bytes at a time
    // rather than one host call per value (gather_pipe_bridge.h). On everywhere:
    // measured on Linux (Steam Deck, +1.7% in Outset, #531); Mac builds with the
    // combined optimizations already batched; Windows pending its measurement.
    {.key = "BLUEWAKE_GATHER_PIPE_BATCH", .kind = Kind::Bool, .on = Os::All,
     .label = "Batch the game's graphics commands", .tab = Tab::Config, .control = Control::Switch,
     .note = "Hands the game's graphics commands to the renderer in runs instead of one at a time. "
             "Takes effect when BlueWake starts again.",
     .next_launch = Os::All},
    // The direct-call gate (#552): one host word read inline before a direct
    // call between translated chunks, instead of a call into the check. On by
    // default on Windows, Linux and the Mac, where it was measured (+12% on
    // Windows and Linux desktops, +5.5% on a Steam Deck, +12.9% on an M3 Max,
    // exact); main.c reads an unset value the same way. Read when the module is set up.
    {.key = "BLUEWAKE_DIRECT_GATE", .kind = Kind::Bool, .on = Os::Windows | Os::Linux | Os::Mac,
     .label = "Faster calls inside the game's code", .tab = Tab::Config, .control = Control::Switch,
     .note = "Checks, without a call, whether the game's code can call its next function "
             "directly. The game plays the same either way; turn it off if you suspect it. Takes "
             "effect when BlueWake starts again.",
     .next_launch = Os::All},
    // The game module's code on 2 MB pages (#554, module_hugepages.h), copied
    // right after the module loads. Opt-in: measured +4.5% on a Steam Deck,
    // exact; costs about 370 MB of memory. The host does it on Linux only.
    {.key = "BLUEWAKE_MODULE_HUGEPAGES", .kind = Kind::Bool,
     .label = "Game code on large memory pages", .tab = Tab::Config, .control = Control::Switch,
     .note = "Experimental. Keeps the game's code on 2 MB memory pages so the processor finds it "
             "faster. Uses about 370 MB more memory. Linux only (elsewhere it does nothing). Off by "
             "default; measured on a Steam Deck. Takes effect when BlueWake starts again.",
     .next_launch = Os::All},
    // The HD look's cloud shadows from a noise texture baked once around the camera
    // (RecompCore #54, DOL_AURORA_CLOUD_NOISE_TEXTURE) instead of four octaves of noise
    // for every pixel of both frames. Opt-in: 14.5% of the frame at 4x with the HD look
    // and Smooth Motion on a Steam Deck; read when the renderer starts.
    {.key = "DOL_AURORA_CLOUD_NOISE_TEXTURE", .kind = Kind::Bool,
     .label = "Faster cloud shadows", .tab = Tab::Config, .control = Control::Switch,
     .note = "Experimental. Works out the HD look's cloud shadows once and reuses them, instead "
             "of for every pixel of every frame. The shadows can differ by less than one shade "
             "step. Off by default; measured on a Steam Deck. Takes effect when BlueWake starts again.",
     .next_launch = Os::All},
    // The HD look's ambient occlusion keeps each quarter-size texel's distance beside its
    // shade (RecompCore #54, DOL_AURORA_AO_PACKED), so its blurs and its upscale don't read
    // the full-size depth again. Opt-in; read when the renderer starts.
    {.key = "DOL_AURORA_AO_PACKED", .kind = Kind::Bool,
     .label = "Faster ambient occlusion", .tab = Tab::Config, .control = Control::Switch,
     .note = "Experimental. Keeps the HD look's shading-in-corners data together so it is read "
             "once instead of again for every pixel. The shading can differ very slightly. Off by "
             "default; measured on a Steam Deck. Takes effect when BlueWake starts again.",
     .next_launch = Os::All},
    // Present with Mailbox instead of the blocking FIFO wherever BlueWake runs
    // (BLUEWAKE_PRESENT_MAILBOX, main.c): under gamescope the FIFO wait held the game
    // thread with Smooth Motion. Opt-in; read when BlueWake starts. BLUEWAKE_VSYNC wins.
    {.key = "BLUEWAKE_PRESENT_MAILBOX", .kind = Kind::Bool,
     .label = "Present without waiting for the display", .tab = Tab::Config, .control = Control::Switch,
     .note = "Experimental. Hands each finished frame to the screen without waiting for a free "
             "slot, so a late frame doesn't hold up the game. The screen still shows whole "
             "frames. Off by default; measured on a Steam Deck. Takes effect when BlueWake starts again.",
     .next_launch = Os::All},
    // Present through Xwayland with FIFO and four swap-chain images instead of gamescope's Vulkan
    // WSI layer (BLUEWAKE_NO_GAMESCOPE_WSI; main.c sets ENABLE_GAMESCOPE_WSI=0 and Mesa's
    // vk_x11_override_min_image_count=4 under gamescope, and keeps FIFO over the Mailbox switch):
    // in Steam Deck Game Mode the layer held the game in present at busy views with Smooth Motion.
    // Opt-in; Linux only (gamescope is Linux's), so the Mac and Windows menus and
    // files leave it out; read when BlueWake starts.
    {.key = "BLUEWAKE_NO_GAMESCOPE_WSI", .kind = Kind::Bool,
     .label = "Present without gamescope's frame layer", .tab = Tab::Config, .control = Control::Switch,
     .note = "Experimental. In Steam Deck Game Mode, hands frames to the screen the plain way instead of "
             "through gamescope's own layer, which can hold the game back in busy places with Smooth Motion. "
             "Every frame is still shown in turn (it overrides \"Present without waiting for the display\"). "
             "Does nothing outside gamescope. Off by default; measured on a Steam Deck. Takes effect when "
             "BlueWake starts again.",
     .next_launch = Os::All, .platforms = Os::Linux},
    // Distance blur: Light (DOL_AURORA_GAME_DOF=1) blurs a full-size copy of the picture in
    // two passes; RecompCore #67 (DOL_AURORA_GAME_DOF_FAST) takes the copy down to half size
    // and blends that back in one pass. Opt-in; read when the renderer first makes that copy.
    {.key = "DOL_AURORA_GAME_DOF_FAST", .kind = Kind::Bool,
     .label = "Faster Light distance blur", .tab = Tab::Config, .control = Control::Switch,
     .note = "Experimental. With Distance blur set to Light, blurs a half-size copy of the picture "
             "instead of the full-size one. The blur can differ very slightly. Does nothing at the "
             "other Distance blur settings. Off by default; measured on a Steam Deck. Takes effect "
             "when BlueWake starts again.",
     .next_launch = Os::All},
    // The HD look's shading leaves a scene's blended effects alone through a mask that draws
    // them again, twice, at the full size; RecompCore #68 (DOL_AURORA_EFFECT_MASK_FAST) draws
    // it at half size. Opt-in; read when the renderer first draws the mask.
    {.key = "DOL_AURORA_EFFECT_MASK_FAST", .kind = Kind::Bool,
     .label = "Faster effects mask", .tab = Tab::Config, .control = Control::Switch,
     .note = "Experimental. With the HD look's shadows or shading on, the sprays, sparks and smoke "
             "of a scene are drawn again at half size instead of full size to keep the shading off "
             "them. Their edges can differ very slightly. Off by default; measured on a Steam Deck. "
             "Takes effect when BlueWake starts again.",
     .next_launch = Os::All},
    // Fixes: corrections to how BlueWake draws the game, off by default until
    // each platform has been checked. The art fixes (#545) are the "moduleart"
    // mod's chunks (mods/moduleart/options.txt), so a build without mods has
    // none and the switch does nothing there.
    {.key = "BLUEWAKE_ART_FIXES", .kind = Kind::Bool,
     .label = "Art fixes for flags, banners and capes (testing)", .tab = Tab::Config,
     .control = Control::Switch,
     .note = "Draws the reefs', Forsaken Fortress's and the cannon boats' flags, the floating barrels' "
             "banners, Darknut's and Phantom Ganon's capes and the goal flag with their own art instead "
             "of noise. Off by default while it is tested. Needs a build with mods. Takes effect when "
             "BlueWake starts again.",
     .group = "Fixes", .next_launch = Os::All},
    // Read the controller, keyboard, mouse buttons and gyro right before the game reads its
    // pad (BLUEWAKE_INPUT_REFRESH, main.c and mouse_camera.c; input delay, #493): without it
    // SDL's state is refreshed only when a frame is presented. Opt-in; read when BlueWake starts.
    // Under a heading of its own, after the fixes' pane.
    {.key = "BLUEWAKE_INPUT_REFRESH", .kind = Kind::Bool,
     .label = "Read input just before the game does", .tab = Tab::Config, .control = Control::Switch,
     .note = "Experimental. Reads the controller, the keyboard, mouse buttons and gyro aim right before the "
             "game takes them, instead of when the last frame was shown, so a press can reach the game up to "
             "a frame sooner. Off by default. Takes effect when BlueWake starts again.",
     .group = "Input", .next_launch = Os::All},
    // The game waits while the menu is open, or runs on with its input kept from
    // it. Off on Windows until a paused game, and the picture behind the menu,
    // are checked there.
    {.key = "BLUEWAKE_MENU_PAUSES", .kind = Kind::Bool, .on = Os::Linux | Os::Mac,
     .label = "Pause the game while the menu is open", .tab = Tab::Config, .control = Control::Switch,
     .group = "The menu"},
    // The menu's text, larger or smaller than the display's own size for it
    // (desktop_theme.h, read every frame).
    {.key = "BLUEWAKE_MENU_TEXT_SIZE", .kind = Kind::Choice, .fallback = "1", .label = "Menu text size",
     .tab = Tab::Config, .control = Control::Chooser},
    // How far the menu's panels, outlines and quiet text stand off its background
    // (desktop_theme.h, read every frame). Its own range, as it is the menu's.
    {.key = "BLUEWAKE_MENU_CONTRAST", .kind = Kind::Float, .fallback = "1.0", .low = 0.6f, .high = 1.8f,
     .label = "Menu contrast", .tab = Tab::Config, .control = Control::Slider,
     .note = "How far this menu's panels, outlines and quiet text stand off its background. It changes as you move it.",
     .shown = "%.2fx", .stored = "%.2f"},
    // Not drawn: where in the game's window the menu was left (its middle, as a
    // share of the window) and the size it was left at, so it opens that way.
    {.key = "BLUEWAKE_MENU_PLACE", .tab = Tab::Config, .fill = Os::None},
    {.key = "BLUEWAKE_MENU_SIZE", .tab = Tab::Config, .fill = Os::None},
    // Not drawn: the texture pack's folder while HD textures are off, so they come back to it.
    {.key = "BLUEWAKE_TEXTURE_PACK_FOLDER", .tab = Tab::Mods, .fill = Os::None},
    // Not drawn: the folder a Dolphin save was last imported from or exported to, where
    // both of Config's Dolphin save pickers open next (dolphin_save_menu.cpp).
    {.key = "BLUEWAKE_DOLPHIN_SAVE_FOLDER", .tab = Tab::Config, .fill = Os::None},
    // Windows only, not drawn: the window's size and place as the player left them, checked at launch.
    {.key = "DOL_AURORA_WINDOW", .old_windows = "window", .platforms = Os::Windows, .fill = Os::None},
    {.key = "BLUEWAKE_WINDOW_POSITION", .old_windows = "window_position", .platforms = Os::Windows,
     .fill = Os::None},
};
// clang-format on

inline constexpr int kCount = sizeof kSettings / sizeof kSettings[0];

// The setting named `key`, or nullptr.
inline const Setting* find(const char* key) {
    for (const Setting& setting : kSettings)
        if (std::strcmp(setting.key, key) == 0)
            return &setting;
    return nullptr;
}

// What a row says for one platform: its default (a switch's "1" or "0"),
// whether it waits for the next launch, whether it exists there, and whether
// its default is filled in.
inline const char* fallback_for(const Setting& s, Os os = kThisOs) {
    if (s.kind == Kind::Bool)
        return includes(s.on, os) ? "1" : "0";
    return s.fallback;
}
inline bool next_launch_on(const Setting& s, Os os = kThisOs) { return includes(s.next_launch, os); }
inline bool exists_on(const Setting& s, Os os = kThisOs) { return includes(s.platforms, os); }
inline bool filled_on(const Setting& s, Os os = kThisOs) { return includes(s.fill, os); }

// A Bool setting's default.
inline bool default_on(const Setting& s, Os os = kThisOs) {
    const char* value = fallback_for(s, os);
    return value[0] != '\0' && value[0] != '0';
}

// A switch's value as the menus show it. Empty is the default, as the game's
// own readers take it: an older settings file keeps a switch it never changed
// as KEY=, which would otherwise read off in the menu while it is on (the
// direct right-stick camera, whose reader is on unless 0).
inline bool switch_on(const char* value, bool fallback) {
    if (value == nullptr || value[0] == '\0')
        return fallback;
    return value[0] != '0' && std::strcmp(value, "off") != 0 && std::strcmp(value, "false") != 0;
}

// A factor slider (doubles_every): what the menu shows for a stored value, on
// the row's step and within its range, and the whole stored value nearest a
// factor shown. Each step keeps a stored value of its own, so a value read
// back from the file shows the step it was saved from.
inline float factor_low(const Setting& s) { return std::exp2(s.low / s.doubles_every); }
inline float factor_on_step(const Setting& s, float factor) {
    return s.step > 0.f ? factor_low(s) + std::round((factor - factor_low(s)) / s.step) * s.step : factor;
}
// The last step at or under the stored maximum's factor (10.00x for 95's 10.02x).
inline float factor_high(const Setting& s) {
    const float top = std::exp2(s.high / s.doubles_every);
    const float high = factor_on_step(s, top);
    return high > top ? high - s.step : high;
}
inline float factor_shown(const Setting& s, float stored) {
    const float factor = factor_on_step(s, std::exp2(std::round(stored) / s.doubles_every));
    return factor < factor_low(s) ? factor_low(s) : factor > factor_high(s) ? factor_high(s) : factor;
}
inline float factor_stored(const Setting& s, float factor) {
    const float stored = std::round(s.doubles_every * std::log2(factor));
    return stored < s.low ? s.low : stored > s.high ? s.high : stored;
}

} // namespace bw_settings
