// vita_input.cpp - front touch -> TouchPanel, buttons/sticks -> GamePad, once per frame (called from Game::Run via gfx_poll_input).
//
// Bookworm (Main.cs) is "mobile" on the Vita (OperatingSystem.IsAndroid() is true there), so the mouse path is off and the game reads
//   * TouchPanel.GetState(): Pressed = 2, Moved = 1, Released = 3, positions in the 960x544 screen (TouchPanel.DisplayWidth/Height),
//     with TryGetPreviousLocation giving the last position of a moving finger;
//   * GamePad.GetState(): Back / B -> BackButtonPress (back out / pause), the rest feeds MenuNav (d-pad + A) and SexyAppBase.GamePadUpdate
//     (aim with the left stick, fire with A).
// Mapping (Xbox layout): Cross = A, Circle = B, Square = X, Triangle = Y, L/R = shoulders, Select = Back, Start = Start, d-pad, left stick.
// A finger that disappears is reported once as Released.
#include "xna_shim.h"
#include "zuma_log.h"
#include <cmath>
#include <cstdio>
#include <cstring>

#ifdef __vita__
#include <psp2/touch.h>
#include <psp2/ctrl.h>
#include <psp2/motion.h>

static const int MAX_FINGERS = 6;
static int g_prevIds[MAX_FINGERS];
static float g_prevX[MAX_FINGERS], g_prevY[MAX_FINGERS];
static int g_prevCount = 0;
static bool g_inited = false;

static inline ButtonState BS(bool down) { return (ButtonState)(down ? 1 : 0); }

void gfx_input_repeat()
{
    auto* list = TouchPanel::Current;
    if (!list) return;
    for (int i = list->Count() - 1; i >= 0; i--) {
        TouchLocation& t = (*list)[i];
        if ((int)t.State == 3) list->RemoveAt(i);          // Released was delivered by the first Update of this frame
        else if ((int)t.State == 2) { t.State = (TouchLocationState)1; t.HasPrev = true; t.PrevPosition = t.Position; t.PrevState = (TouchLocationState)1; }
    }
}

int g_stick_deadzone = 20;   // loader.cfg stick_deadzone: percent of full stick travel treated as centre (0 = off)

static void stick_deadzone(float& x, float& y)
{
    const float d = (float)g_stick_deadzone / 100.0f;
    if (d <= 0.0f) return;
    float m = std::sqrt(x * x + y * y);
    if (m <= d) { x = 0.0f; y = 0.0f; return; }
    float scale = (m > 1.0f ? 1.0f : (m - d) / (1.0f - d)) / m;
    x *= scale; y *= scale;
}

