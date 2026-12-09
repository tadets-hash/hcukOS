# hcukOS v2.0.0-alpha.1: test checklist (NerdQX "Tabit" first)

Already checked off-device: NerdQX, NerdQAxe++ and NerdOCTAXE-γ builds; all unit tests (37 + 81 + 32 + 71 + beta5 212 +
beta6 151 + beta6.1 129 + v2 102 checks); LCD screens in the LVGL simulator; web UI against a mock API; QR codes decoded.

## After the web update
- [ ] System shows `hcukOS v2.0.0-alpha.1`; pools, schedules, WiFi and logos are still there.
- [ ] Best Shares: 15 cards with ticker + host; the 60 d+ cards show your old best (copied from NVS) and "filling · N of D days".
- [ ] Restart the miner → the cards and Top 100 are the same (flash history).
- [ ] Alerts → **Simulate block alert** → LCD "POSSIBLE BLOCK!", web toast, webhook (if set). Best Shares unchanged.
- [ ] Top shares: Show more adds 10 rows. CSV export has `type` = share / top / block rows.
- [ ] Chart: 30D range draws (needs the clock; hourly points appear over the next hours).
- [ ] Rejected stems appear on the chart when the pool rejects shares.

## Pools / schedules
- [ ] Pools page: an extra pool with TLS / ESub / Verify set saves and comes back after reload; a backup too.
- [ ] Verify mode "Addr + fee" with a low fee % on a pool you don't own the address of → pool shows a verify failure (Force = blocks it).
- [ ] Base profile with 2-decimal shares (e.g. 33.33 / 33.33 / 33.34) saves and the dashboard shows the same numbers.
- [ ] A short **Pause hashing** schedule slot (e.g. 5 min): ASICs off, LCD "HASHING PAUSED … until hh:mm", web still reachable;
      mining comes back at the end of the slot.

## Miner
- [ ] Miner name "Tabit" → restart → pool workers show `wallet.Tabit` (pools typed as `wallet.worker` keep their worker),
      router shows hostname `Tabit`, the web banner shows "Tabit".
- [ ] Auto reboot: set 1 h, wait → miner restarts once after 1 h uptime; set it back to off.
- [ ] Settings → Release & Update: "No hcukOS releases found" while the repo is private; ticking "Show official NerdQAxe
      releases" shows the warning (do not install).
- [ ] System → Buy me a coffee: QR scans as `chasingtheblocks@mannabitcoin.com`, Copy works.

## LCD
- [ ] After boot: Stats screen. Button 1 cycles Stats → Price → Logo → (Pool link) → Home → Pools → Temps → Best → stock screens.
- [ ] Price screen shows the GBP price within ~5 min (Coinbase), block height from the pool job; an unknown coin shows "no … spot price".
- [ ] Rotation toggle (Settings, next to Automatic Screen Shutdown) rotates the screens; pressing the button pauses it.
- [ ] Pool QR link set → POOL LINK screen with a QR your phone opens; empty → no QR screen.

## NerdQAxe++ (if available)
- [ ] Same web update with the ++ files. Mining, fans, voltage regulator readings OK; hcukOS screens build (Splash Images → Running LCD).
