/**
 * japanese_ime - automatic detection of ImGui text boxes.
 * Copyright (C) 2026 Tsukasa
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * The decision is kept in plain C++ without Windows or SDK types so it can be
 * tested on its own (tests/test_auto.cpp).
 */
#ifndef JIME_AUTO_DETECT_H
#define JIME_AUTO_DETECT_H

namespace jime_auto
{
    // Frames to wait after the last explicit addon let go before _auto may start again.
    // An explicit addon says "off" when its box is no longer active; WantTextInput can lag
    // that by a frame (or the addon can say off one frame early), so without the wait _auto
    // would take the box straight back from the addon that just released it.
    constexpr int RELEASE_WAIT_FRAMES = 3;

    struct State
    {
        bool enabled        = true;   // /jime auto on|off (on by default)
        bool active         = false;  // _auto holds the IME now
        bool blocked        = false;  // an explicit addon let go: wait until WantTextInput is false ...
        int  wait           = 0;      // ... or until this many frames have passed
        bool explicit_prev  = false;  // an explicit addon owned the IME last frame
        bool want_known     = false;  // WantTextInput could be read last frame
        bool want           = false;  // its value
        unsigned starts     = 0;      // how often _auto started (for status)
    };

    struct Input
    {
        bool explicit_owner = false;  // some addon asked with "on <id>" (and has not said off)
        bool chat_open      = false;  // the game's chat line is open
        bool manual         = false;  // /jime on
        bool want_known     = false;  // GetGuiManager / GetIO worked and the value looked like a bool
        bool want           = false;  // ImGuiIO::WantTextInput
    };

    // Runs once per frame. Returns true while _auto should hold the IME.
    inline bool Step(State& s, const Input& in)
    {
        s.want_known = in.want_known;
        s.want       = in.want_known && in.want;

        if (s.explicit_prev && !in.explicit_owner)
        {
            s.blocked = true;
            s.wait    = RELEASE_WAIT_FRAMES;
        }
        s.explicit_prev = in.explicit_owner;

        if (s.blocked)
        {
            if (in.want_known && !in.want)
                s.blocked = false;          // the released box is really gone
            else if (s.wait > 0)
                --s.wait;
            if (s.wait == 0)
                s.blocked = false;
            if (!s.blocked && in.want_known && !in.want)
                s.blocked = false;
        }

        const bool allowed = s.enabled && !in.explicit_owner && !in.chat_open && !in.manual
                          && in.want_known && in.want && !s.blocked;
        if (allowed && !s.active)
            ++s.starts;
        s.active = allowed;

        // While an explicit addon owns it, keep watching for its release.
        if (in.explicit_owner)
        {
            s.blocked = false;
            s.wait    = 0;
        }
        return s.active;
    }

    // An explicit addon said "on": _auto ends at once, not at the next frame.
    inline void ExplicitOn(State& s)
    {
        s.active        = false;
        s.explicit_prev = true;
        s.blocked       = false;
        s.wait          = 0;
    }

    // -----------------------------------------------------------------------------------------
    // Where the text caret is.
    //
    // While an ImGui text box is active, ImGui tells Windows IME where the caret is by calling
    // ImmSetCompositionWindow. The plugin reads that back with ImmGetCompositionWindow and, while
    // _auto holds the IME, draws the text being converted just above that point.
    // The decision of when a reading counts and when it is new is kept here so it can be tested.
    // -----------------------------------------------------------------------------------------

    // COMPOSITIONFORM dwStyle bits (imm.h): CFS_POINT 0x0002, CFS_FORCE_POSITION 0x0020.
    constexpr unsigned long STYLE_POINT          = 0x0002;
    constexpr unsigned long STYLE_FORCE_POSITION = 0x0020;
    constexpr long          POS_LIMIT            = 16384;

