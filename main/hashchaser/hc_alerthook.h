// hcukOS v2.0.0-alpha.3 - outbound alert (webhook) logic, pure C++ (host-testable)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// alpha.2 and before: the webhook send was a single fire-and-forget attempt and a skipped send
// (webhook off, "Send POSSIBLE BLOCK!" unticked, no URL) left no trace anywhere, so a real block
// could reach the LCD but silently not the phone. Now:
//   - hookGate(): the one place that decides if an alert type is sent, with a reason when it is not
//   - the reason is returned by "Simulate block alert" and shown in the Alerts card
//   - HookQueue: blocks are never displaced by best-share messages and are retried with back-off
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "hc_core.h"

namespace hc {

struct HookCfg {
    bool hook = false;       // master switch "Webhook"
    bool hookBlock = true;   // "Send POSSIBLE BLOCK!"
    bool hookBest = true;    // "Send NEW BEST"
    bool urlSet = false;
};

enum HookGate : uint8_t { HG_SEND = 0, HG_OFF_WEBHOOK, HG_OFF_TYPE, HG_NO_URL };

inline HookGate hookGate(const HookCfg &c, int alertType)
{
    if (!c.hook) return HG_OFF_WEBHOOK;
    if (alertType == ALERT_POSSIBLE_BLOCK && !c.hookBlock) return HG_OFF_TYPE;
    if ((alertType == ALERT_BEST_ALL || alertType == ALERT_BEST_24H) && !c.hookBest) return HG_OFF_TYPE;
    if (!c.urlSet) return HG_NO_URL;
    return HG_SEND;
}

inline const char *hookGateText(HookGate g, int alertType)
{
    switch (g) {
    case HG_SEND: return "queued for the webhook";
    case HG_OFF_WEBHOOK: return "not sent: the Webhook switch is off";
    case HG_OFF_TYPE:
        return alertType == ALERT_POSSIBLE_BLOCK ? "not sent: \"Send POSSIBLE BLOCK!\" is unticked"
                                                 : "not sent: \"Send NEW BEST\" is unticked";
    default: return "not sent: no webhook URL stored";
    }
}

// text of a webhook message; coin and pool name identify the connection that found it
inline void formatHookText(char *out, size_t len, int type, const char *host, const char *coin, const char *d1,
                           const char *d2, const char *pool, const char *worker, const char *uptime,
                           const char *version)
{
    const char *p = pool && pool[0] ? pool : "pool";
    const char *c = coin && coin[0] ? coin : "?";
    const char *w = worker && worker[0] ? worker : "default";
    if (type == ALERT_POSSIBLE_BLOCK)
        snprintf(out, len, "POSSIBLE BLOCK! %s: %s share %s >= network %s on %s (worker %s). Check your pool to confirm.",
                 host, c, d1, d2, p, w);
    else if (type == ALERT_TEST)
        snprintf(out, len, "hcukOS test alert from %s (%s)", host, version);
    else
        snprintf(out, len, "NEW BEST (%s) %s: %s %s (previous %s) on %s, worker %s, uptime %s",
                 type == ALERT_BEST_ALL ? "all time" : "24 hours", host, c, d1, d2, p, w, uptime);
}

// ---------------------------------------------------------------- queue with priority and retries
struct HookJob {
    char text[320];
    uint8_t type = 0;
    uint8_t attempts = 0;   // sends tried so far
    uint32_t dueS = 0;      // not before (monotonic seconds)
    bool valid = false;
};

inline bool hookIsCritical(int type) { return type == ALERT_POSSIBLE_BLOCK; }
inline int hookMaxAttempts(int type) { return hookIsCritical(type) ? 6 : 3; }
// seconds to wait after failed attempt number `attempt` (1 = first failure)
inline uint32_t hookBackoffS(int attempt)
{
    static const uint32_t d[] = {5, 15, 60, 180, 600};
    int i = attempt - 1;
    if (i < 0) i = 0;
    if (i > 4) i = 4;
    return d[i];
}

template <int N>
struct HookQueue {
    HookJob job[N];

    int size() const { int n = 0; for (int i = 0; i < N; i++) n += job[i].valid; return n; }

    // returns false only when the message had to be dropped
    bool push(const char *text, int type, uint32_t nowS)
    {
        int slot = -1;
        for (int i = 0; i < N; i++) if (!job[i].valid) { slot = i; break; }
        if (slot < 0) {
            // full: displace the oldest non-critical job; a critical one displaces nothing critical
            for (int i = 0; i < N; i++)
                if (!hookIsCritical(job[i].type) && (slot < 0 || job[i].dueS < job[slot].dueS)) slot = i;
            if (slot < 0) {
                if (!hookIsCritical(type)) return false;
                for (int i = 0; i < N; i++) if (slot < 0 || job[i].dueS < job[slot].dueS) slot = i; // oldest critical
            } else if (!hookIsCritical(type) && hookIsCritical(job[slot].type)) {
                return false;
            }
        }
        HookJob &j = job[slot];
        snprintf(j.text, sizeof(j.text), "%s", text);
        j.type = (uint8_t) type;
        j.attempts = 0;
        j.dueS = nowS;
        j.valid = true;
        return true;
    }

    // oldest due job (critical first); copies it out and frees the slot
    bool popDue(uint32_t nowS, HookJob &out)
    {
        int best = -1;
        for (int i = 0; i < N; i++) {
            if (!job[i].valid || (int32_t) (nowS - job[i].dueS) < 0) continue;
            if (best < 0 || (hookIsCritical(job[i].type) && !hookIsCritical(job[best].type)) ||
                (hookIsCritical(job[i].type) == hookIsCritical(job[best].type) && job[i].dueS < job[best].dueS))
                best = i;
        }
        if (best < 0) return false;
        out = job[best];
        job[best].valid = false;
        return true;
    }

    // a send failed: put it back with back-off. false = gave up (attempts used up).
    bool retry(HookJob &j, uint32_t nowS)
    {
        j.attempts++;
        if (j.attempts >= hookMaxAttempts(j.type)) return false;
        for (int i = 0; i < N; i++) {
            if (!job[i].valid) {
                job[i] = j;
                job[i].dueS = nowS + hookBackoffS(j.attempts);
                job[i].valid = true;
                return true;
            }
        }
        return false;
    }
};

// HTTP result classification: true = delivered, retry = worth another attempt
inline bool hookDelivered(bool transportOk, int status) { return transportOk && status >= 200 && status < 300; }
inline bool hookRetryable(bool transportOk, int status)
{
    if (!transportOk) return true;
    return status == 408 || status == 429 || status >= 500;
}

} // namespace hc
