// hcukOS beta5 - quiet hours: LCD off on a weekly schedule (Europe/London time, like schedules).
// NerdQX: the backlight is switched (no PWM), so "dim" is not possible, and the board has no LEDs
// of its own - quiet hours turn the LCD off. A button press wakes it for 30 s.
import { Component, OnInit } from '@angular/core';
import { SystemService } from '../../services/system.service';
import { NbToastrService } from '@nebular/theme';
import { switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { DAY_NAMES, HcQuiet, HcService, hhmmToMin, minToHHMM } from './hc.service';

@Component({
  selector: 'hc-quiet-card',
  template: `
  <nb-card class="hc-card" *ngIf="q">
    <nb-card-header class="hc-title">Quiet hours
      <span class="hc-badge" [class.hc-badge-primary]="q.active">{{ q.active ? 'active now' : (q.enabled ? 'scheduled' : 'off') }}</span>
    </nb-card-header>
    <nb-card-body>
      <div class="hc-form-row"><nb-toggle [(ngModel)]="q.enabled">Turn the LCD off during quiet hours</nb-toggle></div>
      <div class="hc-form-row">
        <label>Days</label>
        <div class="hc-days">
          <button nbButton size="tiny" *ngFor="let d of dayNames; let i = index" [status]="hasDay(i) ? 'primary' : 'basic'" (click)="toggleDay(i)">{{ d }}</button>
        </div>
      </div>
      <div class="hc-form-row">
        <label>From · to (Europe/London)</label>
        <input nbInput type="time" fieldSize="small" [(ngModel)]="startStr">
        <span>→</span>
        <input nbInput type="time" fieldSize="small" [(ngModel)]="endStr">
      </div>
      <div class="hc-form-row"><nb-checkbox [(ngModel)]="q.wakeOnBlock">Wake the LCD for a POSSIBLE BLOCK! alert</nb-checkbox></div>
      <div class="hc-form-row"><nb-checkbox [(ngModel)]="q.wakeOnBest">Wake the LCD for a new highest difficulty share</nb-checkbox></div>
      <div class="hc-hint">The {{ modelLabel }} backlight is on/off only (no dimming) and the board has no status LEDs, so quiet hours switch the
        LCD off. Pressing the button shows it for 30 seconds. Mining is not affected. Overnight windows (e.g. 23:00 → 07:00) belong to the start day.</div>
      <div class="hc-actions"><button nbButton size="small" status="primary" [disabled]="saving" (click)="save()">Save quiet hours</button></div>
    </nb-card-body>
  </nb-card>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcQuietCardComponent implements OnInit {
  q?: HcQuiet;
  startStr = '23:00';
  endStr = '07:00';
  saving = false;
  dayNames = DAY_NAMES;

  modelLabel = 'miner'; // rc.4 (item 6): the board's device model, e.g. "NerdQAxe++"

  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService,
              private systemService: SystemService) {}

  ngOnInit(): void {
    this.load();
    this.systemService.getInfo().subscribe({
      next: (r: any) => { const m = String(r?.deviceModel || '').trim(); if (m) this.modelLabel = m; },
      error: () => {},
    });
  }
  load() {
    this.hc.getQuiet().subscribe({
      next: q => { q.wakeOnBest = !!q.wakeOnBest; this.q = q; this.startStr = minToHHMM(q.start); this.endStr = minToHHMM(q.end % 1440); },
      error: e => this.toastr.danger('Could not load quiet hours: ' + e.message, 'Error'),
    });
  }
  hasDay(d: number) { return ((this.q?.days || 0) >> d) & 1; }
  toggleDay(d: number) { if (this.q) this.q.days ^= (1 << d); }
  save() {
    if (!this.q) return;
    const body: HcQuiet = { enabled: this.q.enabled, days: this.q.days, start: hhmmToMin(this.startStr), end: hhmmToMin(this.endStr), wakeOnBlock: this.q.wakeOnBlock, wakeOnBest: !!this.q.wakeOnBest };
    this.saving = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.saveQuiet(body, totp)),
    ).subscribe({
      next: () => { this.saving = false; this.toastr.success('Quiet hours saved', 'Quiet hours'); setTimeout(() => this.load(), 1500); },
      error: e => { this.saving = false; this.toastr.danger('NOT saved: ' + e.message + ' (your changes are still in the form)', 'Error'); },
    });
  }
}