    // A reading is usable when the style says the point was set on purpose and the point is inside
    // a sane range. (0, 0) is what an untouched form holds, so it does not count.
    inline bool PosValid(bool got, unsigned long style, long x, long y)
    {
        if (!got)
            return false;
        if ((style & (STYLE_POINT | STYLE_FORCE_POSITION)) == 0)
            return false;
        if (x < 0 || y < 0 || x >= POS_LIMIT || y >= POS_LIMIT)
            return false;
        if (x == 0 && y == 0)
            return false;
        return true;
    }

    struct PosState
    {
        bool sent      = false;   // a position was sent since _auto started
        long x         = 0;       // the last position sent
        long y         = 0;
        bool last_read = false;   // a usable position was read since _auto started (for status)
        long last_x    = 0;
        long last_y    = 0;
    };

    enum class PosAction { None, Send, Clear };

    // Once per frame. auto_active: _auto holds the IME now. got/style/x/y: this frame's reading.
    // Send: the position is new (changed, or the first since _auto started) -> send "_auto\t<x>\t<y>".
    // Clear: _auto just ended after a position was sent -> tell the addon it is gone.
    inline PosAction PosStep(PosState& p, bool auto_active, bool got, unsigned long style, long x, long y)
    {
        if (!auto_active)
        {
            const bool had = p.sent;
            p = PosState{};
            return had ? PosAction::Clear : PosAction::None;
        }
        if (!PosValid(got, style, x, y))
            return PosAction::None;
        p.last_read = true;
        p.last_x    = x;
        p.last_y    = y;
        if (p.sent && p.x == x && p.y == y)
            return PosAction::None;
        p.sent = true;
        p.x    = x;
        p.y    = y;
        return PosAction::Send;
    }

    // -----------------------------------------------------------------------------------------
    // Built-in composition overlay layout (unified single-DLL mode).
    // Kept in plain C++ so positioning, clamping, and DPI scaling can be unit-tested.
    // -----------------------------------------------------------------------------------------
    constexpr float OVERLAY_BASE_FONT_PX = 16.0f;
    constexpr float OVERLAY_GAP_PX       = 2.0f;

    inline bool ShouldFeedDirect(bool auto_active, bool explicit_owner)
    {
        return auto_active && !explicit_owner;
    }

    inline float CalcFontScale(float base_font_px, unsigned int dpi, float fb_scale_y,
                               float target_base_px = OVERLAY_BASE_FONT_PX)
    {
        if (dpi < 48u || dpi > 960u)
            dpi = 96u;
        if (fb_scale_y <= 0.0f || fb_scale_y > 8.0f)
            fb_scale_y = 1.0f;
        if (base_font_px < 4.0f || base_font_px > 128.0f)
            base_font_px = 18.0f;
        const float target_px = target_base_px * (static_cast<float>(dpi) / 96.0f) * fb_scale_y;
        float scale = target_px / base_font_px;
        if (scale < 0.5f) scale = 0.5f;
        if (scale > 4.0f) scale = 4.0f;
        return scale;
    }

    inline void CalcTooltipPos(bool has_pos, float pos_x, float pos_y,
                               bool has_anchor, float anchor_x, float anchor_y,
                               float mouse_x, float mouse_y,
                               float win_w, float win_h,
                               float disp_w, float disp_h,
                               float gap,
                               float& out_x, float& out_y)
    {
        float bx = 20.0f;
        float by = 20.0f;
        if (has_pos)
        {
            bx = pos_x;
            by = pos_y;
        }
        else if (has_anchor)
        {
            bx = anchor_x;
            by = anchor_y;
        }
        else if (mouse_x > -10000.0f && mouse_y > -10000.0f)
        {
            bx = mouse_x + 16.0f;
            by = mouse_y + 20.0f;
        }

        float x = bx;
        float y = by - gap - win_h;
        if (disp_w > 0.0f && disp_h > 0.0f)
        {
            if (x + win_w > disp_w) x = disp_w - win_w;
            if (y + win_h > disp_h) y = disp_h - win_h;
        }
        if (x < 0.0f) x = 0.0f;
        if (y < 0.0f) y = 0.0f;
        out_x = x;
        out_y = y;
    }
}

#endif
