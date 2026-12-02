// hcukOS - custom LCD boot splash images (converted in the browser to the LCD's native RGB565)
import { Component, OnInit } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { HcService, HcSplashInfo, imageToRgb565, rgb565ToDataUrl } from './hc.service';

interface SlotUi {
  slot: number;
  valid: boolean;
  stored?: string;          // preview of the image stored on the miner
  pending?: Uint8Array;     // converted, not uploaded yet
  pendingPreview?: string;
  fileName?: string;
}

@Component({
  selector: 'hc-splash',
  templateUrl: './hc-splash.component.html',
  styleUrls: ['./hcukos.scss'],
})
export class HcSplashComponent implements OnInit {
  info?: HcSplashInfo;
  slots: SlotUi[] = [];
  fit: 'cover' | 'contain' = 'cover';
  busy = false;
  mode = 0;
  fixedSlot = 1;
  readonly defaultSplash = 'assets/hcukos/lcd-splash-default.jpg';

  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService) {}

  ngOnInit(): void { this.load(); }

  load() {
    this.hc.getSplash().subscribe({
      next: info => {
        this.info = info;
        this.mode = info.mode;
        this.fixedSlot = info.fixedSlot || 1;
        this.slots = info.slots.map(s => ({ slot: s.slot, valid: s.valid }));
        for (const s of this.slots) {
          if (!s.valid) continue;
          this.hc.getSplashRaw(s.slot).subscribe({
            next: buf => s.stored = rgb565ToDataUrl(buf, info.width, info.height), error: () => {},
          });
        }
      },
      error: e => this.toastr.danger('Could not load splash info: ' + e.message, 'Error'),
    });
  }

  get validCount(): number { return this.slots.filter(s => s.valid).length; }

  async pick(s: SlotUi, ev: Event) {
    const input = ev.target as HTMLInputElement;
    const file = input.files?.[0];
    input.value = '';
    if (!file || !this.info) return;
    if (!/\.(png|jpe?g|bmp)$/i.test(file.name) && !/^image\/(png|jpeg|bmp|x-ms-bmp)$/.test(file.type)) {
      this.toastr.warning('Please choose a PNG, JPG or BMP image', 'Splash');
      return;
    }
    try {
      const r = await imageToRgb565(file, this.info.width, this.info.height, this.fit);
      s.pending = r.data; s.pendingPreview = r.previewUrl; s.fileName = file.name;
    } catch (e: any) {
      this.toastr.danger(e?.message || 'Conversion failed', 'Splash');
    }
  }

  upload(s: SlotUi) {
    if (!s.pending) return;
    const data = s.pending;
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.uploadSplash(s.slot, data, totp)),
    ).subscribe({
      next: () => {
        this.busy = false;
        s.stored = s.pendingPreview; s.valid = true; s.pending = undefined; s.pendingPreview = undefined;
        this.toastr.success(`Image ${s.slot} stored — shown on the next boot`, 'Splash');
        this.load();
      },
      error: e => { this.busy = false; this.toastr.danger('Upload failed: ' + (e.error || e.message), 'Error'); },
    });
  }

  remove(s: SlotUi) {
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.deleteSplash(s.slot, totp)),
    ).subscribe({
      next: () => { this.busy = false; this.toastr.success(`Image ${s.slot} deleted`, 'Splash'); this.load(); },
      error: e => { this.busy = false; this.toastr.danger('Delete failed: ' + e.message, 'Error'); },
    });
  }

  saveMode() {
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.setSplashMode(this.mode, this.fixedSlot, totp)),
    ).subscribe({
      next: () => { this.busy = false; this.toastr.success('Saved — applies on the next boot', 'Splash'); this.load(); },
      error: e => { this.busy = false; this.toastr.danger('Save failed: ' + e.message, 'Error'); },
    });
  }

  restoreDefault() {
    if (!confirm('Delete all custom splash images and go back to the hcukOS splash?')) return;
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.resetSplash(totp)),
    ).subscribe({
      next: () => { this.busy = false; this.toastr.success('Default hcukOS splash restored', 'Splash'); this.load(); },
      error: e => { this.busy = false; this.toastr.danger('Reset failed: ' + e.message, 'Error'); },
    });
  }
}
