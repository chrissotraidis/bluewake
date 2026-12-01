#ifndef BLUEWAKE_GAME_OPTIONS_H
#define BLUEWAKE_GAME_OPTIONS_H

#include "core/cpu.h"

#include <stdbool.h>

// Game options (mods/betterww/options.txt, docs/MODS.md): Better Wind Waker's
// settings as switches. The option sites in the composite read the switches;
// this sets them, runs the native code at the hook sites, writes the options'
// values and patches the message data for instant text.
//
// BLUEWAKE_OPTIONS adjusts the defaults: a comma-separated list of option
// names, each turned on, or off when it starts with '-'; "none" first turns
// every option off. The options take effect only while the mod that carries
// their sites ("betterww") is enabled. The art fixes' option
// (mods/moduleart/options.txt) has no switch of its own: it is on while its
// mod ("moduleart") is, and is not one of the options listed below.

// The art fixes' window for a pointer into one of the four modules' own data
// (main.c's host_art_fix_window), or the pointer unchanged.
typedef u32 (*BluewakeArtFixWindowFn)(u32 address);

// At boot, after the mods are enabled and before the first dispatch.
// `art_fix_window` is NULL unless the art fixes are on.
void bluewake_game_options_enable(void* lib, CPUState* cpu, bool mod_enabled, BluewakeArtFixWindowFn art_fix_window);
// Once per retrace.
void bluewake_game_options_retrace(CPUState* cpu);
// A save state was loaded: instant text looks for the messages again
// (`reapply`; without it the state's messages are left as they are).
void bluewake_game_options_state_loaded(bool reapply);
// The options the game module offers, for a settings menu: the name at a
// position (the setting's key), its title, whether it is on by default and
// whether it is on now; NULL past the last, or before the game has started.
const char* bluewake_game_options_describe(u32 position, const char** title, bool* default_on, bool* on);
// Better Wind Waker's "invert camera left and right" is on (the game's C-stick
// then already turns the camera the way the mouse does).
bool bluewake_game_options_invert_camera_x(void);
// The HUD settings (BLUEWAKE_HUD_*) read again: at boot and when one changes.
// They act through the "hud" option's site, so only while Better Wind Waker is on.
void bluewake_hud_reload(void);

#endif
