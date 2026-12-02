// hcukOS - Best Shares page (1D / 1W / 1M / 1Y / All Time + top shares)
import { Component, OnDestroy, OnInit } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { Subscription, interval, startWith, switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { HcBest, HcService, HcShare, HcSlot, formatDiff, formatTs } from './hc.service';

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

  poolName(s: HcShare): string {
    if (!s || !s.diff) return '';
    const slot = this.slots.find(x => x.slot === s.slot);
    const name = slot ? (slot.name || slot.url) : (s.slot ? `slot ${s.slot}` : '');
    return name ? `${name} (P${s.pool})` : `Pool ${s.pool}`;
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
