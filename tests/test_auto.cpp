// Tests for the automatic ImGui text box detection. Build and run: tests/run_tests.sh
#include "../src/auto_detect.h"
#include <cstdio>

static int checks = 0, failed = 0;
static void eq(bool a, bool b, const char* what)
{
    ++checks;
    if (a != b) { ++failed; std::printf("FAIL %s: expected %d, got %d\n", what, (int)b, (int)a); }
}

using jime_auto::State;
using jime_auto::Input;

static Input in(bool want, bool explicit_owner = false, bool chat = false, bool manual = false)
{
    Input i; i.want_known = true; i.want = want; i.explicit_owner = explicit_owner; i.chat_open = chat; i.manual = manual;
    return i;
}

int main()
{
    {
        State s;
        eq(s.enabled, true, "default on");
        eq(jime_auto::Step(s, in(false)), false, "idle");
        eq(jime_auto::Step(s, in(true)), true, "want starts _auto");
        eq(jime_auto::Step(s, in(true)), true, "want keeps _auto");
        eq(jime_auto::Step(s, in(false)), false, "want false ends _auto");
    }
    {
        State s;
        jime_auto::Step(s, in(true));
        eq(jime_auto::Step(s, in(true, false, true)), false, "chat open ends _auto");
        eq(jime_auto::Step(s, in(true, false, false)), true, "chat closed resumes _auto");
    }
    {
        State s;
        jime_auto::Step(s, in(true));
        eq(jime_auto::Step(s, in(true, true)), false, "explicit owner wins");
        eq(jime_auto::Step(s, in(true, true)), false, "explicit owner keeps priority");
    }
    {
        // explicit addon lets go while its box is still reported for one more frame
        State s;
        jime_auto::Step(s, in(true, true));
        eq(jime_auto::Step(s, in(true, false)), false, "no grab right after explicit off (lag frame)");
        eq(jime_auto::Step(s, in(false, false)), false, "box gone");
        eq(jime_auto::Step(s, in(true, false)), true, "new box after release starts _auto");
    }
    {
        // explicit addon lets go and another, unsupported box is focused without WantTextInput dropping
        State s;
        jime_auto::Step(s, in(true, true));
        bool any = false;
        for (int f = 0; f < jime_auto::RELEASE_WAIT_FRAMES - 1; ++f)
            any = any || jime_auto::Step(s, in(true, false));
        eq(any, false, "wait frames held");
        eq(jime_auto::Step(s, in(true, false)), true, "after wait, still-wanted box starts _auto");
    }
    {
        State s;
        jime_auto::Step(s, in(true));
        jime_auto::ExplicitOn(s);
        eq(s.active, false, "explicit on ends _auto at once");
        eq(jime_auto::Step(s, in(true, true)), false, "explicit stays owner");
    }
    {
        State s;
        s.enabled = false;
        eq(jime_auto::Step(s, in(true)), false, "auto off");
    }
    {
        State s;
        eq(jime_auto::Step(s, in(true, false, false, true)), false, "/jime on (manual) has priority");
    }
    {
        State s;
        Input i; i.want_known = false; i.want = true;
        eq(jime_auto::Step(s, i), false, "unknown WantTextInput never starts");
        jime_auto::Step(s, in(true));
        eq(jime_auto::Step(s, i), false, "unknown WantTextInput ends _auto");
    }
    {
        State s;
        jime_auto::Step(s, in(true));
        eq(s.starts, 1u, "starts counted");
        jime_auto::Step(s, in(true));
        eq(s.starts, 1u, "kept is not a new start");
    }

    // caret position (0.1.1)
    {
        using jime_auto::PosState;
        using jime_auto::PosAction;
        const unsigned long POINT = 0x0002, FORCE = 0x0020, RECT = 0x0001;
        eq(jime_auto::PosValid(true, POINT, 640, 120), true, "CFS_POINT valid");
        eq(jime_auto::PosValid(true, FORCE, 640, 120), true, "CFS_FORCE_POSITION valid");
        eq(jime_auto::PosValid(true, RECT, 640, 120), false, "CFS_RECT only not valid");
        eq(jime_auto::PosValid(false, POINT, 640, 120), false, "not read not valid");
        eq(jime_auto::PosValid(true, POINT, 0, 0), false, "(0,0) not valid");
        eq(jime_auto::PosValid(true, POINT, -5, 10), false, "negative not valid");
        eq(jime_auto::PosValid(true, POINT, 16384, 10), false, "too large not valid");
        eq(jime_auto::PosValid(true, POINT, 0, 120), true, "x=0 with y>0 valid");

        PosState p;
        eq(jime_auto::PosStep(p, false, false, 0, 0, 0) == PosAction::None, true, "inactive: nothing");
        eq(jime_auto::PosStep(p, true, false, 0, 0, 0) == PosAction::None, true, "active, nothing read: nothing");
        eq(jime_auto::PosStep(p, true, true, POINT, 640, 120) == PosAction::Send, true, "first read after on: send");
        eq(jime_auto::PosStep(p, true, true, POINT, 640, 120) == PosAction::None, true, "same position: no resend");
        eq(jime_auto::PosStep(p, true, true, POINT, 641, 120) == PosAction::Send, true, "changed position: send");
        eq(jime_auto::PosStep(p, true, true, RECT, 5, 5) == PosAction::None, true, "invalid reading ignored");
        eq(p.last_read && p.last_x == 641 && p.last_y == 120, true, "last read kept");
        eq(jime_auto::PosStep(p, false, false, 0, 0, 0) == PosAction::Clear, true, "off after send: clear");
        eq(p.sent || p.last_read, false, "off resets");
        eq(jime_auto::PosStep(p, false, false, 0, 0, 0) == PosAction::None, true, "still off: nothing");
        eq(jime_auto::PosStep(p, true, true, FORCE, 641, 120) == PosAction::Send, true, "on again, same position: send again");
        eq(jime_auto::PosStep(p, false, false, 0, 0, 0) == PosAction::Clear, true, "off again: clear");
        PosState q;
        jime_auto::PosStep(q, true, true, RECT, 3, 3);
        eq(jime_auto::PosStep(q, false, false, 0, 0, 0) == PosAction::None, true, "off without any send: no clear");
    }
    // unified single-DLL overlay & direct-feed helpers
    {
        eq(jime_auto::ShouldFeedDirect(true, false), true, "direct feed when _auto active and no explicit owner");
        eq(jime_auto::ShouldFeedDirect(true, true), false, "no direct feed when explicit owner present");
        eq(jime_auto::ShouldFeedDirect(false, false), false, "no direct feed when _auto inactive");

        auto near = [](float a, float b) { float d = a - b; return d > -0.01f && d < 0.01f; };
        // 96 DPI (100%), base font 18px, fb 1.0 -> 16/18 = 0.889
        eq(near(jime_auto::CalcFontScale(18.0f, 96, 1.0f), 16.0f / 18.0f), true, "scale 100% DPI");
        // 163 DPI (~170%), base font 18px, fb 1.0 -> 16*(163/96)/18 = 1.509
        eq(near(jime_auto::CalcFontScale(18.0f, 163, 1.0f), (16.0f * (163.0f / 96.0f)) / 18.0f), true, "scale 170% DPI");
        // 216 DPI (225%), base font 18px, fb 1.0 -> 36/18 = 2.0
        eq(near(jime_auto::CalcFontScale(18.0f, 216, 1.0f), 2.0f), true, "scale 225% DPI");
        // invalid inputs fall back safely
        eq(near(jime_auto::CalcFontScale(0.0f, 0, 0.0f), 16.0f / 18.0f), true, "scale safe fallback");
        // clamp high & low
        eq(near(jime_auto::CalcFontScale(4.0f, 480, 2.0f), 4.0f), true, "scale clamped max");
        eq(near(jime_auto::CalcFontScale(128.0f, 96, 1.0f), 0.5f), true, "scale clamped min");

        float ox = 0.0f, oy = 0.0f;
        // ime_pos takes priority over anchor and mouse
        jime_auto::CalcTooltipPos(true, 500, 300, true, 100, 100, 200, 200, 80, 30, 1920, 1080, 2.0f, ox, oy);
        eq(near(ox, 500.0f) && near(oy, 268.0f), true, "pos uses ime_pos above caret");
        // anchor fallback when ime_pos unavailable
        jime_auto::CalcTooltipPos(false, 0, 0, true, 150, 200, 400, 400, 80, 30, 1920, 1080, 2.0f, ox, oy);
        eq(near(ox, 150.0f) && near(oy, 168.0f), true, "pos falls back to click anchor");
        // mouse fallback when neither ime_pos nor anchor
        jime_auto::CalcTooltipPos(false, 0, 0, false, 0, 0, 400, 400, 80, 30, 1920, 1080, 2.0f, ox, oy);
        eq(near(ox, 416.0f) && near(oy, 388.0f), true, "pos falls back to mouse");
        // clamp to top/left edge
        jime_auto::CalcTooltipPos(true, 10, 10, false, 0, 0, 0, 0, 80, 30, 1920, 1080, 2.0f, ox, oy);
        eq(near(ox, 10.0f) && near(oy, 0.0f), true, "pos clamped at top edge");
        // clamp to right/bottom edge
        jime_auto::CalcTooltipPos(true, 1900, 1070, false, 0, 0, 0, 0, 80, 30, 1920, 1080, 2.0f, ox, oy);
        eq(near(ox, 1840.0f) && near(oy, 1038.0f), true, "pos clamped at right edge");
    }
    std::printf("test_auto %s (%d checks, %d failed)\n", failed ? "FAILED" : "ok", checks, failed);
    return failed ? 1 : 0;
}
