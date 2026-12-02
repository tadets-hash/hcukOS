// hcukOS - Pools page (6 slots, base pool profile, live split)
import { Component, OnDestroy, OnInit } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { Subscription, interval, switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { SystemService } from '../../services/system.service';
import { HcProfile, HcService, HcSlot, HcStatus, formatGh } from './hc.service';

@Component({
  selector: 'hc-pools',
  templateUrl: './hc-pools.component.html',
  styleUrls: ['./hcukos.scss'],
})
export class HcPoolsComponent implements OnInit, OnDestroy {
  loaded = false;
  enabled = false;
  originalEnabled = false;
  slots: HcSlot[] = [];
  base!: HcProfile;
  status?: HcStatus;
  saving = false;
  restartRequired = false;
  formatGh = formatGh;
  private sub?: Subscription;

  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService,
              private systemService: SystemService) {}

  ngOnInit(): void {
    this.load();
    this.sub = interval(5000).pipe(switchMap(() => this.hc.getStatus())).subscribe({
      next: r => this.status = r.status, error: () => {},
    });
  }
  ngOnDestroy(): void { this.sub?.unsubscribe(); }

  load() {
    this.hc.getPools().subscribe({
      next: r => {
        this.enabled = this.originalEnabled = r.enabled;
        this.slots = r.slots.map(s => ({ ...s, password: '' }));
        this.base = r.base;
        this.status = r.status;
        this.loaded = true;
      },
      error: e => this.toastr.danger('Could not load pools: ' + e.message, 'Error'),
    });
  }

  role(slot: number): string {
    const p = this.base;
    if (!p) return '';
    const s = this.slots.find(x => x.slot === slot);
    if (s && (!s.enabled || !s.url)) return 'unused';
    if (p.primary === slot) return 'primary';
    if (p.mode === 1 && p.overflow === slot) return 'overflow';
    if (p.primaryBackups.includes(slot) || (p.mode === 1 && p.overflowBackups.includes(slot))) return 'backup';
    return 'spare';
  }

  online(slot: number): boolean {
    return !!this.status?.activeSlots?.includes(slot);
  }

  get p1Pct(): number {
    if (!this.status) return 100;
    return this.status.lockedMode ? Math.round((this.status.pool1Permille ?? 1000) / 10) : 100;
  }

  save() {
    const slots = this.slots.map(s => {
      const o: any = { slot: s.slot, name: s.name, url: s.url, port: +s.port, user: s.user, tls: !!s.tls,
                       enonceSubscribe: !!s.enonceSubscribe, enabled: !!s.enabled };
      if (s.password) o.password = s.password;
      return o;
    });
    const body = { enabled: this.enabled, slots, base: this.base };
    this.saving = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.savePools(body, totp)),
    ).subscribe({
      next: r => {
        this.saving = false;
        this.restartRequired = this.restartRequired || !!r?.restartRequired;
        this.toastr.success(this.restartRequired ? 'Saved — restart required to switch the pool manager' : 'Saved', 'Pools');
        this.load();
      },
      error: e => { this.saving = false; this.toastr.danger('Save failed: ' + e.message, 'Error'); },
    });
  }

  restart() {
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code', { disableOtp: true }).pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.systemService.restart('', totp)),
    ).subscribe({
      next: () => this.toastr.success('Restarting…', 'System'),
      error: () => this.toastr.danger('Restart failed', 'Error'),
    });
  }
}
