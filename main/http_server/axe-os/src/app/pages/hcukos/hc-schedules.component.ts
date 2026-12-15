// hcukOS - Schedules page (weekday + time window, Europe/London incl. BST)
import { Component, OnInit } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { DAY_NAMES, HcProfile, HcSchedule, HcService, HcSlot, HcStatus, hhmmToMin, minToHHMM, profileForSave } from './hc.service';

interface UiSchedule extends HcSchedule { startStr: string; endStr: string; }
/** item 12a */
export interface HcPerf { name: string; enabled: boolean; days: number; start: number; end: number; frequency: number; coreVoltage: number; pause?: boolean; }
interface UiPerf extends HcPerf { startStr: string; endStr: string; }

@Component({
  selector: 'hc-schedules',
  templateUrl: './hc-schedules.component.html',
  styleUrls: ['./hcukos.scss'],
})
export class HcSchedulesComponent implements OnInit {
  loaded = false;
  schedules: UiSchedule[] = [];
  slots: HcSlot[] = [];
  status?: HcStatus;
  /** item 11: 4 on the NerdQAxe++, 6 on the NerdQX (from the status, additive field) */
  get maxPools(): number { return this.status?.maxPools || 6; }
  max = 8;
  perf: UiPerf[] = [];
  perfMax = 4;
  saving = false;
  dayNames = DAY_NAMES;

  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService) {}

  ngOnInit(): void { this.load(); }

  load() {
    this.hc.getPools().subscribe({ next: r => this.slots = r.slots, error: () => {} });
    this.hc.getSchedules().subscribe({
      next: r => {
        this.schedules = r.schedules.map(s => ({ ...s, startStr: minToHHMM(s.start), endStr: minToHHMM(s.end),
          profile: s.profile || this.defaultProfile() }));
        this.max = r.maxSchedules;
        this.status = r.status;
        this.perf = ((r as any).perfSchedules || []).map((s: HcPerf) => ({ ...s, startStr: minToHHMM(s.start), endStr: minToHHMM(s.end) }));
        this.perfMax = (r as any).maxPerfSchedules || 4;
        this.loaded = true;
      },
      error: e => this.toastr.danger('Could not load schedules: ' + e.message, 'Error'),
    });
  }

  defaultProfile(): HcProfile {
    return { percent: [60, 40, 0, 0, 0, 0], poolOn: [true, true, false, false, false, false] };
  }

  add() {
    if (this.schedules.length >= this.max) return;
    this.schedules.push({
      name: this.schedules.length ? `Turbo ${this.schedules.length + 1}` : 'Turbo', enabled: false, days: 0x7f,
      start: 22 * 60, end: 7 * 60, startStr: '22:00', endStr: '07:00',
      frequency: this.status?.baseFrequency || 0, coreVoltage: this.status?.baseCoreVoltage || 0,
      profile: this.defaultProfile(),
    });
  }

  addPerf() {
    if (this.perf.length >= this.perfMax) return;
    this.perf.push({ name: `Profile ${this.perf.length + 1}`, enabled: false, days: 0x7f, start: 22 * 60, end: 7 * 60,
      startStr: '22:00', endStr: '07:00', frequency: this.status?.baseFrequency || 0, coreVoltage: this.status?.baseCoreVoltage || 0, pause: false });
  }
  removePerf(i: number) { this.perf.splice(i, 1); }

  remove(i: number) { this.schedules.splice(i, 1); }

  hasDay(s: { days: number }, d: number) { return (s.days >> d) & 1; }
  toggleDay(s: { days: number }, d: number) { s.days ^= (1 << d); }

  warn(s: { frequency: number; coreVoltage: number }): string {
    if (!this.status) return '';
    const w: string[] = [];
    if (s.frequency && s.frequency > this.status.maxFrequency) w.push(`frequency will be clamped to ${this.status.maxFrequency} MHz`);
    if (s.coreVoltage && s.coreVoltage > this.status.maxCoreVoltage) w.push(`voltage will be clamped to ${this.status.maxCoreVoltage} mV`);
    if (s.coreVoltage && s.coreVoltage < this.status.minCoreVoltage) w.push(`voltage will be raised to ${this.status.minCoreVoltage} mV`);
    return w.join(', ');
  }

  save() {
    const body = {
      schedules: this.schedules.map(s => ({
        name: s.name, enabled: s.enabled, days: s.days, start: hhmmToMin(s.startStr), end: hhmmToMin(s.endStr),
        frequency: +s.frequency || 0, coreVoltage: +s.coreVoltage || 0, profile: profileForSave(s.profile), pause: !!s.pause,
      })),
      perfSchedules: this.perf.map(s => ({
        name: s.name, enabled: s.enabled, days: s.days, start: hhmmToMin(s.startStr), end: hhmmToMin(s.endStr),
        frequency: +s.frequency || 0, coreVoltage: +s.coreVoltage || 0, pause: !!s.pause,
      })),
    };
    this.saving = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.saveSchedules(body, totp)),
    ).subscribe({
      next: () => { this.saving = false; this.toastr.success('Schedules saved (applied within ~15 s)', 'Schedules'); setTimeout(() => this.load(), 1500); },
      error: e => { this.saving = false; this.toastr.danger('NOT saved: ' + e.message + ' (your changes are still in the form)', 'Error'); },
    });
  }
}
