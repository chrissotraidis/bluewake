#include "mouse_camera.h"
#include "controller_ports.h"
#include "game_options.h"
#include "gyro_aim.h"
#include "input_remap.h"
#include "jump_button.h"
#include "settings_menu.h"
#include "save_state.h"
#include "stage_select_key.h"
#include "early_events_peek.h"
#include "mouse_motion.h"
#include "stick_zoom.h"

#include "gxruntime/aurora_backend.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

// The game's camera (GZLE01): dComIfGp_getCamera(0), the camera_process_class
// in g_dComIfG_gameInfo.play.mCameraInfo[0]. Its view (view_class) is at +0,
// with the eye, center and up the frame is drawn from (mLookat) at +0xD8, and
// its dCamera_c at +0x244. The camera's type routine (the follow camera,
// usually) eases dCamera_c::mViewCache every frame and bumpCheck makes the
// final eye from it (walls), which camera_execute copies to the view; then
// camera_draw makes the view matrix from mLookat.
enum {
    kCameraPointer = 0x803CA718u,
    kCameraDraw = BLUEWAKE_MOUSE_CAMERA_DRAW,
    kCameraBump = BLUEWAKE_MOUSE_CAMERA_BUMP,
    kLookatEye = 0xD8u,
    kLookatCenter = 0xE4u,
    kCameraAngleY = 0x232u, // camera_class::mAngle.y (fopCamM_GetAngleY)
    kCameraBody = 0x244u,
    kFinalRadius = 0x08u, // dCamera_c::mDirection (cSGlobe: radius, V, U)
    kFinalPitch = 0x0Cu,
    kFinalYaw = 0x0Eu,
    kFinalEye = 0x1Cu,    // dCamera_c::mEye
    kFinalFovy = 0x38u,   // dCamera_c::mFovy
    kViewRadius = 0x3Cu,  // dCamera_c::mViewCache.mDirection
    kViewPitch = 0x40u,
    kViewYaw = 0x42u,
    kViewCenter = 0x44u,  // mViewCache.mCenter
    kViewEye = 0x50u,     // mViewCache.mEye
    kReady = 0x100u,      // m100, m101, m102: the mode's entry is done
    kMode = 0x13Cu,       // dCamera_c::mCurMode
    kManualOff = 0x144u,  // dCamera_c::m144 (1 normal, 0 manual C-stick camera mode 12)
    kWaterHeight = 0x310u,  // mBG.m5C.m58 and m354: the heights the subject
    kGroundHeight = 0x354u, // camera keeps its eye 5 units above
    kFollowMinRadius = 0x398u, // mWork.follow.m398 / m39C: the follow
    kFollowMaxRadius = 0x39Cu, // camera's distance limits this frame
    kSubjectTag = 0x378u,   // mWork.subject.m378 == 'SUBJ' once subjectCamera ran
    kSubjectFree = 0x37Cu,  // m37C: the aim is the player's (not steered at a target)
    kSubjectPitch = 0x388u, // m388: pitch / p19, -1..1 (positive looks down)
    kSubjectZoom = 0x38Cu,  // m38C: telescope / Picto Box zoom, 0..1 (1x..9x)
    kSubjectStep = 0x3C4u,  // m3C4: the C-stick's push down in first person, 0, 1 (a little), 2 (out)
    kCameraStyle = 0x750u,  // mCamParam.mpStyle -> dCamParam_c::styles[mCurStyle]
    kEventMode = 0x803C9EA2u, // g_dComIfG_gameInfo.play.mEvtCtrl's mode
    kPlayerPointer = 0x803CA74Cu,
    kPlayerStatus0 = 0x803CA8D0u, // g_dComIfG_gameInfo.play.mPlayerStatus[0][0]
    kPlayerStatus1 = 0x803CA8D4u, // mPlayerStatus[0][1]
    kPlayerExecute = BLUEWAKE_MOUSE_PLAYER_EXECUTE, // r3: the player
    kPlayerAngleY = 0x206u, // fopAc_ac_c::current.angle.y
    kPlayerShapeY = 0x20Eu, // fopAc_ac_c::shape_angle.y
    kPlayerBodyX = 0x2B4u,  // daPy_py_c::mBodyAngle.x (the aim's pitch)
    kPlayerDemoMode = 0x314u,
    // daPy_lk_c::execute (USA) starts by putting back the shape_angle and
    // current.angle it kept at the end of the last update (l_debug_shape_angle,
    // l_debug_current_angle), so a turn made between updates has to go into
    // those too.
    kKeptAngleY = 0x803F6F12u, // l_debug_current_angle.y
    kKeptShapeY = 0x803F6F1Au, // l_debug_shape_angle.y
};

// dCamera__Style (dCamParam_c::styles, 0x84 bytes each): name, engine,
// 30 parameters, flags.
enum {
    kStyleEngine = 0x04u,
    kStyleParams = 0x08u,
    kStyleFlags = 0x80u,
    kEngineFollow = 1,
    kEngineSubject = 4, // subjectCamera: first person and every item's aim
    kEngineFollow2 = 18,
    kStyleZoom = 0x0010u, // dCamPrmFlg_UNK010: the view zooms (telescope, Picto Box)
};

enum {
    kSubjectTagValue = 0x5355424Au,   // 'SUBJ'
    kStatusHookshotOut = 0x00040000u, // daPyStts0_UNK40000_e: the aim is frozen
    kStatusCrawl = 0x08000000u,       // daPyStts0_CRAWL_e: no pitch
    kStatus1Conduct = 0x00000001u,    // daPyStts1_WIND_WAKER_CONDUCT_e: the baton is out
};

// Degrees a point of pointer travel turns the camera, at sensitivity 1, and
// how far the camera may tilt: from a little below Link, looking up, to high
// above, looking down (the game sits at about 6 degrees above).
static const double kDegreesPerPoint = 0.18;
static const double kPitchMin = -35.0, kPitchMax = 75.0;
static const double kAngleUnits = 65536.0 / 360.0;
// A notch of the wheel in third person scales the follow camera's distance
// by this much, within these limits; in the telescope and the Picto Box a
// notch is one step of their 1x-9x zoom.
static const double kZoomStep = 1.12, kZoomMin = 0.5, kZoomMax = 2.0;
static const double kScopeZoomPerNotch = 0.125;

static bool g_enabled;
static bool g_blocked;
static bool g_captured;
// The mouse buttons held while the mouse is the camera (bit n-1 for SDL
// button n), and what each presses (BLUEWAKE_MOUSE_BUTTONS; left is A).
static unsigned g_buttons_down;
// Pressed since the pad was last read: a click shorter than a frame (a
// trackpad tap) still reaches the game, as Aurora latches keys.
static unsigned g_buttons_latched;
static BwMouseMap g_mouse_map = {{1, 0, 0, 0, 0}};
static SDL_WindowID g_window;
static double g_sum_x, g_sum_y;
static double g_wheel; // notches, positive away from the player (zoom in)
static double g_sensitivity = 1.0;
static double g_invert_y = 1.0;
// The follow camera steers the view itself every frame (it eases the tilt back
// to its own and the yaw toward behind Link), and walls and its smoothing move
// the final eye after that. So from the mouse's first move the mouse owns the
// view's angles until it is let go or the game takes the camera (a cutscene, a
// door, Z-targeting, first person): each frame is drawn at exactly the angles
// the mouse set, at the distance the game chose.
static bool g_held;
static double g_pitch, g_yaw;
// Third-person distance scale (the wheel), kept until the wheel changes it;
// g_zoom_live is the part of it the follow camera has now.
static double g_zoom = 1.0, g_zoom_live = 1.0;
// First person and aiming (aim_frame).
static bool g_aim_ran;        // the player's update ran in an aiming view since the last camera_draw
static unsigned g_aim_wait;   // frames the game has been steering the aim (a lock-on)
static double g_aim_yaw_rest; // fraction of an angle unit not turned yet
static bool g_trace;
static unsigned long long g_retrace;
// The pointer's newest motion at the camera's update (take_fresh_motion):
// BLUEWAKE_MOUSE_FRESH=0 turns it off; BLUEWAKE_MOUSE_LATENCY=1 logs when the
// camera takes the motion and how much came fresh.
static bool g_fresh = true;
static bool g_latency_log;
static void take_fresh_motion(void);

// BLUEWAKE_MOUSE_TEST=retrace:dx:dy:length[:wheel],...: pointer motion (and
// wheel notches) per retrace, for testing without a mouse.
typedef struct {
    unsigned long long start, length;
    double dx, dy, wheel;
} TestMove;
static TestMove g_test[16];
static unsigned g_test_count;
// BLUEWAKE_MOUSE_TEST_QUEUE=1: the test's motion goes through SDL's event queue
// as a mouse's would (for take_fresh_motion), instead of straight to the sums.
static bool g_test_queue;
// BLUEWAKE_MOUSE_TEST_ITEM=item[@retrace] (testing only): puts that item
// (dItemNo, e.g. 0x27 the bow) in its inventory slot and on X, with arrows,
// at the player's first update from that retrace (default 900), so the aiming
// views can be tried on a save that does not have it yet.
static int g_test_item = -1;
static unsigned long long g_test_item_retrace = 900;

