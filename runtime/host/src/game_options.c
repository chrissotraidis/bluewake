#include "game_options.h"
#include "bmg_patch.h"
#include "sail_steady.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The native code at the options' hook sites (the ids in mods/betterww/
// options.txt and mods/moduleart/options.txt). Each of Better Wind Waker's does
// what its added assembly does at the same place, on the guest state the site
// hands it.
enum {
    HOOK_SWING_TURN = 1,
    HOOK_INVERT_CAMERA_X = 2,
    HOOK_SAIL_WIND = 3,
    HOOK_SAIL_BRAKE = 4,
    HOOK_SAIL_IDLE_BRAKE = 5,
    HOOK_HD_TRIFORCE = 6,
    HOOK_SAIL_STEADY = 7,
    HOOK_ART_FIX = 8,
    HOOK_HUD = 9,
    HOOK_HERO_DAMAGE = 10,
    HOOK_HERO_NO_HEARTS = 11,
};

typedef u32 (*NativeHookFn)(CPUState* ctx, u32 id);
typedef void (*OptionWriteFn)(void* user, u32 address, const u8* bytes, u32 size);

typedef const char* (*OptionFn)(u32, u32*, u32*, const char**);

static volatile unsigned char* g_flags;
static OptionFn g_option;
static CPUState* g_cpu;
static u32 g_instant_text;
static u32 g_brisk_sail;
static u32 g_invert_camera_x;
static BluewakeArtFixWindowFn g_art_fix_window;

static bool option_on(u32 index) { return g_flags != NULL && index != 0u && g_flags[index] != 0u; }

