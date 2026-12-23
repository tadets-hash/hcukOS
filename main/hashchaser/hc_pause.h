// hcukOS v2.1.0-rc4 - pure C++ pause/resume state machine (schedule pause + Bitaxe-compatible /api/system/pause & /resume)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include <stdio.h>

namespace hc {

enum PauseAction {
    PAUSE_ACT_NONE = 0,
    PAUSE_ACT_SHUTDOWN,  // cut ASIC power/clocks & disconnect pools (web UI stays alive)
    PAUSE_ACT_RESTART    // flush settings/history & restart to cleanly re-init ASIC hardware
};

struct PauseState {
    bool schedPaused = false;
    bool apiPaused = false;
    int64_t pausedSinceUs = 0;
    char info[40] = "";

    bool isPaused() const { return schedPaused || apiPaused; }

    // API POST /api/system/pause
    // Returns PAUSE_ACT_SHUTDOWN if transitioning from running -> paused; PAUSE_ACT_NONE if already paused.
    PauseAction requestApiPause(int64_t nowUs, bool alreadyShutdown)
    {
        if (apiPaused) return PAUSE_ACT_NONE;
        bool wasPaused = isPaused();
        apiPaused = true;
        if (!wasPaused) pausedSinceUs = nowUs;
        snprintf(info, sizeof(info), "API paused");
        if (wasPaused || alreadyShutdown) return PAUSE_ACT_NONE;
        return PAUSE_ACT_SHUTDOWN;
    }

    // API POST /api/system/resume
    // Returns PAUSE_ACT_RESTART if device was paused or shut down and should resume cleanly.
    PauseAction requestApiResume(bool currentlyShutdown)
    {
        bool needResume = isPaused() || currentlyShutdown;
        apiPaused = false;
        schedPaused = false;
        info[0] = '\0';
        return needResume ? PAUSE_ACT_RESTART : PAUSE_ACT_NONE;
    }

    // Periodic schedule evaluation (service task, every 15 s)
    PauseAction evaluateSchedule(bool pauseActive, const char *name, int endMin, int64_t nowUs, bool alreadyShutdown)
    {
        if (pauseActive && !schedPaused) {
            if (apiPaused) {
                // Already paused via API; remember schedule is also active
                schedPaused = true;
                return PAUSE_ACT_NONE;
            }
            if (alreadyShutdown) return PAUSE_ACT_NONE;
            snprintf(info, sizeof(info), "%.20s until %02d:%02d",
                     name && name[0] ? name : "pause", (endMin / 60) % 24, endMin % 60);
            schedPaused = true;
            pausedSinceUs = nowUs;
            return PAUSE_ACT_SHUTDOWN;
        }
        if (!pauseActive && schedPaused) {
            schedPaused = false;
            if (apiPaused) {
                // Explicit API pause remains active until /api/system/resume
                snprintf(info, sizeof(info), "API paused");
                return PAUSE_ACT_NONE;
            }
            // Boot-loop guard: never restart sooner than 60 s after pause began
            if (nowUs - pausedSinceUs < 60LL * 1000000LL) {
                schedPaused = true; // retry on next tick
                return PAUSE_ACT_NONE;
            }
            info[0] = '\0';
            return PAUSE_ACT_RESTART;
        }
        return PAUSE_ACT_NONE;
    }
};

} // namespace hc