void gfx_poll_input()
{
    if (!g_inited) {
        g_inited = true;
        sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
        sceMotionStartSampling();
        ZLOG("[input] touch + buttons + motion ready\n"); fflush(stderr);
    }

    SceTouchData td;
    memset(&td, 0, sizeof td);
    sceTouchPeek(SCE_TOUCH_PORT_FRONT, &td, 1);
    const bool imeMute = bookworm_ime_active();   // the keyboard dialog owns touch and buttons while it is open
    if (imeMute) td.reportNum = 0;
    int ids[MAX_FINGERS] = {};
    float xs[MAX_FINGERS], ys[MAX_FINGERS];
    int n = td.reportNum > MAX_FINGERS ? MAX_FINGERS : (int)td.reportNum;

    auto* list = TouchPanel::Current;
    if (list) {
        list->Clear();
        for (int i = 0; i < n; i++) {
            ids[i] = td.report[i].id;
            int prev = -1;
            for (int k = 0; k < g_prevCount; k++) if (g_prevIds[k] == ids[i]) prev = k;
            TouchLocation tl;
            memset(&tl, 0, sizeof tl);
            tl.Id = ids[i];
            tl.State = (TouchLocationState)(prev >= 0 ? 1 : 2);
            tl.Position.X = (float)td.report[i].x * 960.0f / 1920.0f;
            tl.Position.Y = (float)td.report[i].y * 544.0f / 1088.0f;
            if (prev >= 0) { tl.HasPrev = true; tl.PrevPosition.X = g_prevX[prev]; tl.PrevPosition.Y = g_prevY[prev]; tl.PrevState = (TouchLocationState)1; }
            xs[i] = tl.Position.X; ys[i] = tl.Position.Y;
            list->Add(tl);
        }
        for (int k = 0; k < g_prevCount; k++) {      // fingers that were down last frame and are gone now
            bool still = false;
            for (int i = 0; i < n; i++) if (ids[i] == g_prevIds[k]) still = true;
            if (!still) {
                TouchLocation tl;
                memset(&tl, 0, sizeof tl);
                tl.Id = g_prevIds[k];
                tl.State = (TouchLocationState)3;
                tl.Position.X = g_prevX[k]; tl.Position.Y = g_prevY[k];   // where the finger was last seen
                tl.HasPrev = true; tl.PrevPosition = tl.Position; tl.PrevState = (TouchLocationState)1;
                list->Add(tl);
            }
        }
    }
    g_prevCount = n;
    for (int i = 0; i < n; i++) { g_prevIds[i] = ids[i]; g_prevX[i] = xs[i]; g_prevY[i] = ys[i]; }

    // Motion sensor -> the game's shake detector (a scramble after a few quick shakes). The game wants g: 1 g is estimated from the sensor itself (a slow
    // average of the magnitude while it is steady), so the units of the Vita's sensor do not matter. All-zero samples (sensor still starting) are skipped.
    {
        static float s_gref = 0.0f, s_prev[3] = {0, 0, 0}, s_minMag = 1e9f, s_maxMag = 0.0f, s_maxJump = 0.0f;
        static int s_polls = 0, s_zero = 0, s_good = 0, s_fail = 0;
        SceMotionState ms;
        memset(&ms, 0, sizeof ms);
        s_polls++;
        if (sceMotionGetState(&ms) == 0) {
            const float x = ms.acceleration.x, y = ms.acceleration.y, z = ms.acceleration.z;
            const float mag = sqrtf(x * x + y * y + z * z);
            if (mag > 0.05f) {
                if (s_gref <= 0.0f) s_gref = mag;
                else if (fabsf(mag - s_gref) < 0.3f * s_gref) s_gref += (mag - s_gref) * 0.01f;
                const float inv = 1.0f / s_gref;
                GamePad::MotionX = x * inv; GamePad::MotionY = y * inv; GamePad::MotionZ = z * inv;
                GamePad::MotionFresh = true;
                const float jump = sqrtf((x - s_prev[0]) * (x - s_prev[0]) + (y - s_prev[1]) * (y - s_prev[1]) + (z - s_prev[2]) * (z - s_prev[2])) * inv;
                if (s_good > 0 && jump > s_maxJump) s_maxJump = jump;
                if (mag * inv < s_minMag) s_minMag = mag * inv;
                if (mag * inv > s_maxMag) s_maxMag = mag * inv;
                s_prev[0] = x; s_prev[1] = y; s_prev[2] = z;
                s_good++;
            } else {
                s_zero++;
            }
        } else {
            s_fail++;
        }
        if (s_polls % 180 == 0) {
            ZLOG("[motion] last 3 s: %d samples, %d all-zero, %d failed | raw %.3f %.3f %.3f | 1 g = %.3f raw | magnitude %.2f..%.2f g, biggest jump between samples %.2f g (a shake needs ~0.6)\n",
                 s_good, s_zero, s_fail, ms.acceleration.x, ms.acceleration.y, ms.acceleration.z, s_gref, s_minMag > 1e8f ? 0.0f : s_minMag, s_maxMag, s_maxJump);
            s_good = 0; s_zero = 0; s_fail = 0; s_minMag = 1e9f; s_maxMag = 0.0f; s_maxJump = 0.0f;
        }
    }

    SceCtrlData pad;
    memset(&pad, 0, sizeof pad);
    if (sceCtrlPeekBufferPositive(0, &pad, 1) > 0) {
        if (imeMute) pad.buttons = 0;
        unsigned b = pad.buttons;
        GamePadState& gp = GamePad::State;
        gp.IsConnected = true;
        gp.Buttons.A = BS((b & SCE_CTRL_CROSS) != 0);
        gp.Buttons.B = BS((b & SCE_CTRL_CIRCLE) != 0);
        gp.Buttons.X = BS((b & SCE_CTRL_SQUARE) != 0);
        gp.Buttons.Y = BS((b & SCE_CTRL_TRIANGLE) != 0);
        gp.Buttons.LeftShoulder = BS((b & SCE_CTRL_LTRIGGER) != 0);
        gp.Buttons.RightShoulder = BS((b & SCE_CTRL_RTRIGGER) != 0);
        gp.Buttons.Start = BS((b & SCE_CTRL_START) != 0);
        gp.Buttons.Back = BS((b & SCE_CTRL_SELECT) != 0);
        gp.DPad.Up = BS((b & SCE_CTRL_UP) != 0);
        gp.DPad.Down = BS((b & SCE_CTRL_DOWN) != 0);
        gp.DPad.Left = BS((b & SCE_CTRL_LEFT) != 0);
        gp.DPad.Right = BS((b & SCE_CTRL_RIGHT) != 0);
        // sticks (0..255, centre ~128) -> -1..1, y up. Radial dead zone with the rest rescaled to 0..1: a drifting stick that rests inside the circle
        // reads exactly 0, a stick pushed past it ramps up from 0 (no jump at the edge), and full deflection is still 1. loader.cfg stick_deadzone=percent
        float lx = ((float)pad.lx - 128.0f) / 128.0f, ly = (128.0f - (float)pad.ly) / 128.0f;
        stick_deadzone(lx, ly);
        gp.ThumbSticks.Left.X = lx; gp.ThumbSticks.Left.Y = ly;
        float rx = ((float)pad.rx - 128.0f) / 128.0f, ry = (128.0f - (float)pad.ry) / 128.0f;
        stick_deadzone(rx, ry);
        gp.ThumbSticks.Right.X = rx; gp.ThumbSticks.Right.Y = ry;
    }
}
#else
int g_stick_deadzone = 20;
void gfx_poll_input() {}
void gfx_input_repeat() {}
#endif