// The right stick as the camera (on unless BLUEWAKE_STICK_CAMERA=0). The game's own
// C-stick camera (dCamera_c's manual camera) eases its turn in and out and
// only starts past a quarter of the stick's tilt, which feels floaty next to
// the mouse. In this mode, wherever the mouse would turn the camera (the
// follow camera, the player in control), the stick turns it the same way,
// setting the view's angles directly: a turn rate from its tilt, no easing,
// and the view held where it leaves it. The game then never sees the stick
// there. Its click is the C-stick's push up (first person), and in first
// person the C-stick's push down (back out). In first person and when aiming
// an item it aims, as the mouse does (aim_frame); in the telescope and the
// Picto Box, whose zoom the C-stick's up and down were, the left stick's up and
// down zoom instead (it no longer aims there), as do the D-pad's. Elsewhere
// (Z-targeting, the boat's special cameras, cutscenes) it is the game's C-stick.
// With no controller, or one left resting, nothing changes.
static bool g_stick_on;
// The right stick also aims in first person and with items (BLUEWAKE_STICK_AIM,
// on unless set to 0). Off, those views aim with the left stick and take the
// C-stick as the GameCube game does, and the right stick still turns the
// camera everywhere else (#402).
static bool g_stick_aim_on = true;
static double g_stick_speed = 360.0;     // degrees a second at full tilt, left and right
static double g_stick_aim_speed = 180.0; // the same when aiming (first person and items)
static bool g_stick_zoom_on;             // R3 + right-stick up/down changes the follow-camera distance
static double g_stick_zoom_speed = 1.275; // control scale; 1.0 is two distance units a second at full tilt
static double g_stick_zoom_axis;
static BwStickZoomGesture g_stick_zoom_gesture;
static double g_stick_invert_x = 1.0, g_stick_invert_y = 1.0;
// Tilt (0..1) inside which the stick does nothing, and from which it turns at
// full speed; up and down turn at this share of left and right's speed.
static const double kStickDeadZone = 0.12, kStickFull = 0.95, kStickPitchShare = 0.6;
// Past this tilt the stick is the camera's, not the game's C-stick.
static const double kStickInUse = 0.05;
// A game frame (camera_draw runs once each): the stick turns by game time, so
// a steady tilt turns the same amount every frame and the in-between frames
// show an even turn.
static const double kGameFrameSeconds = 1.0 / 29.97;
static bool g_stick_owns;       // the last camera_draw was the follow camera, the player in control
static bool g_stick_aims;       // ... or an aiming view: the stick aims, as the mouse does (aim_frame)
static bool g_stick_zooms;      // ... one that zooms (telescope, Picto Box): the left stick zooms
static bool g_stick_can_zoom;   // ... and the current engine is a normal follow camera
// The boat's camera (rideCamera, engine 8), the player in control: the same
// R3 + up/down gesture changes its distance (boat_zoom_frame), kept apart from
// the follow camera's. There a tap does nothing, as before; the rest of the
// time the right stick stays the game's C-stick.
static bool g_stick_boat_zoom;
static double g_boat_zoom = 1.0;
// Held on a controller's D-pad in the telescope or the Picto Box (whose zoom
// the C-stick's up and down were), or the left stick pushed all the way: this
// much of their 1x-9x zoom a second.
static const double kPadZoomPerSecond = 1.2;
static bool g_first_person;     // ... or first person (C-stick up's view, SS01)
static bool g_aiming;     // first person or an item's aim, the player in control
static bool g_aim_invert_y; // BLUEWAKE_AIM_INVERT_Y: the left stick's up and down the other way there (#154)
// Gyro aiming (gyro_aim.h, #188): BLUEWAKE_GYRO_AIM=1 turns it on (off by
// default), BLUEWAKE_GYRO_AIM_SPEED scales it (1: the view turns as far as the
// controller). It only adds up while aiming, from one controller at a time.
static bool g_gyro_on;
static double g_gyro_speed = 1.0;
static double g_gyro_yaw, g_gyro_pitch; // degrees since the last aim frame
static SDL_JoystickID g_gyro_pad;       // the controller whose gyro is read (0: none yet)
static Uint64 g_gyro_last;              // its last report's sensor time, nanoseconds
static bool g_conducting; // the Wind Waker is out: its C-stick picks the notes (#156)
static bool g_stick_click_down; // the stick's click, as last read
static bool g_stick_controller_active; // controller right stick is driving C-stick (not keyboard T/F/G/H)
static unsigned long long g_enter_from; // a released R3 tap holds C-stick up until first person takes it
static unsigned long long g_exit_from; // retrace a click in first person started its push down
static int g_subject_step;             // first person's push-down step (subjectCamera's m3C4), or -1

// BLUEWAKE_STICK_TEST=retrace:x:y:length[:click[:zoom[:left_y]]],... (testing
// only): the right stick's tilt (SDL's axes, -1..1, y down), its click, the
// D-pad's zoom (1 up, -1 down) and the left stick's up and down from that
// retrace for `length`.
typedef struct {
    unsigned long long start, length;
    double x, y;
    int click, zoom;
    double left_y;
} TestStick;
static TestStick g_stick_test[16];
static unsigned g_stick_test_count;

static void set_captured(bool captured) {
    SDL_Window* window = g_window != 0 ? SDL_GetWindowFromID(g_window) : NULL;
    if (window == NULL || captured == g_captured)
        return;
    if (!SDL_SetWindowRelativeMouseMode(window, captured))
        return;
    g_captured = captured;
    g_buttons_down = 0;
    g_buttons_latched = 0;
    g_sum_x = g_sum_y = 0.0;
    g_wheel = 0.0;
    g_held = false;
    fprintf(stderr, "[mouse] camera %s\n",
            captured ? "on (the buttons press what Controls says, the wheel zooms, Esc gives the mouse back)"
                     : "off (click to turn it on)");
}

// Gyro aiming: the gyroscope reports only once asked for, on each controller
// that has one (SDL reads it on a DualSense, DualShock 4, Switch Pro and the
// Steam Deck).
static void gyro_enable(SDL_Gamepad* pad) {
    if (pad != NULL && SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO))
        SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, g_gyro_on);
}

static void gyro_enable_all(void) {
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    for (int i = 0; ids != NULL && i < count; i++)
        gyro_enable(SDL_GetGamepadFromID(ids[i]));
    SDL_free(ids);
}

// A gyro report: the turn since the last one, from one controller, added up
// while aiming (and dropped otherwise, so it never builds up for later).
static void gyro_report(const SDL_GamepadSensorEvent* report) {
    if (!g_gyro_on || g_blocked)
        return;
    if (g_gyro_pad == 0) {
        g_gyro_pad = report->which;
        g_gyro_last = 0;
    }
    if (report->which != g_gyro_pad)
        return;
    const Uint64 now = report->sensor_timestamp;
    const double seconds = g_gyro_last != 0 && now > g_gyro_last ? (double)(now - g_gyro_last) / 1e9 : 0.0;
    g_gyro_last = now;
    if (!g_aiming || seconds <= 0.0 || seconds > 0.1) {
        g_gyro_yaw = g_gyro_pitch = 0.0;
        return;
    }
    bw_gyro_turn(report->data[0], report->data[1], seconds, g_gyro_speed, &g_gyro_yaw, &g_gyro_pitch);
}

#if defined(__APPLE__) && TARGET_OS_IPHONE
// iPhone and iPad: the controllers' gyro alone (their touches are mouse events).
static void observe_gyro(const void* sdl_event, void* user) {
    (void)user;
    const SDL_Event* event = (const SDL_Event*)sdl_event;
    if (event->type == SDL_EVENT_GAMEPAD_ADDED)
        gyro_enable(SDL_GetGamepadFromID(event->gdevice.which));
    else if (event->type == SDL_EVENT_GAMEPAD_REMOVED && event->gdevice.which == g_gyro_pad)
        g_gyro_pad = 0;
    else if (event->type == SDL_EVENT_GAMEPAD_SENSOR_UPDATE && event->gsensor.sensor == SDL_SENSOR_GYRO)
        gyro_report(&event->gsensor);
}
#endif

// Mouse buttons and the wheel, as the game sees them (observe at the present, or
// bluewake_mouse_camera_take_early_events at the latch).
static void apply_mouse_event(const SDL_Event* event) {
    switch (event->type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (g_captured) {
            if (event->button.button >= 1 && event->button.button <= BW_MOUSE_BUTTONS) {
                g_buttons_down |= 1u << (event->button.button - 1);
                g_buttons_latched |= 1u << (event->button.button - 1);
            }
        } else if (event->button.button == SDL_BUTTON_LEFT) {
            // The click that hands over the mouse is not a press.
            g_window = event->button.windowID;
            set_captured(true);
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event->button.button >= 1 && event->button.button <= BW_MOUSE_BUTTONS)
            g_buttons_down &= ~(1u << (event->button.button - 1));
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        // Away from the player zooms in, whichever way the system scrolls
        // pages (FLIPPED is macOS's natural scrolling).
        if (g_captured)
            g_wheel += event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event->wheel.y : event->wheel.y;
        break;
    default:
        break;
    }
}

// Step 2b of the input delay plan (early_events.h): with BLUEWAKE_INPUT_REFRESH
// the latch applies these classes as soon as SDL has them.
static BwEarlyClass g_early_mouse, g_early_gyro;

