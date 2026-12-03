// hcukOS - Best Shares page (last 24 h / 7 / 30 / 365 days / all time, top shares, beta5: uptime, CSV export, odds)
import { Component, OnDestroy, OnInit } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { Subscription, interval, startWith, switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { HcBest, HcPoolStatus, HcService, HcShare, HcSlot, SPLIT_COLORS, blockChance, formatDiff, formatGh, formatTs, formatUptime, oddsLabel, workerLabel } from './hc.service';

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
  pools: HcPoolStatus[] = [];
  private sub?: Subscription;
  private sub2?: Subscription;

  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService) {}

  ngOnInit(): void {
    this.hc.getPools().subscribe({ next: r => this.slots = r.slots, error: () => {} });
    this.sub = interval(15000).pipe(startWith(0), switchMap(() => this.hc.getBest())).subscribe({
      next: b => this.best = b,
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
  uptimeTitle(s: HcShare): string { return s && s.uptimeS ? 'miner uptime when the share was found' : 'recorded before hcukOS beta5 - uptime unknown'; }

  /** beta5: CSV of every stored share: date, difficulty, worker, pool, uptime. Never a wallet address. */
  exportCsv() {
    const rows = (this.best?.history?.length ? this.best.history : [...(this.best?.top || []), ...(this.best?.daily || [])])
      .filter(s => s && s.diff > 0);
    const seen = new Set<string>();
    const q = (v: string) => /[",\n]/.test(v) ? '"' + v.replace(/"/g, '""') + '"' : v;
    const lines = ['date_utc,date_london,difficulty,worker,pool,uptime_s,uptime'];
    for (const s of rows.sort((a, b) => b.ts - a.ts)) {
      const k = s.ts + ':' + s.diff;
      if (seen.has(k)) continue;
      seen.add(k);
      const iso = s.ts ? new Date(s.ts * 1000).toISOString() : '';
      const lon = s.ts ? formatTs(s.ts) : '';
      const w = s.workerKnown || s.worker ? workerLabel(s, 'default') : '';
      lines.push([iso, q(lon), Math.round(s.diff).toString(), q(w), q(this.poolName(s)), (s.uptimeS || 0) ? String(s.uptimeS) : '',
        s.uptimeS ? formatUptime(s.uptimeS) : '—'].join(','));
    }
    const blob = new Blob([lines.join('\r\n') + '\r\n'], { type: 'text/csv' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = `hcukos-best-shares-${new Date().toISOString().slice(0, 10)}.csv`;
    document.body.appendChild(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(a.href), 2000);
  }

  get cards(): { label: string; share: HcShare; all?: boolean }[] {
    if (!this.best) return [];
    const w = this.best.windows;
    return [
      { label: 'Last 24 hours', share: w.day }, { label: 'Last 7 days', share: w.week }, { label: 'Last 30 days', share: w.month },
      { label: 'Last 365 days', share: w.year }, { label: 'All time', share: w.allTime, all: true },
    ];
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
    if (!confirm('Reset the ALL TIME best share?\n\nThis erases your all-time record (and the stock best difficulty). It cannot be undone.')) return;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.resetBestAllTime(totp)),
      switchMap(() => this.hc.getBest()),
    ).subscribe({
      next: b => { this.best = b; this.toastr.success('All-time best reset', 'Best Shares'); },
      error: e => this.toastr.danger('Reset failed: ' + e.message, 'Error'),
    });
  }

  reset() {
    if (!confirm('Reset the best-share history (day/week/month/year windows and Top Shares)?\n\nThe All Time best is kept.')) return;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.resetBest(totp)),
      switchMap(() => this.hc.getBest()),
    ).subscribe({
      next: b => { this.best = b; this.toastr.success('Best-share history reset', 'Best Shares'); },
      error: e => this.toastr.danger('Reset failed: ' + e.message, 'Error'),
    });
  }
}
