// hcukOS - Best Shares page (1D / 1W / 1M / 1Y / All Time + top shares)
import { Component, OnDestroy, OnInit } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { Subscription, interval, startWith, switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { HcBest, HcService, HcShare, HcSlot, formatDiff, formatTs, workerLabel } from './hc.service';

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
  private sub?: Subscription;

  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService) {}

  ngOnInit(): void {
    this.hc.getPools().subscribe({ next: r => this.slots = r.slots, error: () => {} });
    this.sub = interval(15000).pipe(startWith(0), switchMap(() => this.hc.getBest())).subscribe({
      next: b => this.best = b,
      error: e => this.toastr.danger('Could not load best shares: ' + e.message, 'Error'),
    });
  }
  ngOnDestroy(): void { this.sub?.unsubscribe(); }

  get cards(): { label: string; share: HcShare; all?: boolean }[] {
    if (!this.best) return [];
    const w = this.best.windows;
    return [
      { label: '1 Day', share: w.day }, { label: '1 Week', share: w.week }, { label: '1 Month', share: w.month },
      { label: '1 Year', share: w.year }, { label: 'All Time', share: w.allTime, all: true },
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

  /** daily bests oldest -> newest as bar heights (log10 scale, min 6%) */
  get dailyChart(): { s: HcShare; h: number; top: boolean; label: string }[] {
    const d = (this.best?.daily || []).filter(x => x && x.diff > 0).slice().sort((a, b) => a.ts - b.ts);
    if (!d.length) return [];
    const logs = d.map(x => Math.log10(x.diff));
    const max = Math.max(...logs), min = Math.min(...logs) - 0.5;
    const span = Math.max(0.5, max - min);
    const best = Math.max(...d.map(x => x.diff));
    return d.map((s, i) => ({
      s, h: Math.max(6, Math.round((logs[i] - min) / span * 100)), top: s.diff === best,
      label: new Date(s.ts * 1000).toLocaleDateString('en-GB', { day: '2-digit', month: 'short', timeZone: 'Europe/London' }),
    }));
  }

  reset() {
    if (!confirm('Reset ALL best-share history including All Time?')) return;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.resetBest(totp)),
      switchMap(() => this.hc.getBest()),
    ).subscribe({
      next: b => { this.best = b; this.toastr.success('Best-share history reset', 'Best Shares'); },
      error: e => this.toastr.danger('Reset failed: ' + e.message, 'Error'),
    });
  }
}