static void observe(const void* sdl_event, void* user) {
    (void)user;
    const SDL_Event* event = (const SDL_Event*)sdl_event;
    // Each event of an early class is checked once, here, whatever happens to
    // it below: applied at a latch already (early_events.h)?
    const bool mouse_class = event->type >= SDL_EVENT_MOUSE_BUTTON_DOWN && event->type <= SDL_EVENT_MOUSE_WHEEL;
    const bool gyro_event =
        event->type == SDL_EVENT_GAMEPAD_SENSOR_UPDATE && event->gsensor.sensor == SDL_SENSOR_GYRO;
    const bool applied_early =
        (mouse_class && bw_early_seen(&g_early_mouse, event->common.timestamp)) ||
        (gyro_event && bw_early_seen(&g_early_gyro, event->common.timestamp));
    // Before anything can consume it: a controller arriving, leaving or newly
    // recognized may leave player 1 free (controller_ports.h).
    if (event->type == SDL_EVENT_GAMEPAD_ADDED || event->type == SDL_EVENT_GAMEPAD_REMOVED ||
        event->type == SDL_EVENT_GAMEPAD_REMAPPED) {
        if (event->type != SDL_EVENT_GAMEPAD_REMOVED)
            bw_log_gamepad_mapping(event->gdevice.which);
        if (event->type == SDL_EVENT_GAMEPAD_ADDED)
            gyro_enable(SDL_GetGamepadFromID(event->gdevice.which));
        if (event->type == SDL_EVENT_GAMEPAD_REMOVED && event->gdevice.which == g_gyro_pad)
            g_gyro_pad = 0;
        bw_claim_player_one();
        bw_game_dead_zone(0);
    }
    if (event->type == SDL_EVENT_GAMEPAD_SENSOR_UPDATE) {
        if (gyro_event && !applied_early)
            gyro_report(&event->gsensor);
        return;
    }
    if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        bw_player_one_button(event->gbutton.which);
        bw_game_dead_zone(0);
    }
    // The options menu first: it opens and closes on its keys, and while it
    // is open it has the keyboard, mouse and controller to itself.
    if (bluewake_settings_menu_event(sdl_event))
        return;
    if (g_blocked)
        return;
    bluewake_jump_button_event(sdl_event);
    // Save states, the same keys on every build: F5 saves, F8 loads the last one (main.c).
    if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat &&
        (event->key.scancode == SDL_SCANCODE_F5 || event->key.scancode == SDL_SCANCODE_F8))
        bluewake_save_state_hotkey(event->key.scancode == SDL_SCANCODE_F8);
    // The stage select (BLUEWAKE_STAGE_SELECT=1): F7 opens it from play and goes back.
    if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat && event->key.scancode == SDL_SCANCODE_F7)
        bluewake_stage_select_hotkey();
    if (!g_enabled)
        return;
    switch (event->type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
        // Already applied at a latch: once is enough.
        if (!applied_early)
            apply_mouse_event(event);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if (g_captured) {
            g_sum_x += event->motion.xrel;
            g_sum_y += event->motion.yrel;
        }
        break;
    case SDL_EVENT_KEY_DOWN:
        if (event->key.scancode == SDL_SCANCODE_ESCAPE)
            set_captured(false);
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_MINIMIZED:
        set_captured(false);
        break;
    default:
        break;
    }
}

// gamecontrollerdb.txt beside the saves (the community SDL_GameControllerDB
// file, or a line from a mapping tool): controllers SDL doesn't recognise, such
// as a generic Bluetooth pad, become usable (#61). SDL is already running here, so
// such a controller arrives without a player slot; bw_claim_player_one gives it one.
static void load_gamepad_mappings(void) {
    char path[4096];
    const char* card = getenv("BLUEWAKE_CARD_PATH");
    if (card != NULL && card[0] != '\0') {
        snprintf(path, sizeof path, "%s", card);
        char* slash = strrchr(path, '/');
        char* backslash = strrchr(path, '\\');
        if (backslash != NULL && (slash == NULL || backslash > slash))
            slash = backslash;
        if (slash == NULL)
            return;
        slash[1] = '\0';
        if (strlen(path) + sizeof "gamecontrollerdb.txt" > sizeof path)
            return;
        strcat(path, "gamecontrollerdb.txt");
    } else {
        const char* home = getenv("HOME");
        if (home == NULL || home[0] == '\0' ||
            snprintf(path, sizeof path, "%s/Library/Application Support/BlueWake/gamecontrollerdb.txt", home) >=
                (int)sizeof path)
            return;
    }
    if (!SDL_GetPathInfo(path, NULL))
        return;
    const int added = SDL_AddGamepadMappingsFromFile(path);
    if (added < 0)
        fprintf(stderr, "[pad] %s: %s\n", path, SDL_GetError());
    else
        fprintf(stderr, "[pad] %d controller mappings from %s\n", added, path);
}

void bluewake_mouse_camera_install(void) {
#if defined(__APPLE__) && TARGET_OS_IPHONE
    // An iPad's touches arrive as mouse events too; its controls are on screen.
    // Only a controller's gyro is read (gyro aiming).
    dol_aurora_set_event_observer(observe_gyro, NULL);
    return;
#else
    // Installed even with the mouse camera off: the options menu and the
    // jump key read the same events.
    const char* on = getenv("BLUEWAKE_MOUSE_CAMERA");
    g_enabled = on == NULL || on[0] != '0';
    bluewake_mouse_camera_buttons(getenv("BLUEWAKE_MOUSE_BUTTONS"));
    const char* fresh = getenv("BLUEWAKE_MOUSE_FRESH");
    g_fresh = fresh == NULL || fresh[0] != '0';
    const char* latency = getenv("BLUEWAKE_MOUSE_LATENCY");
    g_latency_log = latency != NULL && latency[0] == '1';
    // BLUEWAKE_CAMERA_DISTANCE: the follow camera's distance scale to start
    // from, as if the wheel had set it (21:9 starts a little further back).
    const char* distance = getenv("BLUEWAKE_CAMERA_DISTANCE");
    if (distance != NULL && atof(distance) > 0.0) {
        const double d = atof(distance);
        g_zoom = d < kZoomMin ? kZoomMin : d > kZoomMax ? kZoomMax : d;
        fprintf(stderr, "[mouse] camera distance x%.2f\n", g_zoom);
    }
    load_gamepad_mappings();
    dol_aurora_set_event_observer(observe, NULL);
    bw_handoff_connected_controllers();
    if (g_enabled)
        fprintf(stderr, "[mouse] click the game to turn the camera with the mouse\n");
#endif
}

bool bluewake_mouse_camera_captured(void) { return g_captured; }

void bluewake_mouse_camera_buttons(const char* map) {
    bw_mouse_map_parse(map, &g_mouse_map);
    g_buttons_down = 0;
    g_buttons_latched = 0;
}

void bluewake_mouse_camera_configure(bool enabled, double sensitivity, bool invert_y) {
    g_enabled = enabled;
    if (sensitivity > 0.0)
        g_sensitivity = sensitivity;
    g_invert_y = invert_y ? -1.0 : 1.0;
    if (!enabled)
        set_captured(false);
}

static bool g_pad_hold;

void bluewake_pad_hold_until_released(void) { g_pad_hold = true; }

// While held: at rest until nothing is pressed and the sticks are near the
// middle, then the controller is the game's again.
static bool pad_held(DolPadState* pad) {
    if (!g_pad_hold)
        return false;
    const int near = 24;
    const bool idle = (pad->button & 0x1F7Fu) == 0u && pad->stick_x > -near && pad->stick_x < near &&
                      pad->stick_y > -near && pad->stick_y < near && pad->substick_x > -near &&
                      pad->substick_x < near && pad->substick_y > -near && pad->substick_y < near &&
                      pad->trigger_left < 40 && pad->trigger_right < 40;
    if (idle) {
        g_pad_hold = false;
        return false;
    }
    pad->button &= ~0x1F7Fu;
    pad->stick_x = pad->stick_y = pad->substick_x = pad->substick_y = 0;
    pad->trigger_left = pad->trigger_right = 0;
    pad->analog_a = pad->analog_b = 0;
    return true;
}

#if !(defined(__APPLE__) && TARGET_OS_IPHONE)
static void apply_mouse_early(const SDL_Event* event, void* user) {
    (void)user;
    apply_mouse_event(event);
}

static bool is_gyro(const SDL_Event* event) { return event->gsensor.sensor == SDL_SENSOR_GYRO; }

static void apply_gyro_early(const SDL_Event* event, void* user) {
    (void)user;
    gyro_report(&event->gsensor);
}
#endif

void bluewake_mouse_camera_take_early_events(void) {
#if !(defined(__APPLE__) && TARGET_OS_IPHONE)
    // Peeked, not taken: the menus and Aurora still get every event at the
    // present, where observe() skips what was applied here
    // (early_events_peek.h). Only when the camera has the mouse; otherwise a
    // click is the one that hands it over, which stays the present's.
    if (g_enabled && g_captured && !g_blocked)
        (void)bw_early_peek_apply(&g_early_mouse, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_WHEEL, NULL,
                                  apply_mouse_early, NULL);
    if (g_gyro_on && !g_blocked)
        (void)bw_early_peek_apply(&g_early_gyro, SDL_EVENT_GAMEPAD_SENSOR_UPDATE, SDL_EVENT_GAMEPAD_SENSOR_UPDATE,
                                  is_gyro, apply_gyro_early, NULL);
#endif
}

void bluewake_mouse_camera_early_counts(unsigned* applied, unsigned* skipped) {
    *applied = g_early_mouse.applied + g_early_gyro.applied;
    *skipped = g_early_mouse.skipped + g_early_gyro.skipped;
}

void bluewake_mouse_camera_block(bool blocked) {
    g_blocked = blocked;
    if (blocked)
        set_captured(false);
}

bool bluewake_mouse_camera_scripted(void) { return g_stick_test_count > 0u; }

void bluewake_mouse_camera_release(void) {
    if (g_captured)
        set_captured(false);
}

static bool env_is(const char* name, char value) {
    const char* text = getenv(name);
    return text != NULL && text[0] == value;
}

// Sail on Z (BLUEWAKE_SAIL_ON_Z=1, off by default): see sail_on_z_frame.
static bool g_sail_on_z;
static bool g_sail_z_wrote; // this run has put the sail on Z at least once
static bool g_on_boat;      // the last camera_draw was the boat's camera, the player in control

