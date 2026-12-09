# hcukOS v2.0.0-alpha.1: changes

Branch `hashchaser-v2.0.0-alpha.1` (from 333d582 = v1.0.0-alpha.1 + README fix). Version string `hcukOS v2.0.0-alpha.1`.
Targets: **NerdQX** (main test device "Tabit") and **NerdQAxe++** (`BOARD=NERDQAXEPLUS2`, rev 5.x / 6.x, rev 7 TPS546 detected at run time).
Pre-release: test it on one miner first.

## Fixes
1. **Block-found alert.** Until now the network difficulty was only passed to the alert check for shares above 1e9, so a block on a
   coin whose network difficulty is below 1e9 (AUR, PPC, NMC, LCC … solo) never raised **POSSIBLE BLOCK!** (the Test button used
   another path and still worked). It is now always passed (`hc::alertNetDiff`). Unit test with a fake AUR-like block
   (nbits 0x1b00ffff → network difficulty 65 536): old logic = no alert, new logic = POSSIBLE BLOCK.
   **Alerts → Simulate block alert** pushes a fake block through the real alert path (LCD, web toast, webhook); nothing is
   submitted and no history is written.
2. **Rejected-shares chart** checked with a burst of fake rejects (stacked stems, per-pool tooltips) in 1H…30D.

## Best shares (persisted in flash)
3. Cards: 24 h, 7 d, 30 d, 60 – 330 d (every 30 d), one year and all time, each with **ticker** and **pool host**. A daily
   record is kept in a new flash area `hc_hist` (0xFC4000, 2 × 16 KB A/B copies with CRC; written at most every 5 min, at
   once for a new all-time best, and before restart / auto reboot / OTA restart). It survives reboots and OTA updates.
   Cards beyond the recorded days say "filling · N of D days recorded". On the first v2 boot the existing NVS best records
   are copied in, so nothing starts at zero.
4. Uptime wording: "Found 44m after the miner last rebooted" with an ⓘ note.
5. **Ticker** column in Top shares and in the 31-day table.
6. **Top 100** shares: 10 shown, **Show more** adds 10.
7. **Blocks Found** table, and block rows in the CSV export (type column; the CSV also has the top 100).

## Charts, dashboard, pools
8. Temperature/hashrate chart: **30D** range (hourly averages; total + temperatures, no per-pool split — that is not kept for 30 days).
9. Pool cards: name in its P-colour, bigger/bolder bottom row, pool difficulty and best in the pool colour.
10. Every extra pool **and backup** now has the full field set: protocol (SV1), host, port, user, password, TLS, enonce
    subscribe and **coinbase verification** (mode, max fee %, force). Pools 1/2 keep using the stock verification settings;
    the others use their own keys. Backups default to verification off.
    *Behaviour change:* with the multi-pool manager on, verification follows the **slot/backup** that is connected, not the
    raw connection numbers 1/2.
16. Percentages with **2 decimals**; the last enabled pool takes the remainder so the total is exactly 100.00 % ("Normalise to 100.00 %").
17. **Pause hashing** schedule slots: in the slot, the ASICs are switched off (same as the stock shutdown); the LCD shows
    "HASHING PAUSED · <slot> until hh:mm". Mining restarts when the slot ends (at least 60 s after it began).

## Miner
11. **Miner name** (Settings → hcukOS · miner): appended to every pool user as `wallet.name`, used as the network hostname
    (letters, digits, "-") and shown in the web banner between the logo and the theme menu. A pool user that already
    contains a `.` (`wallet.workername`) is used **exactly as typed**. Needs a restart.
12. **Auto reboot** every 1 – 5000 h of uptime, off by default (best shares and history are saved first).
14. **Updater**: lists **hcukOS** releases (`tadets-hash/hcukOS`) by default. "Show official NerdQAxe releases" switches to
    the upstream list with an overwrite warning and a confirm dialog. While the hcukOS repo is private (GitHub answers 404),
    it says "No hcukOS releases found" — update with the .bin files instead.
15. **Buy me a coffee ☕** card (System page): Lightning address QR for `chasingtheblocks@mannabitcoin.com` (drawn offline as SVG,
    verified with zbarimg), copy button and the disclaimer. No payment or network calls.
18. **LCD**: three new screens — **Stats** (hashrate, session/all-time best, ASIC/VR °C, fan), **Price** (Coinbase public spot price
    of the main pool's coin in GBP/USD/EUR + block height from the pool job; "no X-GBP spot price on Coinbase" otherwise) and
    **Logo + hashrate**. Auto-rotate toggle + seconds next to "Automatic Screen Shutdown" on the Settings page. Button 1 still
    cycles all screens; rotation pauses while you use the button. The price fetch only runs while the hcukOS LCD screens are on.
22. **Pool QR link**: paste any link (e.g. your pool's stats page) and the LCD gets a POOL LINK screen with its QR code. Empty by default.

## Targets
19. **NerdQAxe++** (rev 5.1 / 6.1, same 320×170 ST7789 LCD and the same display driver as the NerdQX): everything fits and is built
    in full (app 0x3665F0, 15 % free). The hcukOS screens and features are not NerdQX-specific; only the NerdQX colour theme is.
    Not tested on ++ hardware yet.

## Stratum V2
21. Not added to the multi-pool manager: there it would need a second job/share path per slot and could not be verified here
    against a real SV2 pool. The protocol column shows **SV1** (fixed). The stock experimental SV2 option (Settings → Stratum,
    pools 1/2, multi-pool manager off) is untouched and off by default. The V1 code (`stratum_task`, `stratum_api`) is unchanged
    apart from the hcukOS user-agent version string.

## Flash layout
New `hc_hist` partition entry (data 0x41, 0xFC4000, 0x8000). Accessed by raw address like the splash/logo areas, so an OTA
update from v1 (which keeps the old partition table) works the same. The factory-reset image now blanks up to 0xFCC000.
