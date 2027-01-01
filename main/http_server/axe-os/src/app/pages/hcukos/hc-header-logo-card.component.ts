// hcukOS beta6 - custom web header logo (replaces the HashChaserUK banner at the top of the web UI)
import { Component, OnInit } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { HcLogos, HcService } from './hc.service';

@Component({
  selector: 'hc-header-logo-card',
  template: `
  <nb-card class="hc-card" *ngIf="logos">
    <nb-card-header class="hc-title">Custom header logo
      <span class="hc-badge" [class.hc-badge-gold]="logos.headerCustom">{{ logos.headerCustom ? 'custom' : 'HashChaserUK (default)' }}</span>
    </nb-card-header>
    <nb-card-body>
      <p class="hc-hint">
        Replaces the HashChaserUK banner at the top of the web UI. Any picture works: your browser scales it to about 48 px high and sends a small
        PNG / WebP / JPEG (max {{ logos.headerMaxBytes | number }} bytes). It is stored on the miner and kept across restarts and updates.
        The hcukOS · IxTech · NerdOS credits in the footer and on the System page always stay.
      </p>
      <div class="hc-warn" *ngIf="!logos.supported">This miner's flash is too small for custom logos.</div>
      <div class="hc-actions">
        <img *ngIf="preview" class="hc-logo-prev hc-logo-prev-header" [src]="preview" alt="header logo preview" />
        <label class="hc-file-btn">
          <input type="file" accept="image/png,image/jpeg,image/webp,image/gif,image/bmp,image/svg+xml" (change)="pick($event)" [disabled]="busy || !logos.supported" />
          Choose logo…
        </label>
        <button nbButton size="small" status="warning" *ngIf="blob" [disabled]="busy" (click)="upload()">Upload ({{ blob.size | number }} bytes)</button>
        <button nbButton size="small" status="basic" *ngIf="logos.headerCustom && !blob" [disabled]="busy" (click)="reset()">Reset to HashChaserUK</button>
      </div>
      <!-- rc8: hide the header logo (default: shown). Stored on the miner and included in the settings backup. -->
      <div class="hc-actions" style="margin-top:.5rem">
        <nb-checkbox [checked]="!!logos.headerHidden" (checkedChange)="setHidden($event)" [disabled]="busy">Hide header logo</nb-checkbox>
        <span class="hc-hint" style="margin:0">Hides the banner at the top of every page. The hcukOS wordmark stays.</span>
      </div>
    </nb-card-body>
  </nb-card>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcHeaderLogoCardComponent implements OnInit {
  logos?: HcLogos;
  preview = '';
  blob?: Blob;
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
        if (!this.blob) this.preview = r.logos?.headerCustom ? '/api/v2/hc/logo/header?v=' + r.logos.headerKey : '';
      },
      error: () => {},
    });
  }

  async pick(ev: Event) {
    const f = (ev.target as HTMLInputElement).files?.[0];
    if (!f || !this.logos) return;
    try {
      const b = await shrinkToBlob(f, 48 * 2, 600, this.logos.headerMaxBytes);
      this.blob = b;
      this.preview = URL.createObjectURL(b);
    } catch (e: any) { this.blob = undefined; this.toastr.danger(e.message, 'Logo'); }
  }

  private announce(key: number) { window.dispatchEvent(new CustomEvent('hc-header-logo', { detail: key })); }

  upload() {
    if (!this.blob) return;
    const b = this.blob;
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.uploadHeaderLogo(b, totp)),
      switchMap(() => this.hc.getSplash()),
    ).subscribe({
      next: r => {
        this.busy = false; this.blob = undefined; this.logos = r.logos;
        if (!r.logos?.headerCustom) {
          this.announce(0);
          this.preview = '';
          this.toastr.danger('Upload reported OK but the stored header logo was not found in flash', 'Web');
          return;
        }
        this.announce(r.logos.headerKey);
        this.preview = '/api/v2/hc/logo/header?v=' + r.logos.headerKey;
        this.toastr.success('Header logo saved', 'Web');
      },
      error: e => { this.busy = false; this.toastr.danger('Upload failed: ' + this.errText(e), 'Error'); },
    });
  }

  setHidden(on: boolean) {
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.hideHeaderLogo(on, totp)),
    ).subscribe({
      next: r => {
        this.busy = false; this.logos = r.logos || this.logos;
        window.dispatchEvent(new CustomEvent('hc-header-logo', { detail: { key: this.logos?.headerCustom ? this.logos.headerKey : 0, hidden: !!this.logos?.headerHidden } }));
        this.toastr.success(on ? 'Header logo hidden' : 'Header logo shown', 'Web');
      },
      error: e => { this.busy = false; this.toastr.danger('Could not change the header logo: ' + this.errText(e), 'Error'); this.load(); },
    });
  }

  reset() {
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.resetHeaderLogo(totp)),
    ).subscribe({
      next: () => { this.busy = false; this.announce(0); this.preview = ''; this.toastr.success('HashChaserUK banner restored', 'Web'); this.load(); },
      error: e => { this.busy = false; this.toastr.danger('Reset failed: ' + this.errText(e), 'Error'); },
    });
  }
}

/** scales an image to at most maxH x maxW (keeping the aspect ratio) and encodes it under maxBytes (PNG, then WebP / JPEG) */
async function shrinkToBlob(file: Blob, maxH: number, maxW: number, maxBytes: number): Promise<Blob> {
  const url = URL.createObjectURL(file);
  try {
    const img = await new Promise<HTMLImageElement>((res, rej) => {
      const i = new Image(); i.onload = () => res(i); i.onerror = () => rej(new Error('Could not decode this image')); i.src = url;
    });
    let scale = Math.min(1, maxH / img.naturalHeight, maxW / img.naturalWidth);
    for (let attempt = 0; attempt < 6; attempt++) {
      const w = Math.max(1, Math.round(img.naturalWidth * scale)), h = Math.max(1, Math.round(img.naturalHeight * scale));
      const c = document.createElement('canvas'); c.width = w; c.height = h;
      c.getContext('2d')!.drawImage(img, 0, 0, w, h);
      const tries: [string, number?][] = [['image/png'], ['image/webp', 0.9], ['image/jpeg', 0.85], ['image/webp', 0.7]];
      for (const [type, q] of tries) {
        const b = await new Promise<Blob | null>(r => c.toBlob(r, type, q));
        if (b && b.type === type && b.size <= maxBytes) return b;
      }
      scale *= 0.7;
    }
    throw new Error('Image is too detailed to fit in ' + maxBytes + ' bytes, use a simpler or smaller one');
  } finally { URL.revokeObjectURL(url); }
}