static void read_stick_settings(void) {
    g_sail_on_z = env_is("BLUEWAKE_SAIL_ON_Z", '1');
    g_aim_invert_y = env_is("BLUEWAKE_AIM_INVERT_Y", '1');
    g_stick_zoom_on = env_is("BLUEWAKE_STICK_ZOOM", '1');
#if defined(__APPLE__) && TARGET_OS_IPHONE
    // Not tried with the touch controls yet: off unless asked for.
    g_stick_on = env_is("BLUEWAKE_STICK_CAMERA", '1');
#else
    g_stick_on = !env_is("BLUEWAKE_STICK_CAMERA", '0');
#endif
    g_stick_aim_on = !env_is("BLUEWAKE_STICK_AIM", '0');
    const char* speed = getenv("BLUEWAKE_STICK_CAMERA_SPEED");
    g_stick_speed = speed != NULL && atof(speed) > 0.0 ? atof(speed) : 360.0;
    const char* aim = getenv("BLUEWAKE_STICK_AIM_SPEED");
    g_stick_aim_speed = aim != NULL && atof(aim) > 0.0 ? atof(aim) : 180.0;
    const char* zoom = getenv("BLUEWAKE_STICK_ZOOM_SPEED");
    g_stick_zoom_speed = zoom != NULL && atof(zoom) > 0.0 ? atof(zoom) : 1.275;
    g_stick_invert_x = env_is("BLUEWAKE_STICK_CAMERA_INVERT_X", '1') ? -1.0 : 1.0;
    g_stick_invert_y = env_is("BLUEWAKE_STICK_CAMERA_INVERT_Y", '1') ? -1.0 : 1.0;
    g_gyro_on = env_is("BLUEWAKE_GYRO_AIM", '1');
    const char* gyro = getenv("BLUEWAKE_GYRO_AIM_SPEED");
    g_gyro_speed = gyro != NULL && atof(gyro) > 0.0 ? atof(gyro) : 1.0;
    g_gyro_yaw = g_gyro_pitch = 0.0;
    g_gyro_pad = 0;
    g_gyro_last = 0;
    if (!g_stick_zoom_on) {
        g_stick_zoom_axis = 0.0;
        g_stick_zoom_gesture = (BwStickZoomGesture){0};
        g_enter_from = 0;
    }
    if (!g_stick_on) {
        g_stick_owns = g_stick_aims = g_stick_zooms = g_stick_can_zoom = g_first_person = g_conducting = false;
        g_stick_boat_zoom = false;
        g_stick_controller_active = false;
        g_stick_zoom_axis = 0.0;
        g_stick_zoom_gesture = (BwStickZoomGesture){0};
        g_enter_from = g_exit_from = 0;
    }
}

void bluewake_mouse_camera_reload(void) {
#if !(defined(__APPLE__) && TARGET_OS_IPHONE)
    const char* on = getenv("BLUEWAKE_MOUSE_CAMERA");
    g_enabled = on == NULL || on[0] != '0';
    if (!g_enabled)
        bluewake_mouse_camera_release();
#endif
    const char* sensitivity = getenv("BLUEWAKE_MOUSE_SENSITIVITY");
    g_sensitivity = sensitivity != NULL && atof(sensitivity) > 0.0 ? atof(sensitivity) : 1.0;
    const char* invert = getenv("BLUEWAKE_MOUSE_INVERT_Y");
    g_invert_y = invert != NULL && invert[0] == '1' ? -1.0 : 1.0;
    bluewake_mouse_camera_buttons(getenv("BLUEWAKE_MOUSE_BUTTONS"));
    read_stick_settings();
    gyro_enable_all();
}

void bluewake_mouse_camera_attach(CPUState* cpu) {
    (void)cpu;
    const char* sensitivity = getenv("BLUEWAKE_MOUSE_SENSITIVITY");
    if (sensitivity != NULL && atof(sensitivity) > 0.0)
        g_sensitivity = atof(sensitivity);
    const char* invert = getenv("BLUEWAKE_MOUSE_INVERT_Y");
    if (invert != NULL && invert[0] == '1')
        g_invert_y = -1.0;
    read_stick_settings();
    // Gyro aiming saved on: the controllers already connected report from now
    // (their arrival may have come before the setting was read).
    gyro_enable_all();
    if (g_gyro_on)
        fprintf(stderr, "[gyro] gyro aiming on (speed %.2fx)\n", g_gyro_speed);
    if (g_stick_on)
        fprintf(stderr,
                "[stick] the right stick turns the camera directly (%.0f degrees a second) and aims (%.0f); its "
                "click is first person; the left stick zooms the telescope and the Picto Box%s\n",
                g_stick_speed, g_stick_aim_speed,
                g_stick_zoom_on ? "; hold its click and move it up/down for the follow-camera distance" : "");
    const char* stick_test = getenv("BLUEWAKE_STICK_TEST");
    for (const char* p = stick_test; p != NULL && *p != '\0' && g_stick_test_count < 16u;) {
        TestStick move = {0};
        int used = 0;
        if (sscanf(p, "%llu:%lf:%lf:%llu%n", &move.start, &move.x, &move.y, &move.length, &used) != 4)
            break;
        p += used;
        if (*p == ':' && sscanf(p, ":%d%n", &move.click, &used) == 1)
            p += used;
        if (*p == ':' && sscanf(p, ":%d%n", &move.zoom, &used) == 1)
            p += used;
        if (*p == ':' && sscanf(p, ":%lf%n", &move.left_y, &used) == 1)
            p += used;
        g_stick_test[g_stick_test_count++] = move;
        if (*p == ',')
            ++p;
    }
    const char* trace = getenv("BLUEWAKE_MOUSE_TRACE");
    g_trace = trace != NULL && trace[0] == '1';
    const char* test_queue = getenv("BLUEWAKE_MOUSE_TEST_QUEUE");
    g_test_queue = test_queue != NULL && test_queue[0] == '1';
    const char* test = getenv("BLUEWAKE_MOUSE_TEST");
    for (const char* p = test; p != NULL && *p != '\0' && g_test_count < 16u;) {
        TestMove move = {0};
        int used = 0;
        if (sscanf(p, "%llu:%lf:%lf:%llu%n", &move.start, &move.dx, &move.dy, &move.length, &used) != 4)
            break;
        p += used;
        if (*p == ':' && sscanf(p, ":%lf%n", &move.wheel, &used) == 1)
            p += used;
        g_test[g_test_count++] = move;
        if (*p == ',')
            ++p;
    }
    const char* item = getenv("BLUEWAKE_MOUSE_TEST_ITEM");
    if (item != NULL && item[0] != '\0') {
        char* end = NULL;
        g_test_item = (int)(strtol(item, &end, 0) & 0xFF);
        if (end != NULL && *end == '@')
            g_test_item_retrace = strtoull(end + 1, NULL, 0);
    }
}

// The right stick of whichever controller is tilted most (SDL's axes, -1..1,
// y down), whether any controller's right stick is clicked, and when asked
// for, the D-pad's zoom (1 up, -1 down, 0) and the left stick of whichever
// controller has it tilted most.
static void read_stick_left(double* x, double* y, bool* click, int* zoom, double* left_x, double* left_y) {
    *x = *y = 0.0;
    *click = false;
    if (zoom != NULL)
        *zoom = 0;
    if (left_x != NULL)
        *left_x = *left_y = 0.0;
    for (unsigned i = 0; i < g_stick_test_count; ++i) {
        const TestStick* move = &g_stick_test[i];
        if (g_retrace >= move->start && g_retrace < move->start + move->length) {
            *x = move->x;
            *y = move->y;
            *click = move->click != 0;
            if (zoom != NULL)
                *zoom = move->zoom;
            if (left_x != NULL)
                *left_y = move->left_y;
            return;
        }
    }
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    double most = 0.0;
    for (int i = 0; ids != NULL && i < count; ++i) {
        SDL_Gamepad* pad = SDL_GetGamepadFromID(ids[i]);
        if (pad == NULL)
            continue;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_STICK))
            *click = true;
        if (zoom != NULL && *zoom == 0)
            *zoom = SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP)     ? 1
                    : SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN) ? -1
                                                                               : 0;
        double px = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX) / 32767.0;
        double py = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY) / 32767.0;
        px = px < -1.0 ? -1.0 : px;
        py = py < -1.0 ? -1.0 : py;
        if (px * px + py * py > most) {
            most = px * px + py * py;
            *x = px;
            *y = py;
        }
        if (left_x != NULL) {
            double lx = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0;
            double ly = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0;
            lx = lx < -1.0 ? -1.0 : lx;
            ly = ly < -1.0 ? -1.0 : ly;
            if (lx * lx + ly * ly > *left_x * *left_x + *left_y * *left_y) {
                *left_x = lx;
                *left_y = ly;
            }
        }
    }
    SDL_free(ids);
}

static void read_stick(double* x, double* y, bool* click, int* zoom) {
    read_stick_left(x, y, click, zoom, NULL, NULL);
}

// The turn (degrees) a tilt makes over `seconds`: nothing inside the dead zone,
// then gentle near the middle for fine aim (30 percent linear, 70 quadratic)
// and full speed at the edge. Right turns the view right and up looks up, as
// the mouse does.
static void stick_turn(double x, double y, double seconds, double speed, double* yaw, double* pitch) {
    *yaw = *pitch = 0.0;
    const double tilt = sqrt(x * x + y * y);
    if (tilt <= kStickDeadZone)
        return;
    double n = (tilt - kStickDeadZone) / (kStickFull - kStickDeadZone);
    n = n > 1.0 ? 1.0 : n;
    const double degrees = speed * (0.3 * n + 0.7 * n * n) * seconds / tilt;
    *yaw = x * degrees * g_stick_invert_x;
    *pitch = y * degrees * kStickPitchShare * g_stick_invert_y;
}

