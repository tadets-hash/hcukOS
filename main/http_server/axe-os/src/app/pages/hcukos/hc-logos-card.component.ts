// hcukOS beta6 - LCD home logo (the logo box on the LCD Home screen): upload, live apply, reset
import { Component, OnInit } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { HcLogos, HcService, imageToRgb565, rgb565ToDataUrl } from './hc.service';

@Component({
  selector: 'hc-logos-card',
  template: `
  <nb-card class="hc-card" *ngIf="logos">
    <nb-card-header class="hc-title">LCD Home logo
      <span class="hc-badge" [class.hc-badge-gold]="logos.homeCustom">{{ logos.homeCustom ? 'custom' : 'HashChaserUK (default)' }}</span>
    </nb-card-header>
    <nb-card-body>
      <p class="hc-hint">
        The logo box on the right of the LCD Home screen ({{ logos.homeW }}×{{ logos.homeH }} px). Your browser resizes the picture to that
        size (PNG, JPG, BMP or WebP). It is applied to the running LCD within a few seconds (no reboot), kept across restarts and
        firmware updates, and "Reset" brings back the HashChaserUK logo. A custom Home logo is what that box shows; splash images no longer
        replace it (the "logo tile" slideshow is used only when this is the default HashChaserUK logo).
        The hcukOS screens are not built in safe mode, so this logo is not shown there (the stock screens have no logo box).
      </p>
      <div class="hc-warn" *ngIf="!logos.supported">This miner's flash is too small for custom logos.</div>
      <div class="hc-actions">
        <img *ngIf="preview" class="hc-logo-prev" [src]="preview" [width]="logos.homeW" [height]="logos.homeH" alt="home logo preview" />
        <label class="hc-file-btn">
          <input type="file" accept=".png,.jpg,.jpeg,.bmp,.webp,image/png,image/jpeg,image/bmp,image/webp" (change)="pick($event)" [disabled]="busy || !logos.supported" />
          Choose logo…
        </label>
        <button nbButton size="small" status="warning" *ngIf="pending" [disabled]="busy" (click)="upload()">Upload &amp; apply</button>
        <button nbButton size="small" status="basic" *ngIf="logos.homeCustom && !pending" [disabled]="busy" (click)="reset()">Reset to HashChaserUK</button>
      </div>
    </nb-card-body>
  </nb-card>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcLogosCardComponent implements OnInit {
  logos?: HcLogos;
  preview = '';
  pending?: Uint8Array;
  busy = false;

  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService) {}
  ngOnInit() { this.load(); }

  private errText(e: any): string {
    const x = e?.error;
    if (typeof x === 'string' && x.trim()) return x;
    if (x && typeof x === 'object' && (x.message || x.error)) return String(x.message || x.error);
    return e?.message || 'unknown error';
  }

  load() {
    this.hc.getSplash().subscribe({
      next: r => {
        this.logos = r.logos;
        if (r.logos?.homeCustom && !this.pending) {
          this.hc.getHomeLogoRaw().subscribe({
            next: buf => this.preview = rgb565ToDataUrl(buf, r.logos!.homeW, r.logos!.homeH), error: () => {} });
        } else if (!r.logos?.homeCustom && !this.pending) { this.preview = ''; }
      },
      error: () => {},
    });
  }

  async pick(ev: Event) {
    const f = (ev.target as HTMLInputElement).files?.[0];
    if (!f || !this.logos) return;
    try {
      const r = await imageToRgb565(f, this.logos.homeW, this.logos.homeH, 'contain', '#0b1f3f');
      this.pending = r.data; this.preview = r.previewUrl;
    } catch (e: any) { this.toastr.danger(e.message, 'Logo'); }
  }

  upload() {
    if (!this.pending) return;
    const data = this.pending;
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.uploadHomeLogo(data, totp)),
      switchMap(r => {
        if (!r?.ok || !r.logos?.homeCustom) {
          throw { error: 'the miner did not store the logo in flash' };
        }
        this.logos = r.logos;
        return this.hc.getHomeLogoRaw();
      }),
    ).subscribe({
      next: buf => {
        this.busy = false;
        const got = new Uint8Array(buf);
        let same = got.length === data.length;
        if (same) for (let i = 0; i < data.length; i++) if (got[i] !== data[i]) { same = false; break; }
        this.pending = undefined;
        if (!same) {
          this.toastr.danger('Upload reported OK but the stored image does not match what was sent', 'LCD');
        } else {
          this.toastr.success('Home logo saved and applied to the running LCD', 'LCD');
        }
        this.load();
      },
      error: e => { this.busy = false; this.toastr.danger('Upload failed: ' + this.errText(e), 'Error'); },
    });
  }

  reset() {
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.resetHomeLogo(totp)),
    ).subscribe({
      next: () => { this.busy = false; this.pending = undefined; this.toastr.success('HashChaserUK logo restored', 'LCD'); this.load(); },
      error: e => { this.busy = false; this.toastr.danger('Reset failed: ' + this.errText(e), 'Error'); },
    });
  }
}
