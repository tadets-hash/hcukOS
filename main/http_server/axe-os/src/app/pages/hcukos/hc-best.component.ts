// hcukOS - Best Shares page (last 24 h / 7 / 30 / 365 days / all time, top shares, beta5: uptime, CSV export, odds)
import { Component, OnDestroy, OnInit } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { HcConfirmService } from './hc-confirm.component';
import { Subscription, interval, startWith, switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { HcBest, HcBlock, HcPoolStatus, HcService, HcShare, HcSlot, SPLIT_COLORS, UPTIME_INFO, blockChance, formatDiff, formatGh, formatTs, formatUptime, foundAfterReboot, oddsLabel, workerLabel, blockExplorerUrl } from './hc.service';

@Component({
  selector: 'hc-best',
  templateUrl: './hc-best.component.html',
  styleUrls: ['./hcukos.scss'],
})
export class HcBestComponent implements OnInit, OnDestroy {
  best?: HcBest;
  slots: HcSlot[] = [];
  formatDiff = formatDiff;
  formatTs = formatTs;
  formatGh = formatGh;
  oddsLabel = oddsLabel;
  formatUptime = formatUptime;
  uptimeInfo = UPTIME_INFO;
  topLimit = 10;
  pools: HcPoolStatus[] = [];
  private sub?: Subscription;
  private sub2?: Subscription;
  minerHost = '';

  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService, private askYes: HcConfirmService) {}

  /** rc.2 (item 10): clickable block heights */
  mempoolBase = '';
  heightUrl(coin: string | undefined, height: number, hash?: string): string { return blockExplorerUrl(coin, height, this.mempoolBase, hash); }
  shortHash(h?: string): string { return h && h.length > 14 ? h.slice(0, 8) + '…' + h.slice(-6) : (h || '—'); }
  private autoStatus = new Map<string, 'confirmed' | 'orphaned'>();
  private verifiedKeys = new Set<string>();

  blockStatus(b: HcBlock): 'pending' | 'confirmed' | 'orphaned' {
    if (b.status === 'confirmed' || b.status === 'orphaned') return b.status;
    const k = (b.blockHash || '') + ':' + b.height;
    return this.autoStatus.get(k) || 'pending';
  }

  private verifyBlocksClientSide(blocks: HcBlock[]) {
    for (const b of blocks) {
      if (!b.blockHash || b.status === 'confirmed' || b.status === 'orphaned') continue;
      const k = b.blockHash + ':' + b.height;
      if (this.verifiedKeys.has(k)) continue;
      const c = (b.coin || '').toUpperCase();
      let url = '';
      if (c === 'BTC') {
        const base = (this.mempoolBase || '').trim().replace(/\/+$/, '') || 'https://mempool.space';
        url = base + '/api/block/' + b.blockHash + '/status';
      } else if (c === 'FB') {
        url = 'https://mempool.fractalbitcoin.io/api/block/' + b.blockHash + '/status';
      }
      if (!url) continue;
      this.verifiedKeys.add(k);
      fetch(url).then(r => r.ok ? r.json() : null).then(d => {
        if (d && typeof d.in_best_chain === 'boolean') {
          this.autoStatus.set(k, d.in_best_chain ? 'confirmed' : 'orphaned');
        }
      }).catch(() => {});
    }
  }

  cycleBlockStatus(b: HcBlock) {
    const cur = this.blockStatus(b);
    const next: 'pending' | 'confirmed' | 'orphaned' = cur === 'pending' ? 'confirmed' : (cur === 'confirmed' ? 'orphaned' : 'pending');
    this.otpAuth.ensureOtp$('/api/v2/hc/best/block-status', 'Block status', 'Save manual block status override.').subscribe((res: EnsureOtpResult) => {
      this.hc.setBlockStatus(b.ts, b.height, next, res.totp).subscribe({
        next: () => { b.status = next; this.toastr.success('Block status set to ' + next, 'Blocks found'); },
        error: e => this.toastr.danger(e?.error || e?.message || 'Failed to save status', 'Error'),
      });
    });
  }

  clearBlocksFound() {
    this.askYes.ask('Clear Blocks Found', 'This clears ONLY the Blocks Found list and counter. Your Best Shares, Top 100, and daily history are NOT affected.', true).subscribe(yes => {
      if (!yes) return;
      this.otpAuth.ensureOtp$('/api/v2/hc/best/clear-blocks', 'Clear Blocks Found', 'Enter TOTP to clear the Blocks Found list.').subscribe((res: EnsureOtpResult) => {
        this.hc.clearBlocksFound(res.totp).subscribe({
          next: () => {
            if (this.best?.v2) { this.best.v2.blocks = []; this.best.v2.blockTotal = 0; }
            this.toastr.success('Blocks Found list cleared', 'Blocks found');
          },
          error: e => this.toastr.danger(e?.error || e?.message || 'Failed to clear blocks', 'Error'),
        });
      });
    });
  }

  ngOnInit(): void {
    this.hc.getMempoolBase().subscribe({ next: b => this.mempoolBase = b, error: () => {} });
    this.hc.getPools().subscribe({ next: r => this.slots = r.slots, error: () => {} });
    // item 28: the CSV export carries the miner's hostname
    this.hc.getV2().subscribe({ next: v => this.minerHost = String(v?.hostname || v?.hostnamePreview || v?.minerNameClean || ''), error: () => {} });
    this.sub = interval(15000).pipe(startWith(0), switchMap(() => this.hc.getBest())).subscribe({
      next: b => { this.best = b; if (b?.v2?.blocks?.length) this.verifyBlocksClientSide(b.v2.blocks); },
      error: e => this.toastr.danger('Could not load best shares: ' + e.message, 'Error'),
    });
    this.sub2 = interval(15000).pipe(startWith(0), switchMap(() => this.hc.getStatus())).subscribe({
      next: r => this.pools = (r.status?.pools || []).filter(p => p.connection > 0),
      error: () => {},
    });
  }
  ngOnDestroy(): void { this.sub?.unsubscribe(); this.sub2?.unsubscribe(); }

  /** beta5: odds per pool (its own coin / network difficulty) at its current share of the hashrate vs its job's network difficulty */
  get odds(): { rows: { pool: number; name: string; coin: string; gh: number; net: number; day: number; year: number; color: string }[];
                totalGh: number; day: number; year: number; expected: string } {
    const rows = this.pools.filter(p => (p.networkDifficulty || 0) > 0).map(p => {
      const h = (p.gh || 0) * 1e9, net = p.networkDifficulty || 0;
      return { pool: p.pool, name: p.name || p.host || 'Pool ' + p.pool, coin: p.coin || '?', gh: p.gh || 0, net,
        day: blockChance(h, net, 86400), year: blockChance(h, net, 365.25 * 86400), color: SPLIT_COLORS[p.pool - 1] };
    });
    const totalGh = rows.reduce((a, r) => a + r.gh, 0);
    // all pools mine the same chain: chance of any block = 1 - prod(1 - p_i)
    const day = 1 - rows.reduce((a, r) => a * (1 - r.day), 1);
    const year = 1 - rows.reduce((a, r) => a * (1 - r.year), 1);
    let expected = '—';
    if (day > 0) {
      const days = -1 / Math.log(1 - day);
      expected = days > 365.25 * 2 ? Math.round(days / 365.25).toLocaleString('en-GB') + ' years' : Math.round(days).toLocaleString('en-GB') + ' days';
    }
    return { rows, totalGh, day, year, expected };
  }

  /** beta5: uptime of the miner when the share was found; "—" for shares recorded before beta5 */
  uptime(s: HcShare): string { return s && s.diff ? formatUptime(s.uptimeS) : ''; }
  uptimeTitle(s: HcShare): string { return s && s.uptimeS ? foundAfterReboot(s.uptimeS) : 'recorded before hcukOS beta5 - uptime unknown'; }
  foundAfter(s: HcShare): string { return foundAfterReboot(s.uptimeS); }

  /** v2: worker name of a long-history record (index into best.workers) */
  workerName(idx?: number): string {
    const n = idx && this.best?.workers ? this.best.workers[idx - 1] : '';
    return n ? workerLabel({ diff: 1, ts: 0, pool: 0, slot: 0, worker: n }, 'default') : '—';
  }
  /** v2: top 100 (long history) with worker names resolved; falls back to the NVS top 10 */
  get topAll(): HcShare[] {
    const t = this.best?.v2?.top;
    if (!t || !t.length) return this.best?.top || [];
    return t.map(s => ({ ...s, worker: s.workerIdx && this.best?.workers ? this.best.workers[s.workerIdx - 1] : '', workerKnown: !!s.workerIdx }));
  }
  get topShown(): HcShare[] { return this.topAll.slice(0, this.topLimit); }
  reward(b: HcBlock): string {
    if (!b.rewardSat) return '—';
    const u = b.unitsPerCoin || 1e8;
    return (b.rewardSat / u).toLocaleString('en-GB', { maximumFractionDigits: 8 }) + ' ' + (b.coin || '');
  }

  /** beta5: CSV of every stored share: date, difficulty, worker, pool, uptime. Never a wallet address. */
  exportCsv() {
    const rows = (this.best?.history?.length ? this.best.history : [...(this.best?.top || []), ...(this.best?.daily || [])])
      .filter(s => s && s.diff > 0);
    const seen = new Set<string>();
    const q = (v: string) => /[",\n]/.test(v) ? '"' + v.replace(/"/g, '""') + '"' : v;
    const miner = this.minerHost || 'miner';
    const lines = ['type,date_utc,date_london,difficulty,coin,worker,pool,host,uptime_s,uptime,height,network_difficulty,reward,miner'];
    for (const b of (this.best?.v2?.blocks || [])) {
      const iso = b.ts ? new Date(b.ts * 1000).toISOString() : '';
      lines.push(['block', iso, q(b.ts ? formatTs(b.ts) : ''), Math.round(b.diff).toString(), q(b.coin || '?'), q(this.workerName(b.workerIdx)),
        q(b.slot ? 'P' + b.slot : ''), q(b.host || ''), b.uptimeS ? String(b.uptimeS) : '', b.uptimeS ? formatUptime(b.uptimeS) : '—',
        b.height ? String(b.height) : '', Math.round(b.netDiff).toString(), q(this.reward(b)), q(miner)].join(','));
    }
    for (const s of this.topAll) {
      const k = s.ts + ':' + s.diff;
      if (seen.has(k)) continue;
      seen.add(k);
      rows.push(s);
    }
    seen.clear();
    for (const s of rows.sort((a, b) => b.ts - a.ts)) {
      const k = s.ts + ':' + s.diff;
      if (seen.has(k)) continue;
      seen.add(k);
      const iso = s.ts ? new Date(s.ts * 1000).toISOString() : '';
      const lon = s.ts ? formatTs(s.ts) : '';
      const w = s.workerKnown || s.worker ? workerLabel(s, 'default') : '';
      lines.push(['share', iso, q(lon), Math.round(s.diff).toString(), q(s.coin || '?'), q(w), q(this.poolName(s)), q(s.host || ''),
        (s.uptimeS || 0) ? String(s.uptimeS) : '', s.uptimeS ? formatUptime(s.uptimeS) : '—', '', '', '', q(miner)].join(','));
    }
    const blob = new Blob([lines.join('\r\n') + '\r\n'], { type: 'text/csv' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    const d = new Date();
    const ymd = `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, '0')}-${String(d.getDate()).padStart(2, '0')}`;
    const safe = miner.replace(/[^A-Za-z0-9-]+/g, '-').replace(/^-+|-+$/g, '') || 'miner';
    a.download = `hcukos-best-shares-${safe}-${ymd}.csv`;
    document.body.appendChild(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(a.href), 2000);
  }

  /** v2: 24 h, 7 d, 30 d (precise rolling windows), 60 .. 330 d every 30 days (daily long history), one year, all time */
  /** v2: whole days covered by the flash daily record */
  get daysRecorded(): number {
    const o = this.best?.v2?.oldestDay || 0;
    const now = this.best?.now || Math.floor(Date.now() / 1000);
    return o ? Math.max(1, Math.floor((now - o) / 86400) + 1) : 0;
  }
  get cards(): { label: string; share: HcShare; all?: boolean; filling?: boolean; days?: number; dim?: boolean }[] {
    if (!this.best) return [];
    const w = this.best.windows;
    const out: { label: string; share: HcShare; all?: boolean; filling?: boolean; days?: number; dim?: boolean }[] = [
      { label: 'Last 24 hours', share: w.day }, { label: 'Last 7 days', share: w.week }, { label: 'Last 30 days', share: w.month, days: 30 },
    ];
    // item 19: worker + uptime stored with each daily best (v2 final); unknown stays "—"
    const who = (r: { workerIdx?: number; uptimeS?: number }): Partial<HcShare> => ({
      workerIdx: r.workerIdx, worker: r.workerIdx && this.best?.workers ? this.best.workers[r.workerIdx - 1] : '',
      workerKnown: !!r.workerIdx, uptimeS: r.uptimeS,
    });
    // item 27: a 30-day+ card stays dimmed until the previous milestone of saved history is reached
    const recorded = this.daysRecorded;
    const dimFor = (d: number, prev: number) => recorded < prev;
    out[2].dim = recorded < 7; // the 30-day card lights up at 7 days of history
    const v2 = this.best.v2;
    const now = this.best.now || Math.floor(Date.now() / 1000);
    const oldest = v2?.oldestDay || 0;
    for (let d = 60; d <= 330; d += 30) {
      const r = v2?.days?.find(x => x.days === d);
      const share: HcShare = r && r.diff > 0 ? { diff: r.diff, ts: r.ts, pool: 0, slot: r.slot, coin: r.coin, host: r.host, ...who(r) }
        : { diff: 0, ts: 0, pool: 0, slot: 0 };
      // a longer window can never be below a shorter one (the 30 d card uses the precise rolling ring)
      const best = share.diff >= (w.month?.diff || 0) ? share : w.month;
      out.push({ label: `Last ${d} days`, share: best, days: d, filling: !oldest || now - oldest < d * 86400, dim: dimFor(d, d - 30) });
    }
    const y = v2?.days?.find(x => x.days === 365);
    const ys: HcShare = y && y.diff > (w.year?.diff || 0) ? { diff: y.diff, ts: y.ts, pool: 0, slot: y.slot, coin: y.coin, host: y.host, ...who(y) } : w.year;
    out.push({ label: 'One year', share: ys, days: 365, filling: !oldest || now - oldest < 365 * 86400, dim: dimFor(365, 330) });
    out.push({ label: 'All time', share: w.allTime, all: true });
    return out;
  }

  get dailySorted(): HcShare[] {
    return (this.best?.daily || []).slice().sort((a, b) => b.ts - a.ts);
  }

  /** slot name as configured (never the username / wallet) */
  private slotLabel(s: HcShare): string {
    const slot = this.slots.find(x => x.slot === s.slot);
    return (slot && slot.name) || s.poolName || (slot ? slot.url : '') || '';
  }
  /** "P{slot}" - the pool number the user configured (connection number only as a fallback) */
  poolShort(s: HcShare): string {
    if (!s || !s.diff) return '';
    return 'P' + (s.slot || s.pool);
  }
  poolName(s: HcShare): string {
    if (!s || !s.diff) return '';
    const name = this.slotLabel(s);
    return name ? `${this.poolShort(s)} · ${name}` : this.poolShort(s);
  }
  poolTitle(s: HcShare): string { return this.poolName(s); }
  /** worker part only (after the last dot); "default" without one; "—" for shares recorded before beta4 */
  worker(s: HcShare): string {
    if (!s || !s.diff) return '';
    if (!s.workerKnown && !s.worker) return '—';
    return workerLabel(s, 'default');
  }
  workerTitle(s: HcShare): string {
    if (!s || !s.diff) return '';
    if (!s.workerKnown && !s.worker) return 'Recorded before hcukOS beta4 - worker unknown';
    return 'Worker: ' + workerLabel(s, 'default');
  }

  /** last 31 calendar days in Europe/London, oldest first. h = bar height % on a log10 difficulty scale. */
  get dailyChart(): { s: HcShare | null; h: number; top: boolean; label: string; fullLabel: string; xTick: boolean }[] {
    return this.dailyChartModel().days;
  }
  get dailyChartAxis(): { y: number; label: string }[] { return this.dailyChartModel().axis; }
  get dailyChartAria(): string {
    const top = this.dailyChart.find(d => d.top);
    const v = top && top.s ? formatDiff(top.s.diff) : '—';
    return 'Best share difficulty for each of the last 31 days, log scale. Highest: ' + v;
  }

  private dailyChartModel(): {
    days: { s: HcShare | null; h: number; top: boolean; label: string; fullLabel: string; xTick: boolean }[];
    axis: { y: number; label: string }[];
  } {
    const empty = { days: [], axis: [] };
    const shares = (this.best?.daily || []).filter(x => x && x.diff > 0);
    const byDay = new Map<string, HcShare>();
    for (const s of shares) {
      const k = this.londonYmd(s.ts);
      const prev = byDay.get(k);
      if (!prev || s.diff > prev.diff) byDay.set(k, s);
    }
    const today = this.londonYmd(Math.floor(Date.now() / 1000));
    const days: string[] = [];
    for (let i = 30; i >= 0; i--) days.push(this.addDaysYmd(today, -i));
    const present = days.map(k => byDay.get(k) || null);
    const vals = present.filter((s): s is HcShare => !!s);
    if (!vals.length) return empty;
    const logs = vals.map(s => Math.log10(s.diff));
    const minLog = Math.min(...logs) - 0.5;
    const maxLog = Math.max(...logs);
    const span = Math.max(0.5, maxLog - minLog);
    const yOf = (diff: number) => Math.max(0, Math.min(100, (Math.log10(diff) - minLog) / span * 100));
    const best = Math.max(...vals.map(s => s.diff));
    const short = (ymd: string, ts?: number) => {
      const d = ts ? new Date(ts * 1000) : new Date(ymd + 'T12:00:00Z');
      return d.toLocaleDateString('en-GB', { day: 'numeric', month: 'short', timeZone: ts ? 'Europe/London' : 'UTC' });
    };
    const out = present.map((s, i) => ({
      s,
      h: s ? Math.max(6, Math.round(yOf(s.diff))) : 0,
      top: !!s && s.diff === best,
      label: short(days[i], s?.ts),
      fullLabel: s ? this.formatTs(s.ts) : short(days[i]) + ' · no share',
      xTick: i === 0 || i === 30 || i % 5 === 0,
    }));
    const axis: { y: number; label: string }[] = [];
    const startExp = Math.floor(minLog);
    const endExp = Math.ceil(maxLog);
    for (let e = startExp; e <= endExp; e++) {
      for (const m of [1, 2, 5]) {
        const v = m * Math.pow(10, e);
        const y = yOf(v);
        if (y < 2 || y > 98) continue;
        axis.push({ y, label: formatDiff(v).replace(/\.0+(?=[kMGTP]|$)/, '') });
      }
    }
    return { days: out, axis };
  }

  /** YYYY-MM-DD in Europe/London */
  private londonYmd(ts: number): string {
    return new Date(ts * 1000).toLocaleDateString('en-CA', { timeZone: 'Europe/London' });
  }
  private addDaysYmd(ymd: string, delta: number): string {
    const [y, m, d] = ymd.split('-').map(Number);
    const dt = new Date(Date.UTC(y, m - 1, d + delta));
    return dt.toISOString().slice(0, 10);
  }

  /** beta6: separate button + confirm, clears the all-time best only */
  resetAllTime() {
    this.askYes.ask('Reset the ALL TIME best share?', 'This erases your all-time record (and the stock best difficulty). It cannot be undone.', true).subscribe(yes => {
    if (!yes) return;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.resetBestAllTime(totp)),
      switchMap(() => this.hc.getBest()),
    ).subscribe({
      next: b => { this.best = b; this.toastr.success('All-time best reset', 'Best Shares'); },
      error: e => this.toastr.danger('Reset failed: ' + e.message, 'Error'),
    });
    });
  }

  /** alpha.3: danger button - wipes the period cards (24 h … One Year) and the daily history as well */
  resetHistory() {
    this.askYes.ask('Wipe the period history?', 'This erases the 24 h … 330 d / One Year cards, the daily history and the Top Shares. ' +
      'The All Time best and Blocks Found are kept. It cannot be undone.', true).subscribe(yes => {
    if (!yes) return;
    this.askYes.ask('Last check', 'Really wipe the period cards and daily history?', true).subscribe(yes2 => {
    if (!yes2) return;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.resetBestHistory(totp)),
      switchMap(() => this.hc.getBest()),
    ).subscribe({
      next: b => { this.best = b; this.toastr.success('Period history wiped', 'Best Shares'); },
      error: e => this.toastr.danger('Reset failed: ' + e.message, 'Error'),
    });
    }); });
  }

  reset() {
    this.askYes.ask('Reset best shares?', 'This clears the Top Shares list and the session best only. The period cards (24 h … One Year, All Time), the daily history and Blocks Found are kept.').subscribe(yes => {
    if (!yes) return;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.resetBest(totp)),
      switchMap(() => this.hc.getBest()),
    ).subscribe({
      next: b => { this.best = b; this.toastr.success('Top shares and session best reset', 'Best Shares'); },
      error: e => this.toastr.danger('Reset failed: ' + e.message, 'Error'),
    });
    });
  }
}