void bluewake_mouse_camera_pad(DolPadState* pad) {
    if (pad_held(pad))
        return;
    // First person and items aim with the left stick the way a flight stick
    // does (up aims down). The GameCube game has no setting for it; this one
    // turns it the other way while aiming, and only then (#154).
    if (g_aim_invert_y && g_aiming)
        pad->stick_y = pad->stick_y == -128 ? 127 : (s8)-pad->stick_y;
    const unsigned held = g_buttons_down | g_buttons_latched;
    g_buttons_latched = 0;
    for (int i = 0; i < BW_MOUSE_BUTTONS; i++) {
        if ((held & (1u << i)) == 0u)
            continue;
        const unsigned short bit = bw_mouse_choice_pad(g_mouse_map.choice[i]);
        pad->button |= bit;
        // L and R are analog triggers too: all the way in, as a key press is.
        if (bit == 0x0040u)
            pad->trigger_left = 0xFF;
        else if (bit == 0x0020u)
            pad->trigger_right = 0xFF;
    }
    if (!g_stick_on)
        return;
    double x, y, left_x, left_y;
    bool click;
    read_stick_left(&x, &y, &click, NULL, &left_x, &left_y);
    g_stick_controller_active = bw_stick_track_controller_source(
        g_stick_controller_active, x, y, kStickDeadZone, kStickInUse, click, g_enter_from != 0 || g_exit_from != 0,
        pad->substick_x, pad->substick_y);
    const bool pressed = click && !g_stick_click_down;
    double zoom_axis = 0.0;
    const BwStickZoomAction zoom_action = bw_stick_zoom_update(
        &g_stick_zoom_gesture, g_stick_zoom_on && (g_stick_can_zoom || g_stick_boat_zoom), click, x, y,
        kStickDeadZone, &zoom_axis);
    g_stick_zoom_axis = zoom_action == BW_STICK_ZOOM_ACTIVE ? zoom_axis : 0.0;
    const bool first_person_tap = zoom_action == BW_STICK_ZOOM_TAP && !g_stick_boat_zoom;
    if (first_person_tap)
        fprintf(stderr, "[stick] first-person tap\n");
    const BwStickTapAction tap_action =
        bw_stick_tap_update(&g_enter_from, g_retrace, first_person_tap, g_first_person, 30u);
    if (zoom_action == BW_STICK_ZOOM_FINISHED)
        fprintf(stderr, g_stick_boat_zoom ? "[stick] boat camera distance x%.2f\n" : "[stick] camera distance x%.2f\n",
                g_stick_boat_zoom ? g_boat_zoom : g_zoom);
    // On the boat the right stick is the game's C-stick: while the click is
    // held to zoom, and until the stick is back at the centre after it, the
    // boat's camera must not also turn by it.
    const bool boat_zooming = g_stick_boat_zoom && (click ? g_stick_zoom_gesture.zooming : g_stick_zoom_gesture.block_camera);
    // Pushed mostly up or down it zooms (aim_frame), so it does not also aim.
    // Mostly left or right it is the game's: "keep this picture?" and the
    // gallery choose with it, and the zoom flag stays set there (#191).
    if (g_stick_zooms && sqrt(left_x * left_x + left_y * left_y) > kStickInUse && fabs(left_y) >= fabs(left_x))
        pad->stick_x = pad->stick_y = 0;
    g_stick_click_down = click;
    if (g_stick_owns || g_stick_aims) {
        // view_frame turns the view by the stick, and aim_frame aims by it:
        // the game's own C-stick (its eased camera, first person's push down
        // out, the telescope's zoom) must not also take it. The keyboard's
        // C-stick still goes through while the stick rests.
        if (sqrt(x * x + y * y) > kStickInUse)
            pad->substick_x = pad->substick_y = 0;
    } else if (boat_zooming) {
        if (sqrt(x * x + y * y) > kStickInUse)
            pad->substick_x = pad->substick_y = 0;
    } else if (sqrt(x * x + y * y) > kStickInUse && !bluewake_game_options_invert_camera_x() &&
               !g_conducting) {
        // The game's own camera has the view (swimming, the boat, a target):
        // its C-stick turns the camera the other way from this stick's, so left
        // and right flipped as Link went into the water (Wind-Waker-Recomp
        // #24). Turn it this stick's way. The keyboard's C-stick is unchanged.
        // Not while conducting: there the C-stick picks the baton's notes, not
        // the view, and flipping it mirrored every song (#156).
        pad->substick_x = pad->substick_x == -128 ? 127 : (s8)-pad->substick_x;
    }
    if (g_stick_owns && !g_stick_zoom_on && click) {
        pad->substick_x = 0; // the click is the push up: first person
        pad->substick_y = 127;
    }
    if (tap_action == BW_STICK_TAP_HOLD) {
        pad->substick_x = 0;
        pad->substick_y = 127;
    } else if (tap_action == BW_STICK_TAP_ACCEPTED || tap_action == BW_STICK_TAP_TIMED_OUT) {
        fprintf(stderr, "[stick] first-person tap %s\n",
                tap_action == BW_STICK_TAP_ACCEPTED ? "accepted" : "timed out");
    } else if (g_first_person && pressed && g_exit_from == 0) {
        g_exit_from = g_retrace;
    }
    if (g_exit_from != 0) {
        // Out of first person: subjectCamera wants the stick a little down
        // (its m3C4 goes to 1), then past three quarters (to 2, which asks the
        // player to leave). -30 and -127 come out at about -0.25 and -1 after
        // PADClamp. It lets go as soon as the game has taken each step: held
        // once first person has ended, the follow camera would take it for its
        // own push down and switch to the manual camera.
        const unsigned long long n = g_retrace - g_exit_from;
        if (g_first_person && g_subject_step < 2 && n < 30u) {
            pad->substick_x = 0;
            pad->substick_y = g_subject_step < 1 ? -30 : -127;
        } else {
            g_exit_from = 0;
        }
    }
}