static float f32_from_bits(u32 bits) {
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static void set_single(CPUState* cpu, u32 reg, float value) {
    // As lfs leaves it: the single's value in both halves.
    cpu->fpr[reg] = value;
    cpu->ps1[reg] = value;
}

static s32 truncate_to_s32(float value) {
    // fctiwz: toward zero, saturating.
    if (value != value)
        return (s32)0x80000000u;
    if (value >= 2147483647.0f)
        return 0x7FFFFFFF;
    if (value <= -2147483648.0f)
        return (s32)0x80000000u;
    return (s32)value;
}

// Turn while swinging (procRopeSwing, before the lfs the patch branched from):
// the stick's horizontal axis turns Link by up to the rope's base rotation
// speed a frame, ignoring the stick's first quarter. r31 is the player.
static u32 hook_swing_turn(CPUState* cpu) {
    const float stick = f32_from_bits(mem_read32(cpu, 0x803A4DF0u));
    const float base = f32_from_bits(mem_read32(cpu, 0x803FA2E8u));
    const s32 velocity = truncate_to_s32(base * stick);
    const s32 threshold = (s32)((u32)truncate_to_s32(base) >> 2);
    if (velocity >= threshold || velocity <= -threshold) {
        const u32 player = cpu->gpr[31];
        const u16 angle = (u16)(mem_read16(cpu, player + 0x20Eu) - (u32)velocity);
        mem_write16(cpu, player + 0x20Eu, angle);
        mem_write16(cpu, player + 0x206u, angle);
    }
    return 0u;
}

// Swift Sail's wind, after KoRL's sail sound call: the wind blows the way he
// faces, rounded to the nearest eighth of a turn, through the game's own
// dKyw_tact_wind_set(0, angle). The call is made by returning into it with the
// link register pointing back at this site; the second visit is the return.
static bool g_sail_wind_returning;

static u32 hook_sail_wind(CPUState* cpu) {
    if (g_sail_wind_returning) {
        g_sail_wind_returning = false;
        return 0u;
    }
    const u32 korl = mem_read32(cpu, 0x803CA75Cu);
    if (korl == 0u)
        return 0u;
    const s32 facing = -(s32)(s16)mem_read16(cpu, korl + 0x206u) + 0x4000 + 0x1000;
    g_sail_wind_returning = true;
    cpu->gpr[3] = 0u;
    cpu->gpr[4] = (u32)facing & 0xFFFFE000u;
    cpu->lr = cpu->pc;
    return 0x8008A7D0u; // dKyw_tact_wind_set__Fss
}

// Swift Sail's steadier boat (sail_steady.h), in daShip_c::setYPos after the
// game holds him between 40 above and 60 below the water: r30 is the boat,
// current.pos.y at 0x1FC, his height's speed at 0x3D0, the water's at 0x3F4.
static u32 hook_sail_steady(CPUState* cpu) {
    const u32 ship = cpu->gpr[30];
    float y = f32_from_bits(mem_read32(cpu, ship + 0x1FCu));
    float sink = f32_from_bits(mem_read32(cpu, ship + 0x3D0u));
    const float water = f32_from_bits(mem_read32(cpu, ship + 0x3F4u));
    if (sail_steady(&y, water, &sink)) {
        u32 bits;
        memcpy(&bits, &y, sizeof bits);
        mem_write32(cpu, ship + 0x1FCu, bits);
        memcpy(&bits, &sink, sizeof bits);
        mem_write32(cpu, ship + 0x3D0u, bits);
    }
    return 0u;
}

// Shorter Triforce quest, after the chest's item is read into r4 for
// fopAcM_createItemForTrBoxDemo: Triforce Chart n (item 0xFF - n, so 0xFE is
// Chart 1 and 0xF7 Chart 8) becomes Triforce Shard n (0x60 + n), the shard
// that chart leads to, for the five charts Wind Waker HD turned into shards.
// Charts 1, 3 and 5 stay charts. (0x79-0x80 are the "deciphered" flags Tingle
// gives, not the charts.)
static u32 hook_hd_triforce(CPUState* cpu) {
    const u32 item = cpu->gpr[4];
    if (item < 0xF7u || item > 0xFEu)
        return 0u;
    const u32 chart = 0xFFu - item;
    if (chart == 1u || chart == 3u || chart == 5u)
        return 0u;
    cpu->gpr[4] = 0x60u + chart;
    fprintf(stderr, "[options] hd triforce: chest's Triforce Chart %u gives Triforce Shard %u\n", chart, chart);
    return 0u;
}

// The HUD (BLUEWAKE_HUD_*, docs/MODS.md "HUD"): each corner shown or hidden,
// and with Dynamic on, the corners left shown fade out when nothing needs
// them. The hook is at the start of dMeter_gaugeAlpha, the meter's last step
// each game frame (r3 the meter): every pane's alpha for the frame is decided
// by then, and the hearts' and magic's (0x2FBC, 0x2FC0) are about to be
// applied. A pane's alpha is a byte at +0x35, the panes 0x38 apart.
enum { HUD_UL, HUD_UR, HUD_LR, HUD_CROSS, HUD_CAMERA, HUD_GROUPS };

static struct {
    bool dynamic;
    u8 corner[4];  // upper left, upper right, lower left (0 shown, 1 map only, 2 hidden), lower right
} g_hud;

typedef struct HudRange {
    u16 first, end;  // meter offsets: the panes from first up to end
    u8 group;        // HUD_UR, HUD_LR, HUD_CROSS or HUD_GROUPS for the lower left's other panes
} HudRange;

static const HudRange kHudPanes[] = {
    {0x1CC8u, 0x2A20u, HUD_UR},      // R, B, A, X, Y, Z, their counts and the arrows
    {0x1980u, 0x1CC8u, HUD_LR},      // the keys and the rupees
    {0x2A20u, 0x2A90u, HUD_LR},      // the wallet
    {0x02C0u, 0x02F8u, HUD_CROSS},   // the D-pad cross
    {0x0100u, 0x01A8u, HUD_CROSS},   // the D-pad's labels round the minimap
    {0x02F8u, 0x0330u, HUD_GROUPS},  // the wind arrow by the minimap
    {0x1210u, 0x1980u, HUD_GROUPS},  // the sea compass and the clock
};
enum { HUD_PANE_COUNT = 61 + 15 + 2 + 1 + 3 + 1 + 34 };  // kHudPanes' panes

// The meter's particle emitters (JPABaseEmitter pointers) and their corners.
static const struct {
    u16 offset;
    u8 group;
} kHudEmitters[] = {
    {0x2F20u, HUD_LR},  // mpRupyParticle: the rupees' sparkle
    {0x2F24u, HUD_UR},  // the light and magic arrows' glows on the item buttons
    {0x2F28u, HUD_UR},
    {0x2F2Cu, HUD_UR},  // Forest Water's sparkles on its button
    {0x2F30u, HUD_UR},
};
enum { HUD_EMITTER_COUNT = sizeof kHudEmitters / sizeof kHudEmitters[0] };

static struct {
    u32 meter;
    u8 seen[HUD_PANE_COUNT], wrote[HUD_PANE_COUNT];
    bool valid[HUD_PANE_COUNT];
    u32 emitter[HUD_EMITTER_COUNT];
    u8 emitter_seen[HUD_EMITTER_COUNT], emitter_wrote[HUD_EMITTER_COUNT];
    bool emitter_valid[HUD_EMITTER_COUNT];
    float level[HUD_GROUPS];
    u16 hold[HUD_GROUPS];
    bool game_shows[HUD_GROUPS];  // the game drew the group itself (last frame's panes)
    u8 hp, max_hp, magic, keys, camera_icon;
    u16 rupees;
} g_hud_state;

enum { HUD_HOLD_FRAMES = 90 };  // about 3 seconds after the last reason to show
static const float kHudFadeIn = 1.0f / 5.0f, kHudFadeOut = 1.0f / 18.0f;

static int hud_env(const char* key) {
    const char* value = getenv(key);
    return value != NULL && value[0] != '\0' ? atoi(value) : 0;
}

void bluewake_hud_reload(void) {
    g_hud.dynamic = hud_env("BLUEWAKE_HUD_DYNAMIC") != 0;
    g_hud.corner[0] = (u8)(hud_env("BLUEWAKE_HUD_UPPER_LEFT") != 0 ? 2 : 0);
    g_hud.corner[1] = (u8)(hud_env("BLUEWAKE_HUD_UPPER_RIGHT") != 0 ? 2 : 0);
    const int lower_left = hud_env("BLUEWAKE_HUD_LOWER_LEFT");
    g_hud.corner[2] = (u8)(lower_left < 0 || lower_left > 2 ? 0 : lower_left);
    g_hud.corner[3] = (u8)(hud_env("BLUEWAKE_HUD_LOWER_RIGHT") != 0 ? 2 : 0);
    fprintf(stderr, "[hud] upper left %s, upper right %s, lower left %s, lower right %s, dynamic %s\n",
            g_hud.corner[0] ? "hidden" : "shown", g_hud.corner[1] ? "hidden" : "shown",
            g_hud.corner[2] == 2 ? "hidden" : g_hud.corner[2] == 1 ? "map only" : "shown",
            g_hud.corner[3] ? "hidden" : "shown", g_hud.dynamic ? "on" : "off");
}

// One group's fade: in over 5 frames when shown for a reason, held 3 seconds,
// out over 18; eased as the game eases its own HUD's fades (squared). The 3
// seconds count only while the game itself shows the group, so a reason that
// comes while the game hides its HUD (a respawn after a fall, a cutscene)
// still gets its full 3 seconds once the HUD is back.
static float hud_fade(u32 group) {
    float level = g_hud_state.level[group];
    if (g_hud_state.hold[group] > 0u) {
        if (g_hud_state.game_shows[group])
            --g_hud_state.hold[group];
        level = level + kHudFadeIn > 1.0f ? 1.0f : level + kHudFadeIn;
    } else {
        level = level - kHudFadeOut < 0.0f ? 0.0f : level - kHudFadeOut;
    }
    g_hud_state.level[group] = level;
    return level * level;
}

static void scale_f32(CPUState* cpu, u32 address, float factor) {
    float value = f32_from_bits(mem_read32(cpu, address)) * factor;
    u32 bits;
    memcpy(&bits, &value, sizeof bits);
    mem_write32(cpu, address, bits);
}

static u32 hook_hud(CPUState* cpu) {
    const u32 meter = cpu->gpr[3];
    if (meter != g_hud_state.meter) {  // a new meter: start with everything shown
        memset(&g_hud_state, 0, sizeof g_hud_state);
        g_hud_state.meter = meter;
        for (u32 group = 0; group < HUD_GROUPS; ++group) {
            g_hud_state.level[group] = 1.0f;
            g_hud_state.hold[group] = HUD_HOLD_FRAMES;
        }
    }
    // Paused, the game's own HUD stays as it is, every corner.
    if (mem_read8(cpu, 0x803F7097u) != 0u)  // dMenu_pause
        return 0u;

    // Why each group would show: a fight near by (the battle music's test,
    // dAttention_c's nearest enemy at 0x803CA57C) or a lock-on; the hearts or
    // magic changing; X, Y or Z pressed; rupees or keys counted up or down; the
    // D-pad pressed or the cross changing its layout.
    const bool fight = f32_from_bits(mem_read32(cpu, 0x803CA57Cu)) < 10000.0f || mem_read8(cpu, 0x803CA428u) == 1u;
    const u8 hp = mem_read8(cpu, meter + 0x301Fu), max_hp = mem_read8(cpu, meter + 0x301Eu);
    const u8 magic = mem_read8(cpu, 0x803C4C1Cu);  // the save's magic
    const bool flying = (mem_read32(cpu, meter + 0x3004u) & 0x40000u) != 0u;  // Medli's or Makar's flight gauge
    const bool life = mem_read16(cpu, meter + 0x300Au) != 0u || mem_read16(cpu, meter + 0x300Cu) != 0u ||
                      hp != g_hud_state.hp || max_hp != g_hud_state.max_hp || magic != g_hud_state.magic || flying;
    const u8 trig = mem_read8(cpu, 0x803A4E22u), trig2 = mem_read8(cpu, 0x803A4E23u);  // pad 0's new presses
    const bool item = (trig & 0x08u) != 0u || (trig2 & 0x60u) != 0u;
    // A camera icon under the buttons (dMap_c::mIconDispMode: the free
    // camera's or the look-around one) coming on or changing: it shows alone.
    const u8 camera_icon = mem_read8(cpu, 0x803F6A96u);
    const bool camera = camera_icon != 0u && camera_icon != g_hud_state.camera_icon;
    g_hud_state.camera_icon = camera_icon;
    const u16 rupees = mem_read16(cpu, meter + 0x3008u);
    const u8 keys = mem_read8(cpu, meter + 0x301Du);
    const bool wallet = mem_read32(cpu, meter + 0x2FFCu) != 0u || mem_read16(cpu, meter + 0x300Eu) != 0u ||
                        rupees != g_hud_state.rupees || keys != g_hud_state.keys;
    const bool dpad = (trig & 0xF0u) != 0u || mem_read16(cpu, meter + 0x02C0u + 0x36u) != 0u;
    g_hud_state.hp = hp;
    g_hud_state.max_hp = max_hp;
    g_hud_state.magic = magic;
    g_hud_state.rupees = rupees;
    g_hud_state.keys = keys;

    // What the game shows this frame, before any of it is scaled: the hearts'
    // and magic's alpha, and the camera icon. The panes' groups are seen below.
    g_hud_state.game_shows[HUD_UL] = f32_from_bits(mem_read32(cpu, meter + 0x2FBCu)) > 0.0f ||
                                     f32_from_bits(mem_read32(cpu, meter + 0x2FC0u)) > 0.0f;
    g_hud_state.game_shows[HUD_CAMERA] = camera_icon != 0u;

    // Each group's reason starts its 3 seconds. Then every group on screen
    // takes the longest hold among them, so what is shown fades out together;
    // a group already gone comes back only for its own reason. A group the
    // game hides, or one set to Hidden, neither gives nor takes a hold.
    const bool wanted[HUD_GROUPS] = {fight || life, fight || item, wallet, dpad, camera};
    const bool set_shown[HUD_GROUPS] = {!g_hud.corner[0], !g_hud.corner[1], !g_hud.corner[3], !g_hud.corner[2],
                                        !g_hud.corner[1]};
    bool on_screen[HUD_GROUPS];
    u16 longest = 0u;
    for (u32 group = 0; group < HUD_GROUPS; ++group) {
        if (wanted[group])
            g_hud_state.hold[group] = HUD_HOLD_FRAMES;
        on_screen[group] = set_shown[group] && g_hud_state.game_shows[group] &&
                           (wanted[group] || g_hud_state.level[group] > 0.0f);
        if (on_screen[group] && g_hud_state.hold[group] > longest)
            longest = g_hud_state.hold[group];
    }
    float factor[HUD_GROUPS + 1];
    for (u32 group = 0; group < HUD_GROUPS; ++group) {
        if (on_screen[group])
            g_hud_state.hold[group] = longest;
        factor[group] = hud_fade(group);
    }
    if (!g_hud.dynamic)
        factor[HUD_UL] = factor[HUD_UR] = factor[HUD_LR] = factor[HUD_CROSS] = factor[HUD_CAMERA] = 1.0f;
    if (factor[HUD_CAMERA] < factor[HUD_UR])  // shown with the buttons too
        factor[HUD_CAMERA] = factor[HUD_UR];
    if (g_hud.corner[0])
        factor[HUD_UL] = 0.0f;
    if (g_hud.corner[1])
        factor[HUD_UR] = factor[HUD_CAMERA] = 0.0f;
    if (g_hud.corner[3])
        factor[HUD_LR] = 0.0f;
    if (g_hud.corner[2])
        factor[HUD_CROSS] = 0.0f;
    factor[HUD_GROUPS] = g_hud.corner[2] == 2u ? 0.0f : 1.0f;

    // The hearts' and magic's alpha, which this function applies next.
    if (factor[HUD_UL] < 1.0f) {
        scale_f32(cpu, meter + 0x2FBCu, factor[HUD_UL]);
        scale_f32(cpu, meter + 0x2FC0u, factor[HUD_UL]);
    }
    // The minimap's own alpha (dMap_c::mAlpha), set by dMeter_menuPlusMove each frame.
    if (factor[HUD_GROUPS] == 0.0f)
        mem_write8(cpu, 0x803F6A89u, 0u);
    // The camera icons under the buttons (the free camera's, and the look-around
    // one), drawn by the map and set afresh each frame before this by
    // mapCtrlDisp_c::moveMapCtrlDisp: shown alone when they come on or change,
    // and with the buttons; gone when the upper right is Hidden
    // (dMap_c::mIconDispMode, mIconFreeAlpha, mIconSelfAlpha).
    if (factor[HUD_CAMERA] < 1.0f) {
        if (factor[HUD_CAMERA] == 0.0f)
            mem_write8(cpu, 0x803F6A96u, 0u);
        mem_write8(cpu, 0x803F6A97u, (u8)(mem_read8(cpu, 0x803F6A97u) * factor[HUD_CAMERA] + 0.5f));
        mem_write8(cpu, 0x803F6A98u, (u8)(mem_read8(cpu, 0x803F6A98u) * factor[HUD_CAMERA] + 0.5f));
    }
    // The panes. A pane the game did not set again this frame still holds what
    // was written last frame: it is scaled from what the game set before.
    u32 slot = 0u;
    bool shows[HUD_GROUPS + 1] = {false};
    for (u32 r = 0; r < sizeof kHudPanes / sizeof kHudPanes[0]; ++r) {
        const u32 group = kHudPanes[r].group;
        const float f = factor[group];
        for (u32 offset = kHudPanes[r].first; offset < kHudPanes[r].end && slot < HUD_PANE_COUNT;
             offset += 0x38u, ++slot) {
            const u32 address = meter + offset + 0x35u;
            const u8 now = mem_read8(cpu, address);
            u8 game = now;
            if (g_hud_state.valid[slot] && now == g_hud_state.wrote[slot])
                game = g_hud_state.seen[slot];
            const u8 out = (u8)(game * f + 0.5f);
            if (out != now)
                mem_write8(cpu, address, out);
            g_hud_state.seen[slot] = game;
            g_hud_state.wrote[slot] = out;
            g_hud_state.valid[slot] = true;
            shows[group] = shows[group] || game != 0u;
        }
    }
    // The buttons, rupees and keys, and the cross: counted from next frame.
    g_hud_state.game_shows[HUD_UR] = shows[HUD_UR];
    g_hud_state.game_shows[HUD_LR] = shows[HUD_LR];
    g_hud_state.game_shows[HUD_CROSS] = shows[HUD_CROSS];
    // The HUD's particles, which are emitters, not panes: the rupees' sparkle
    // and the item buttons' glows (light arrows, Forest Water). Each is scaled
    // by its emitter's global alpha (JPABaseEmitter::mGlobalPrmColor.a, +0x1FF),
    // kept as the panes' are: from what the game set, never compounded.
    for (u32 e = 0; e < HUD_EMITTER_COUNT; ++e) {
        const u32 emitter = mem_read32(cpu, meter + kHudEmitters[e].offset);
        if (emitter != g_hud_state.emitter[e]) {
            g_hud_state.emitter[e] = emitter;
            g_hud_state.emitter_valid[e] = false;
        }
        if (emitter < 0x80000000u || emitter >= 0x81800000u)
            continue;
        const u32 address = emitter + 0x1FFu;
        const u8 now = mem_read8(cpu, address);
        u8 game = now;
        if (g_hud_state.emitter_valid[e] && now == g_hud_state.emitter_wrote[e])
            game = g_hud_state.emitter_seen[e];
        const u8 out = (u8)(game * factor[kHudEmitters[e].group] + 0.5f);
        if (out != now)
            mem_write8(cpu, address, out);
        g_hud_state.emitter_seen[e] = game;
        g_hud_state.emitter_wrote[e] = out;
        g_hud_state.emitter_valid[e] = true;
    }
    return 0u;
}

// Hero Mode, at the start of daPy_lk_c::setDamagePoint(f32): every loss of
// life Link takes (f1 below zero) counts twice, as in Wind Waker HD. Enemies,
// traps, fire and lava all take life through this function; healing (f1 above
// zero) is left alone.
static u32 hook_hero_damage(CPUState* cpu) {
    const float amount = (float)cpu->fpr[1];
    if (amount < 0.0f)
        set_single(cpu, 1, amount * 2.0f);
    return 0u;
}

// Hero Mode, in daItem_c::_daItem_create once the item's number is in r0: a
// Recovery Heart (0x00) or three of them (0x1E) is not created, the way the
// game skips an item that was already picked up (setLoadError and
// cPhs_ERROR_e at 0x800F5574). Grass, pots, enemies and placed hearts all
// create their hearts here; fairies, potions, Heart Pieces, Heart Containers
// and chests' items are other items or actors.
static u32 hook_hero_no_hearts(CPUState* cpu) {
    const u32 item = cpu->gpr[0] & 0xFFu;
    if (item != 0x00u && item != 0x1Eu)
        return 0u;
    static u32 skipped;
    if (++skipped <= 3u || skipped % 50u == 0u)
        fprintf(stderr, "[options] hero mode: no Recovery Heart (item 0x%02X, %u so far)\n", item, skipped);
    return 0x800F5574u;
}

static u32 native_hook(CPUState* cpu, u32 id) {
    // The first call of each hook is logged: it shows a setting's code ran.
    static u32 seen;
    if (id < 32u && (seen & (1u << id)) == 0u) {
        seen |= 1u << id;
        fprintf(stderr, "[options] hook %u first ran at pc=0x%08X\n", id, cpu->pc);
    }
    switch (id) {
    case HOOK_SWING_TURN:
        return hook_swing_turn(cpu);
    case HOOK_INVERT_CAMERA_X:
        // After the C-stick's horizontal axis is loaded for the camera.
        cpu->fpr[1] = -cpu->fpr[1];
        return 0u;
    case HOOK_SAIL_WIND:
        return hook_sail_wind(cpu);
    case HOOK_SAIL_BRAKE:
        // cLib_addCalc's largest and smallest step when A stops the boat
        // (1.0 and 0.1 in the game).
        set_single(cpu, 3, option_on(g_brisk_sail) ? 3.0f : 2.0f);
        set_single(cpu, 4, 0.2f);
        return 0u;
    case HOOK_SAIL_IDLE_BRAKE:
        // ... and when Link is knocked off a moving boat (1.0 and 0.05).
        set_single(cpu, 3, option_on(g_brisk_sail) ? 4.0f : 2.0f);
        set_single(cpu, 4, option_on(g_brisk_sail) ? 0.2f : 0.1f);
        return 0u;
    case HOOK_HD_TRIFORCE:
        return hook_hd_triforce(cpu);
    case HOOK_SAIL_STEADY:
        return hook_sail_steady(cpu);
    case HOOK_ART_FIX:
        // Before a call to GXInitTexObj, GXInitTexObjCI, GXInitTlutObj or
        // GXSetArray: the art's pointer is r4 in each.
        if (g_art_fix_window != NULL)
            cpu->gpr[4] = g_art_fix_window(cpu->gpr[4]);
        return 0u;
    case HOOK_HUD:
        return hook_hud(cpu);
    case HOOK_HERO_DAMAGE:
        return hook_hero_damage(cpu);
    case HOOK_HERO_NO_HEARTS:
        return hook_hero_no_hearts(cpu);
    default:
        return 0u;
    }
}

static void write_guest(void* user, u32 address, const u8* bytes, u32 size) {
    for (u32 i = 0; i < size; ++i)
        mem_write8((CPUState*)user, address + i, bytes[i]);
}

static bool named(const char* list, const char* name, bool* on) {
    const size_t len = strlen(name);
    bool found = false;
    for (const char* p = list; p != NULL && *p != '\0';) {
        const char* end = strchr(p, ',');
        size_t n = end ? (size_t)(end - p) : strlen(p);
        bool value = true;
        const char* word = p;
        if (n > 0 && *word == '-') {
            value = false;
            ++word;
            --n;
        }
        if (n == len && strncmp(word, name, n) == 0) {
            *on = value;
            found = true;
        }
        p = end ? end + 1 : NULL;
    }
    return found;
}

void bluewake_game_options_enable(void* lib, CPUState* cpu, bool mod_enabled, BluewakeArtFixWindowFn art_fix_window) {
    typedef volatile unsigned char* (*FlagsFn)(void);
    typedef void (*SetHookFn)(NativeHookFn);
    typedef u32 (*CountFn)(void);
    typedef u32 (*WritesFn)(OptionWriteFn, void*);
    FlagsFn flags = (FlagsFn)dlsym(lib, "bluewake_composite_option_flags");
    SetHookFn set_hook = (SetHookFn)dlsym(lib, "bluewake_composite_set_native_hook");
    CountFn count = (CountFn)dlsym(lib, "bluewake_composite_option_count");
    OptionFn option = (OptionFn)dlsym(lib, "bluewake_composite_option");
    WritesFn writes = (WritesFn)dlsym(lib, "bluewake_composite_option_writes");
    const u32 options = count ? count() : 0u;
    if (flags == NULL || set_hook == NULL || option == NULL || options == 0u)
        return;
    g_flags = flags();
    g_option = option;
    g_cpu = cpu;
    g_art_fix_window = art_fix_window;
    set_hook(native_hook);

    const char* wanted = getenv("BLUEWAKE_OPTIONS");
    const bool none = wanted != NULL && strncmp(wanted, "none", 4) == 0;
    u32 swift = 0u;
    char list[768] = "";
    for (u32 i = 0; i < options; ++i) {
        u32 index = 0u, default_on = 0u;
        const char* name = option(i, &index, &default_on, NULL);
        bool on = default_on != 0u && !none;
        named(wanted, name, &on);
        on = on && mod_enabled;
        if (default_on == 2u)
            on = art_fix_window != NULL; // always: on with its mod, which only the art fixes have
        if (strcmp(name, "instant_text") == 0)
            g_instant_text = index;
        else if (strcmp(name, "brisk_sail") == 0)
            g_brisk_sail = index;
        else if (strcmp(name, "invert_camera_x") == 0)
            g_invert_camera_x = index;
        else if (strcmp(name, "swift_sail") == 0)
            swift = index;
        // The HUD's site has no switch in Better Wind Waker's list: the HUD
        // settings decide what it does, and it does nothing at their defaults.
        if (strcmp(name, "hud") == 0)
            on = mod_enabled;
        g_flags[index] = on ? 1u : 0u;
        if (on)
            snprintf(list + strlen(list), sizeof list - strlen(list), "%s%s", list[0] ? "," : "", name);
    }
    // Brisk Sail is Swift Sail with harder braking: it needs Swift Sail's sites.
    if (option_on(g_brisk_sail) && swift != 0u)
        g_flags[swift] = 1u;
    const u32 written = writes ? writes(write_guest, cpu) : 0u;
    fprintf(stderr, "[options] %s (%u values written)\n", list[0] ? list : "none", written);
    bluewake_hud_reload();
}

bool bluewake_game_options_invert_camera_x(void) { return option_on(g_invert_camera_x); }

const char* bluewake_game_options_describe(u32 position, const char** title, bool* default_on, bool* on) {
    // The options with a switch, in table order (an always option has none).
    u32 index = 0u, defaults = 0u;
    const char* text = NULL;
    const char* name = NULL;
    // The HUD's option is left out too (its settings are the HUD rows).
    for (u32 i = 0u, shown = 0u; g_option != NULL; ++i) {
        name = g_option(i, &index, &defaults, &text);
        if (name == NULL || (defaults != 2u && strcmp(name, "hud") != 0 && shown++ == position))
            break;
    }
    if (name == NULL)
        return NULL;
    if (title)
        *title = text;
    if (default_on)
        *default_on = defaults != 0u;
    if (on)
        *on = option_on(index);
    return name;
}

// Instant text: what Better Wind Waker does to the message data on the disc,
// done to the copy the game has loaded. Every message draws its whole box at
// once (initial draw type 1), and its timed waits (1A 07 00 00 07 nn nn) and
// timed waits before a prompt (1A 07 00 00 03 nn nn) wait no time.
static u32 g_bmg;
static u64 g_retrace;

typedef struct BmgGuestWrite {
    CPUState* cpu;
    u32 base;
} BmgGuestWrite;

static void write_bmg_byte(void* user, size_t offset, uint8_t value) {
    BmgGuestWrite* write = user;
    mem_write8(write->cpu, write->base + (u32)offset, value);
}

static bool patch_bmg(CPUState* cpu, u32 bmg, u32* messages_out, u32* waits_out) {
    const u32 offset = bmg - 0x80000000u;
    if (cpu == NULL || cpu->ram == NULL || offset >= cpu->ram_size)
        return false;
    BmgGuestWrite write = {cpu, bmg};
    return bluewake_bmg_patch(cpu->ram + offset, cpu->ram_size - offset,
                             write_bmg_byte, &write, messages_out, waits_out);
}

// A save state was loaded: its message data may not be patched (saved with
// instant text off) though it sits where this run's was, so it is looked for
// again (patching is the same however often it is done). A Swift Sail wind
// call this run was in the middle of is not the state's.
void bluewake_game_options_state_loaded(bool reapply) {
    if (reapply) {
        g_bmg = 0u;
        g_retrace = 59u;  // looked for at the next retrace
    }
    g_sail_wind_returning = false;
}

void bluewake_game_options_retrace(CPUState* cpu) {
    if (!option_on(g_instant_text) || cpu->ram == NULL || (++g_retrace % 60u) != 0u)
        return;
    if (g_bmg != 0u && mem_read32(cpu, g_bmg) == 0x4D455347u && mem_read32(cpu, g_bmg + 4u) == 0x626D6731u)
        return;
    // Not found yet, or the copy moved: find the loaded message data
    // ("MESGbmg1") and patch every copy.
    g_bmg = 0u;
    static u32 scans;
    if (++scans == 1u || scans % 60u == 0u)
        fprintf(stderr, "[options] instant text: looking for the messages (scan %u, %u bytes)\n", scans,
                cpu->ram_size);
    const u8* ram = cpu->ram;
    for (u32 offset = 0; offset + 8u <= cpu->ram_size;) {
        const u8* hit = memmem(ram + offset, cpu->ram_size - offset, "MESGbmg1", 8);
        if (hit == NULL)
            break;
        const u32 address = 0x80000000u + (u32)(hit - ram);
        u32 messages = 0u, waits = 0u;
        if (patch_bmg(cpu, address, &messages, &waits)) {
            fprintf(stderr, "[options] instant text: %u messages at 0x%08X, %u timed waits removed\n",
                    messages, address, waits);
            g_bmg = address;
        }
        offset = (u32)(hit - ram) + 8u;
    }
}