static float read_f32(CPUState* cpu, u32 address) {
    const u32 bits = mem_read32(cpu, address);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static void write_f32(CPUState* cpu, u32 address, float value) {
    u32 bits;
    memcpy(&bits, &value, sizeof bits);
    mem_write32(cpu, address, bits);
}

static bool guest_pointer(u32 address) {
    return address >= 0x80000000u && address < 0x81800000u;
}

// The camera's current style (a dCamera__Style), or 0.
static u32 camera_style(CPUState* cpu, u32 camera) {
    const u32 style = mem_read32(cpu, camera + kCameraStyle);
    return guest_pointer(style) ? style : 0u;
}

static u32 style_engine(CPUState* cpu, u32 style) {
    return style != 0u ? mem_read32(cpu, style + kStyleEngine) : ~0u;
}

static float style_param(CPUState* cpu, u32 style, unsigned index) {
    return read_f32(cpu, style + kStyleParams + 4u * index);
}

static bool camera_ready(CPUState* cpu, u32 camera) {
    return mem_read8(cpu, camera + kReady) != 0u && mem_read8(cpu, camera + kReady + 1u) != 0u &&
           mem_read8(cpu, camera + kReady + 2u) != 0u;
}

// No event or cutscene has the camera, and the player is not in a demo.
static bool player_in_control(CPUState* cpu) {
    if (mem_read8(cpu, kEventMode) != 0u)
        return false;
    const u32 player = mem_read32(cpu, kPlayerPointer);
    return guest_pointer(player) && mem_read32(cpu, player + kPlayerDemoMode) == 0u;
}

// The player has the camera: the follow camera's mode, no event or cutscene.
static bool camera_free(CPUState* cpu, u32 camera) {
    return mem_read32(cpu, camera + kMode) == 0u && player_in_control(cpu);
}

// First person (C-stick up) or an item's aim. Every one of these views (modes
// 4, 10, 11 and 14: styles SS01, SX01/SX02, SY01, SN15) is the subject camera.
static bool aiming_view(CPUState* cpu, u32 camera) {
    return style_engine(cpu, camera_style(cpu, camera)) == (u32)kEngineSubject;
}

// center + radius along the globe's angles (cSGlobe::Xyz: R cos V sin U,
// R sin V, R cos V cos U), into `eye`.
static void place_eye(CPUState* cpu, u32 center, u32 eye, double radius, double pitch, double yaw) {
    const double v = pitch * M_PI / 180.0, u = yaw * M_PI / 180.0;
    write_f32(cpu, eye, (float)(read_f32(cpu, center) + radius * cos(v) * sin(u)));
    write_f32(cpu, eye + 4u, (float)(read_f32(cpu, center + 4u) + radius * sin(v)));
    write_f32(cpu, eye + 8u, (float)(read_f32(cpu, center + 8u) + radius * cos(v) * cos(u)));
}

static float distance(CPUState* cpu, u32 a, u32 b) {
    const float dx = read_f32(cpu, a) - read_f32(cpu, b), dy = read_f32(cpu, a + 4u) - read_f32(cpu, b + 4u),
                dz = read_f32(cpu, a + 8u) - read_f32(cpu, b + 8u);
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

static void add_angle(CPUState* cpu, u32 address, int delta) {
    mem_write16(cpu, address, (u16)(mem_read16(cpu, address) + (u16)delta));
}

// Turns the player (shape_angle.y, and current.angle.y with it, as the aim
// procs set them) by `delta` before its update. False, turning nothing, if
// the copies its update puts back are not what they should be.
static bool turn_player(CPUState* cpu, u32 player, int delta) {
    const u16 shape = mem_read16(cpu, player + kPlayerShapeY);
    if (mem_read16(cpu, kKeptShapeY) != shape ||
        mem_read16(cpu, kKeptAngleY) != mem_read16(cpu, player + kPlayerAngleY))
        return false;
    const u16 yaw = (u16)(shape + (u16)delta);
    mem_write16(cpu, player + kPlayerShapeY, yaw);
    mem_write16(cpu, player + kPlayerAngleY, yaw);
    mem_write16(cpu, kKeptShapeY, yaw);
    mem_write16(cpu, kKeptAngleY, yaw);
    return true;
}

// First person and item aiming, at the player's update (daPy_Execute's
// entry), before this frame's aim is read.
//
// In all of these views the aim is the player's own angles.
// dCamera_c::CalcSubjectAngle (0x80170490) turns shape_angle.y by the stick's
// X (a rate: yaw = shape_angle.y + p24 * m384) and moves mWork.subject.m388
// by the stick's Y (pitch = p19 * m388, m388 held to -1..1). The player's aim
// procs (procSubjectivity, procBowSubject, procHookshotSubject,
// procBoomerangSubject, procRopeSubject and the ship's) call it through
// setBodyAngleToCamera and take its angles as shape_angle.y and mBodyAngle.x
// (checkBodyAngleX keeps the pitch out of walls); the telescope and the Picto
// Box (procScope) instead follow the camera's angle, and subjectCamera calls
// it itself. The camera then eases its view toward those angles (p20 of the
// way a frame).
//
// So the mouse turns the angles CalcSubjectAngle starts from: shape_angle.y
// (with the camera's angle, which procScope copies into it) and m388. The game
// then aims and limits exactly as it does for the stick, which still works on
// top. The same turn goes into the camera's eased view, so the frame is drawn
// at the new aim with no easing lag; anything the game refuses (a wall, the
// stick's own turn) still eases.
static void aim_frame(CPUState* cpu, u32 player) {
    const u32 process = mem_read32(cpu, kCameraPointer);
    if (!guest_pointer(process))
        return;
    const u32 camera = process + kCameraBody;
    const u32 style = camera_style(cpu, camera);
    if (style_engine(cpu, style) != (u32)kEngineSubject)
        return;
    g_aim_ran = true;
    // Gyro aiming: the controller's turn since the last aim frame, taken now
    // whatever happens below, so a held aim never saves it up.
    const double gyro_yaw = g_gyro_yaw, gyro_pitch = g_gyro_pitch;
    g_gyro_yaw = g_gyro_pitch = 0.0;
    if (!player_in_control(cpu) || mem_read32(cpu, camera + kSubjectTag) != kSubjectTagValue) {
        g_sum_x = g_sum_y = g_wheel = 0.0;
        return;
    }
    take_fresh_motion();
    // The fast stick camera's right stick aims as the mouse does (at its own
    // speed, a game frame's worth each update), and the D-pad zooms.
    double stick_yaw = 0.0, stick_pitch = 0.0, pad_zoom = 0.0;
    if (g_stick_on && g_stick_aim_on) {
        double x, y, left_x, left_y;
        bool click;
        int zoom;
        read_stick_left(&x, &y, &click, &zoom, &left_x, &left_y);
        stick_turn(x, y, kGameFrameSeconds, g_stick_aim_speed, &stick_yaw, &stick_pitch);
        // The left stick's up zooms in, as far as it is pushed (past the
        // dead zone); the D-pad at full speed.
        double push = fabs(left_y) >= fabs(left_x) ? -left_y : 0.0; // sideways is the game's (#191)
        push = fabs(push) <= kStickDeadZone ? 0.0 : (push - copysign(kStickDeadZone, push)) / (1.0 - kStickDeadZone);
        if (zoom != 0)
            push = zoom;
        pad_zoom = (mem_read16(cpu, style + kStyleFlags) & kStyleZoom) != 0u
                       ? push * kPadZoomPerSecond * kGameFrameSeconds
                       : 0.0;
    }
    stick_yaw += gyro_yaw;
    stick_pitch += gyro_pitch;
    if (g_sum_x == 0.0 && g_sum_y == 0.0 && g_wheel == 0.0 && stick_yaw == 0.0 && stick_pitch == 0.0 &&
        pad_zoom == 0.0)
        return;
    const bool ready = camera_ready(cpu, camera);
    // The wheel (and the D-pad): the telescope's and the Picto Box's own zoom
    // (the C-stick's). It zooms while the game holds the aim too: Aryll's
    // telescope lesson locks the view on the postman and waits for a full zoom.
    if (ready && (g_wheel != 0.0 || pad_zoom != 0.0)) {
        const float level = read_f32(cpu, camera + kSubjectZoom);
        if ((mem_read16(cpu, style + kStyleFlags) & kStyleZoom) != 0u && level >= 0.0f && level <= 1.0f) {
            double next = level + g_wheel * kScopeZoomPerNotch + pad_zoom;
            next = next < 0.0 ? 0.0 : next > 1.0 ? 1.0 : next;
            write_f32(cpu, camera + kSubjectZoom, (float)next);
        }
        g_wheel = 0.0;
    }
    if (ready && mem_read8(cpu, camera + kSubjectFree) == 0u) {
        // The game aims (a lock-on), or this is the entry's last frame, when
        // the player takes the camera's angles: keep the motion a frame or
        // two, then let it go rather than jump when the lock ends.
        if (++g_aim_wait > 2u)
            g_sum_x = g_sum_y = g_wheel = 0.0;
        return;
    }
    g_aim_wait = 0;
    const u32 status = mem_read32(cpu, kPlayerStatus0);
    if ((status & kStatusHookshotOut) != 0u) {
        // The hookshot's chain is out: the game holds the aim still.
        g_sum_x = g_sum_y = g_wheel = 0.0;
        return;
    }

    // A zoomed view turns less for the same motion, so the picture moves as
    // far across the screen at 9x as at 1x.
    const bool zooms = (mem_read16(cpu, style + kStyleFlags) & kStyleZoom) != 0u;
    const float zoom_level = read_f32(cpu, camera + kSubjectZoom);
    const bool zoom_known = zoom_level >= 0.0f && zoom_level <= 1.0f;
    const double zoom_div = zooms && zoom_known ? 1.0 + 8.0 * zoom_level : 1.0;
    const double scale = kDegreesPerPoint * g_sensitivity / zoom_div;

    // Yaw: pointer right turns right (shape_angle.y goes down, as with the
    // stick). It turns during the view's entry too, which follows the
    // player's facing.
    const double turn = -(g_sum_x * scale + stick_yaw / zoom_div) * kAngleUnits + g_aim_yaw_rest;
    const int du = (int)lrint(turn);
    g_aim_yaw_rest = turn - du;
    g_sum_x = 0.0;
    if (du != 0 && turn_player(cpu, player, du)) {
        add_angle(cpu, process + kCameraAngleY, du);
        if (ready)
            add_angle(cpu, camera + kViewYaw, du);
    }
    if (!ready)
        return; // the entry sets its own tilt and zoom: those wait for it

    // Pitch: pointer forward looks up (m388 goes down; stick up looks down).
    const float range = style_param(cpu, style, 19); // p19: the tilt's limit, degrees
    const float before = read_f32(cpu, camera + kSubjectPitch);
    if (range > 1.0f && range < 180.0f && before >= -1.0f && before <= 1.0f && (status & kStatusCrawl) == 0u) {
        float after = (float)(before + (g_sum_y * scale * g_invert_y + stick_pitch / zoom_div) / range);
        after = after < -1.0f ? -1.0f : after > 1.0f ? 1.0f : after;
        // As CalcSubjectAngle does for the stick: with the eye down at the
        // ground or the water, the tilt may only come back toward level.
        const float eye_y = read_f32(cpu, camera + kFinalEye + 4u);
        const bool low = eye_y <= read_f32(cpu, camera + kGroundHeight) + 5.0f ||
                         eye_y <= read_f32(cpu, camera + kWaterHeight) + 5.0f;
        if (low && ((before >= 0.0f && after > before) || (before < 0.0f && after < before)))
            after = before;
        if (after != before) {
            write_f32(cpu, camera + kSubjectPitch, after);
            add_angle(cpu, camera + kViewPitch,
                      (int)(lrint(after * range * kAngleUnits) - lrint(before * range * kAngleUnits)));
        }
    }
    g_sum_y = 0.0;

    if (g_trace) {
        const u32 name = mem_read32(cpu, style);
        fprintf(stderr,
                "[mouse-aim] retrace=%llu mode=%u style=%c%c%c%c status=%08x yaw=%d (%+d) m388=%.3f->%.3f body=%d "
                "view V=%d U=%d zoom=%.3f fovy=%.2f\n",
                g_retrace, mem_read32(cpu, camera + kMode), (char)(name >> 24), (char)(name >> 16),
                (char)(name >> 8), (char)name, status, (s16)mem_read16(cpu, player + kPlayerShapeY), du, before,
                read_f32(cpu, camera + kSubjectPitch), (s16)mem_read16(cpu, player + kPlayerBodyX),
                (s16)mem_read16(cpu, camera + kViewPitch), (s16)mem_read16(cpu, camera + kViewYaw),
                read_f32(cpu, camera + kSubjectZoom), read_f32(cpu, camera + kFinalFovy));
    }
}

// The boat's camera styles (rideCamera, engine 8), GZLE01's dCamParam_c::styles
// in the DOL's data, with their distance (parameter 10) as the game has it. The
// boat's camera eases to its style's distance each frame, so the distance it
// is to go to is scaled, not the eased one, in the style itself: only the
// style in use, from the game's own value every frame, so nothing compounds,
// and put back to the game's value once the zoom is off. A style the zoom
// never scaled is never written: with the zoom unused, the game's data is left
// alone. A save state taken while zoomed keeps the scaled value until the zoom
// is used on that style again in a later run.
static const struct {
    u32 style;
    float distance;
} kBoatStyles[] = {
    {0x80355D00u, 800.f},  // BW07
    {0x80356018u, 900.f},  // BP07
    {0x80356228u, 800.f},  // BN07
    {0x803564BCu, 1000.f}, // BP08
    {0x80356540u, 1000.f}, // BN08
    {0x80358850u, 500.f},  // BE08
    {0x803588D4u, 750.f},  // BE07
};
enum { kEngineRide = 8 };
// Which boat styles this run has scaled and not yet put back.
static bool g_boat_style_wrote[sizeof kBoatStyles / sizeof kBoatStyles[0]];

static int boat_style_index(CPUState* cpu, u32 style) {
    if (style == 0u || style_engine(cpu, style) != (u32)kEngineRide)
        return -1;
    for (int i = 0; i < (int)(sizeof kBoatStyles / sizeof kBoatStyles[0]); ++i)
        if (kBoatStyles[i].style == style)
            return i;
    return -1;
}

// At camera_draw, every frame: scales the boat camera's style while the boat's
// camera is up, the player in control, and the gesture's zoom is on.
static void boat_zoom_frame(CPUState* cpu, u32 style, bool player) {
    const int current = player && g_stick_zoom_on ? boat_style_index(cpu, style) : -1;
    g_stick_boat_zoom = g_stick_on && current >= 0;
    if (g_stick_boat_zoom && g_stick_zoom_axis != 0.0)
        g_boat_zoom = bw_stick_zoom_advance(g_boat_zoom, g_stick_zoom_axis, g_stick_zoom_speed * 2.0, kGameFrameSeconds,
                                            kZoomMin, kZoomMax);
    for (int i = 0; i < (int)(sizeof kBoatStyles / sizeof kBoatStyles[0]); ++i) {
        const u32 address = kBoatStyles[i].style + kStyleParams + 4u * 10u;
        const bool scaled = i == current && g_stick_boat_zoom && g_boat_zoom != 1.0;
        if (!scaled && !g_boat_style_wrote[i])
            continue;
        const float want = kBoatStyles[i].distance * (float)(scaled ? g_boat_zoom : 1.0);
        if (read_f32(cpu, address) != want)
            write_f32(cpu, address, want);
        g_boat_style_wrote[i] = scaled;
    }
}

// The wheel in third person scales the follow camera's distance. That camera
// keeps its distance anywhere between two limits (mWork.follow.m398 / m39C,
// eased each frame toward the style's p11 / p10 by p14) and leaves it where
// Link's running puts it, so both are scaled: the limits every frame, and the
// eased distance itself (dCamera_c::mViewCache) when the scale changes, a
// third of the way a frame. The camera then does the rest as it would at its
// own distances, and bumpCheck still keeps it out of walls. Other cameras
// (Z-targeting, the boat, fixed cameras, cutscenes) keep the game's distances;
// when the follow camera comes back it starts at its own and the scale comes
// back in smoothly.
static void zoom_frame(CPUState* cpu, u32 camera, bool player_camera) {
    const u32 style = camera_style(cpu, camera);
    const u32 engine = style_engine(cpu, style);
    const bool follow_camera = player_camera && (engine == (u32)kEngineFollow || engine == (u32)kEngineFollow2);
    if (follow_camera && g_stick_zoom_on && g_stick_zoom_axis != 0.0) {
        g_zoom = bw_stick_zoom_advance(g_zoom, g_stick_zoom_axis, g_stick_zoom_speed * 2.0, kGameFrameSeconds,
                                       kZoomMin, kZoomMax);
    }
    if (g_wheel != 0.0) {
        g_zoom /= pow(kZoomStep, g_wheel);
        g_zoom = g_zoom < kZoomMin ? kZoomMin : g_zoom > kZoomMax ? kZoomMax : g_zoom;
        if (fabs(g_zoom - 1.0) < 0.02)
            g_zoom = 1.0;
        g_wheel = 0.0;
        fprintf(stderr, "[mouse] camera distance x%.2f\n", g_zoom);
    }
    if (!follow_camera || mem_read8(cpu, camera + kReady) == 0u) {
        g_zoom_live = 1.0; // the follow camera's entry starts from its own distances
        return;
    }
    const float far = style_param(cpu, style, 10), near = style_param(cpu, style, 11),
                ease = style_param(cpu, style, 14);
    if (!(near > 1.0f && far >= near && far < 100000.0f && ease >= 0.0f && ease < 1.0f))
        return;
    if (g_zoom_live != g_zoom) {
        double next = g_zoom_live + (g_zoom - g_zoom_live) / 3.0;
        if (fabs(next - g_zoom) < 0.005)
            next = g_zoom;
        const float radius = read_f32(cpu, camera + kViewRadius);
        if (radius > 1.0f && radius < 100000.0f) {
            const float scaled = (float)(radius * next / g_zoom_live);
            write_f32(cpu, camera + kViewRadius, scaled);
            place_eye(cpu, camera + kViewCenter, camera + kViewEye, scaled,
                      (s16)mem_read16(cpu, camera + kViewPitch) / kAngleUnits,
                      (s16)mem_read16(cpu, camera + kViewYaw) / kAngleUnits);
        }
        g_zoom_live = next;
    }
    if (g_zoom_live == 1.0)
        return; // the limits ease back to the style's by themselves
    // m' = m + ease * (p - m) must come out at p * zoom.
    const double before_ease = (g_zoom_live - ease) / (1.0 - ease);
    write_f32(cpu, camera + kFollowMinRadius, (float)(near * before_ease));
    write_f32(cpu, camera + kFollowMaxRadius, (float)(far * before_ease));
}

// The pointer's newest motion, taken when the camera uses it. Events reach
// observe() only when the game presents a frame (Aurora pumps them there, once
// a game frame), so a move made just after a present waited for the next one,
// up to a game frame (33 ms), before the camera turned: much of what made the
// mouse feel late, at 30 FPS most of all. Here the window's messages are
// pumped and the motion SDL has queued is taken off the queue, so the same
// deltas count, sooner, and never twice. Only while the mouse is the camera:
// otherwise the motion is the menu's or the pointer's.
static void take_fresh_motion(void) {
#if !(defined(__APPLE__) && TARGET_OS_IPHONE)
    const double fresh = bluewake_take_camera_motion(g_fresh, g_captured, g_blocked,
                                                     g_window, &g_sum_x, &g_sum_y);
    if (g_latency_log)
        fprintf(stderr, "[mouse-latency] camera t=%.2f fresh=%.1f\n", SDL_GetTicksNS() / 1e6, fresh);
#endif
}

// At bumpCheck's entry, once a frame in dCamera_c::Run: the camera's routine
// (the follow camera) has eased mViewCache, and bumpCheck is about to make the
// frame's eye from it, pulling it in along the line from Link where that line
// meets a wall or the ground and lifting it out of the water. The mouse's and
// the stick's angles go into mViewCache here, so that eye is theirs and the
// game keeps it clear; placed at camera_draw instead, it went wherever the
// angles said, into the ground or under the sea when tilted low.
static void view_frame(CPUState* cpu, u32 camera) {
    if (aiming_view(cpu, camera) || !camera_free(cpu, camera))
        return; // camera_frame, at the draw, lets go
    take_fresh_motion();
    double stick_yaw = 0.0, stick_pitch = 0.0;
    if (g_stick_on) {
        double x, y;
        bool click;
        read_stick(&x, &y, &click, NULL);
        if (g_stick_zoom_on && g_stick_zoom_gesture.down)
            x = y = 0.0;
        else if (g_stick_zoom_on && g_stick_zoom_gesture.block_camera)
            x = y = 0.0;
        stick_turn(x, y, kGameFrameSeconds, g_stick_speed, &stick_yaw, &stick_pitch);
    }
    if (g_sum_x == 0.0 && g_sum_y == 0.0 && stick_yaw == 0.0 && stick_pitch == 0.0 && !g_held)
        return;
    if (!g_held) {
        g_pitch = (s16)mem_read16(cpu, camera + kViewPitch) / kAngleUnits;
        g_yaw = (s16)mem_read16(cpu, camera + kViewYaw) / kAngleUnits;
        g_held = true;
    }
    // Pointer right turns the view right (the camera swings the other way
    // round Link); pointer forward looks up (the camera drops). The stick
    // likewise.
    const double scale = kDegreesPerPoint * g_sensitivity;
    g_yaw = fmod(g_yaw - g_sum_x * scale - stick_yaw, 360.0);
    g_pitch += g_sum_y * scale * g_invert_y + stick_pitch;
    g_pitch = g_pitch < kPitchMin ? kPitchMin : g_pitch > kPitchMax ? kPitchMax : g_pitch;
    g_sum_x = g_sum_y = 0.0;
    // At the distance the follow camera chose; bumpCheck brings it in from
    // there, and the next frame's camera starts from these angles.
    const float radius = read_f32(cpu, camera + kViewRadius);
    if (radius > 1.0f && radius < 100000.0f) {
        mem_write16(cpu, camera + kViewPitch, (u16)(s16)lrint(g_pitch * kAngleUnits));
        mem_write16(cpu, camera + kViewYaw, (u16)(s16)lrint(g_yaw * kAngleUnits));
        place_eye(cpu, camera + kViewCenter, camera + kViewEye, radius, g_pitch, g_yaw);
    }
}

// At camera_draw's entry: this frame's camera is final and about to be drawn.
static void camera_frame(CPUState* cpu, u32 process) {
    const u32 camera = process + kCameraBody;
    const bool aiming = aiming_view(cpu, camera);
    const u32 style = camera_style(cpu, camera);
    const u32 engine = style_engine(cpu, style);
    g_first_person = aiming && style != 0u && mem_read32(cpu, style) == 0x53533031u; // 'SS01'
    // procTactWait_init and procTactPlay_init set it (USA 8014DF4C..5C stores
    // into 0x803C4C08 + 0x5CCC); the next proc's commonProcInit clears it.
    g_conducting = (mem_read32(cpu, kPlayerStatus1) & kStatus1Conduct) != 0u;
    g_subject_step = g_first_person ? (int)mem_read32(cpu, camera + kSubjectStep) : -1;
    if (!g_first_person)
        g_exit_from = 0;
    if (bw_stick_should_clear_manual_camera(g_stick_on, g_stick_controller_active,
                                            mem_read32(cpu, camera + kManualOff))) {
        mem_write32(cpu, camera + kManualOff, 1u);
        if (g_trace)
            fprintf(stderr, "[stick] cleared manual camera latch (mode=%u)\n", mem_read32(cpu, camera + kMode));
    }
    g_stick_owns = false;
    g_stick_can_zoom = false;
    boat_zoom_frame(cpu, style, !aiming && player_in_control(cpu));
    // rideCamera (engine 8) is the boat's camera, and only the boat's: every
    // engine-8 style in GZLE01's dCamParam_c::styles is one of its seven
    // (BW07, BP07, BN07, BP08, BN08, BE08, BE07).
    g_on_boat = engine == 8u && !aiming && player_in_control(cpu);
    g_aiming = aiming && player_in_control(cpu);
    g_stick_aims = g_aiming && g_stick_on && g_stick_aim_on;
    g_stick_zooms = g_stick_aims && (mem_read16(cpu, style + kStyleFlags) & kStyleZoom) != 0u;
    if (aiming && player_in_control(cpu)) {
        // First person or an item's aim: aim_frame, at the player's next
        // update, owns the pointer and the wheel. If it did not run once the
        // view was up, drop what came in rather than let it pile up.
        g_held = false;
        g_zoom_live = 1.0;
        g_stick_zoom_axis = 0.0;
        if (!g_aim_ran && mem_read8(cpu, camera + kReady) != 0u)
            g_sum_x = g_sum_y = g_wheel = 0.0;
        g_aim_ran = false;
        return;
    }
    g_aim_ran = false;
    g_aim_wait = 0;
    g_aim_yaw_rest = 0.0;
    const bool player_camera = camera_free(cpu, camera);
    zoom_frame(cpu, camera, player_camera);
    if (!player_camera) {
        // A cutscene or a special camera keeps its own view.
        g_sum_x = g_sum_y = g_wheel = 0.0;
        g_held = false;
        if (!g_stick_boat_zoom)
            g_stick_zoom_axis = 0.0;
        return;
    }
    // The mouse's and the stick's view went in at bumpCheck (view_frame);
    // the stick is the camera's until the next draw says otherwise.
    g_stick_owns = g_stick_on;
    g_stick_can_zoom = g_stick_on && (engine == (u32)kEngineFollow || engine == (u32)kEngineFollow2);
    if (!g_stick_can_zoom && !g_stick_boat_zoom)
        g_stick_zoom_axis = 0.0;
}

// Sail on Z. The game keeps two copies of what X, Y and Z hold: the save's
// (dSv_player_c's mSelectItem, an inventory slot each, at 0x803C4C11..13),
// which the memory card keeps, and the play state's (the item numbers, at
// 0x803CA7DB..DD), which Link reads when a button is pressed. On the boat,
// with the sail owned (inventory slot 1, item 0x78), the play copy's Z is the
// sail, so Z raises and lowers it. The save's Z is never written: off the
// boat, or with the option off, the play copy's Z goes back to the item in the
// save's Z slot, so the player's own Z is what it was, and a save made on the
// boat keeps it. At the player's update, before Link reads his buttons.
enum {
    kSaveSelectZ = 0x803C4C13u, // mPlayerStatusA.mSelectItem[Z]: an inventory slot, 0xFF none
    kSaveItems = 0x803C4C44u,   // mPlayerItem.mItems[21]: item numbers, 0xFF none
    kPlaySelectZ = 0x803CA7DDu, // the play state's mSelectItem[Z]: an item number
    kSailSlot = 1u,
    kSailItem = 0x78u,
    kNoItem = 0xFFu,
};

static void sail_on_z_frame(CPUState* cpu) {
    if (!g_sail_on_z && !g_sail_z_wrote)
        return;
    if (g_sail_on_z && g_on_boat && mem_read8(cpu, kSaveItems + kSailSlot) == kSailItem) {
        if (mem_read8(cpu, kPlaySelectZ) != kSailItem) {
            mem_write8(cpu, kPlaySelectZ, kSailItem);
            if (!g_sail_z_wrote)
                fprintf(stderr, "[sail] on the boat: Z is the sail (the save's Z is unchanged)\n");
            g_sail_z_wrote = true;
        }
        return;
    }
    // Off the boat: Z is the save's Z again, if the play copy still has the sail.
    const u32 slot = mem_read8(cpu, kSaveSelectZ);
    const u32 own = slot < 21u ? mem_read8(cpu, kSaveItems + slot) : kNoItem;
    if (mem_read8(cpu, kPlaySelectZ) == kSailItem && own != kSailItem)
        mem_write8(cpu, kPlaySelectZ, own);
}

// Testing only: gives the player an item (BLUEWAKE_MOUSE_TEST_ITEM) on X.
// g_dComIfG_gameInfo (0x803C4C08) starts with the save's dSv_player_c:
// mPlayerStatusA.mSelectItem[X] at +0x09 (an inventory slot),
// mPlayerItem.mItems[21] at +0x3C, the arrow count at +0x69
// (mItemRecord.mArrowNum) and its maximum at +0x6F (mItemMax.mArrowNum); the
// play state's copy of mSelectItem[X] (the item number the player reads) is
// at 0x803CA7DB (play at +0x12A0, mSelectItem at play +0x4933).
static void grant_test_item(CPUState* cpu) {
    static const struct {
        u8 item, slot;
    } kSlots[] = {{0x20, 0}, {0x22, 1}, {0x25, 3},  {0x2D, 5},  {0x34, 6},  {0x23, 8},
                  {0x26, 8}, {0x27, 12}, {0x35, 12}, {0x36, 12}, {0x2F, 19}};
    for (unsigned i = 0; i < sizeof kSlots / sizeof kSlots[0]; ++i) {
        if (kSlots[i].item != g_test_item)
            continue;
        mem_write8(cpu, 0x803C4C44u + kSlots[i].slot, kSlots[i].item);
        mem_write8(cpu, 0x803C4C11u, kSlots[i].slot);
        mem_write8(cpu, 0x803CA7DBu, kSlots[i].item);
        if (kSlots[i].slot == 12) {
            mem_write8(cpu, 0x803C4C71u, 30);
            mem_write8(cpu, 0x803C4C77u, 30);
        }
        fprintf(stderr, "[mouse] test: item 0x%02X in slot %u, on X\n", g_test_item, kSlots[i].slot);
        break;
    }
    g_test_item = -1;
}

static void trace_camera(CPUState* cpu, u32 process) {
    const u32 camera = process + kCameraBody;
    const u32 player = mem_read32(cpu, kPlayerPointer);
    const u32 style = camera_style(cpu, camera);
    const u32 name = style != 0u ? mem_read32(cpu, style) : 0x3F3F3F3Fu;
    fprintf(stderr,
            "[mouse-trace] retrace=%llu mode=%u style=%c%c%c%c event=%u demo=%u view V=%d U=%d final V=%d U=%d "
            "reach=%.1f held=%d stick=%d conduct=%d aim=%d radius=%.1f limits=%.1f..%.1f zoom=%.2f/%.2f link=%d eye_y=%.1f "
            "center_y=%.1f floor=%.1f/%.1f\n",
            g_retrace, mem_read32(cpu, camera + kMode), (char)(name >> 24), (char)(name >> 16), (char)(name >> 8),
            (char)name, mem_read8(cpu, kEventMode),
            guest_pointer(player) ? mem_read32(cpu, player + kPlayerDemoMode) : 99u,
            (s16)mem_read16(cpu, camera + kViewPitch), (s16)mem_read16(cpu, camera + kViewYaw),
            (s16)mem_read16(cpu, camera + kFinalPitch), (s16)mem_read16(cpu, camera + kFinalYaw),
            distance(cpu, process + kLookatEye, process + kLookatCenter), g_held ? 1 : 0,
            g_stick_owns ? 1 : g_first_person ? 2 : 0,
            g_conducting ? 1 : 0,
            g_aiming ? 1 : 0,
            read_f32(cpu, camera + kViewRadius), read_f32(cpu, camera + kFollowMinRadius),
            read_f32(cpu, camera + kFollowMaxRadius), g_zoom_live, g_zoom,
            guest_pointer(player) ? (s16)mem_read16(cpu, player + kPlayerShapeY) : 0,
            read_f32(cpu, process + kLookatEye + 4u), read_f32(cpu, process + kLookatCenter + 4u),
            read_f32(cpu, camera + kGroundHeight), read_f32(cpu, camera + kWaterHeight));
}

void bluewake_mouse_camera_hook(CPUState* cpu, u32 address) {
    if (address == kCameraDraw) {
        if (cpu == NULL)
            return;
        const u32 process = cpu->gpr[3];
        if (process != mem_read32(cpu, kCameraPointer) || !guest_pointer(process))
            return;
        camera_frame(cpu, process);
        if (g_trace)
            trace_camera(cpu, process);
    } else if (address == kCameraBump) {
        if (cpu == NULL)
            return;
        const u32 process = mem_read32(cpu, kCameraPointer);
        if (!guest_pointer(process) || cpu->gpr[3] != process + kCameraBody)
            return;
        view_frame(cpu, process + kCameraBody);
    } else if (address == kPlayerExecute) {
        if (cpu == NULL)
            return;
        const u32 player = cpu->gpr[3];
        if (player != mem_read32(cpu, kPlayerPointer) || !guest_pointer(player))
            return;
        if (g_test_item >= 0 && g_retrace >= g_test_item_retrace)
            grant_test_item(cpu);
        sail_on_z_frame(cpu);
        aim_frame(cpu, player);
    }
}

// A save state was loaded: the camera in it is where the run that took it
// left it, so the angles held from before the load would swing it round to
// this run's last view. The game's camera leads again until the mouse or the
// stick next turns it, and the wheel's distance eases in from the game's own.
void bluewake_mouse_camera_state_loaded(void) {
    g_held = false;
    g_sum_x = g_sum_y = g_wheel = 0.0;
    g_zoom_live = 1.0;
    g_aim_ran = false;
    g_aim_wait = 0;
    g_aim_yaw_rest = 0.0;
    g_stick_zoom_axis = 0.0;
    g_stick_zoom_gesture = (BwStickZoomGesture){0};
    g_enter_from = 0;
    g_exit_from = 0;
    g_stick_owns = false;
    g_stick_aims = false;
    g_stick_zooms = false;
    g_stick_can_zoom = false;
    g_stick_boat_zoom = false;
    g_first_person = false;
    g_aiming = false;
    g_stick_controller_active = false;
}

void bluewake_mouse_camera_retrace(void) {
    ++g_retrace;
    for (unsigned i = 0; i < g_test_count; ++i) {
        if (g_retrace >= g_test[i].start && g_retrace < g_test[i].start + g_test[i].length) {
            if (g_test_queue && g_test[i].wheel == 0.0) {
                SDL_Event motion;
                SDL_zero(motion);
                motion.type = SDL_EVENT_MOUSE_MOTION;
                motion.motion.windowID = g_window;
                motion.motion.xrel = (float)g_test[i].dx;
                motion.motion.yrel = (float)g_test[i].dy;
                SDL_PushEvent(&motion);
                continue;
            }
            g_sum_x += g_test[i].dx;
            g_sum_y += g_test[i].dy;
            g_wheel += g_test[i].wheel;
        }
    }
}
