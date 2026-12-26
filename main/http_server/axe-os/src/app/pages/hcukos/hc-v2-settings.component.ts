// hcukOS v2 - miner name (wallet.name + hostname + banner), auto reboot, pool QR link (LCD), LCD price currency,
// LCD screen rotation (shown next to the stock "auto screen off" setting) and the "Buy me a coffee" card.
import { Component, Input, OnInit } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { HcService, HcV2Settings } from './hc.service';
import { loadPoolLinkOverridesText, savePoolLinkOverridesText } from './hc-pool-link';

@Component({
  selector: 'hc-v2-settings',
  template: `
  <nb-card class="hc-card" *ngIf="s">
    <nb-card-header class="hc-title">hcukOS · miner</nb-card-header>
    <nb-card-body>
      <div class="hc-form-row">
        <label>Miner name</label>
        <input nbInput fieldSize="small" maxlength="24" [(ngModel)]="s.minerName" placeholder="e.g. Tabit" style="max-width: 14rem" />
        <small class="hc-hint" *ngIf="clean">worker <code>wallet.{{ clean }}</code> · hostname <code>{{ host || '—' }}</code></small>
      </div>
      <div class="hc-hint">
        Added to every pool user as <code>wallet.name</code>, set as the miner's network hostname (letters, digits and "-") and shown in the
        banner. <b>Multi-pool:</b> to use a different worker name on one pool, type <code>wallet.workername</code> as that pool's user on the
        Pools page — a user that already has a <code>.worker</code> part is used exactly as typed (the miner name is not added).
        Changing it needs a restart (pool users and hostname are applied at connect / boot).
      </div>
      <div class="hc-form-row mt-2">
        <label>Auto reboot</label>
        <nb-toggle [(ngModel)]="arOn">every</nb-toggle>
        <input nbInput fieldSize="small" type="number" min="1" [max]="s.autoRebootMax || 5000" [(ngModel)]="arHours" [disabled]="!arOn" style="max-width: 6rem" />
        <span>hours</span>
        <small class="hc-hint">1 – {{ s.autoRebootMax || 5000 }} h of uptime, off by default. Best shares and history are saved first.</small>
      </div>
      <div class="hc-form-row mt-2">
        <label>Pool QR link</label>
        <input nbInput fieldSize="small" maxlength="200" [(ngModel)]="s.poolQrUrl" placeholder="paste any link, e.g. your pool stats page" style="min-width: 18rem; flex: 1" />
      </div>
      <div class="hc-hint">When set, the LCD gets a <b>POOL LINK</b> screen with this link as a QR code (after the logo screen, also in the rotation). Empty = no QR screen. Nothing is fetched from the link.</div>
      <div class="hc-form-row mt-2">
        <label>LCD price</label>
        <select class="hc-select" [(ngModel)]="s.priceCurrency">
          <option value="GBP">GBP</option><option value="USD">USD</option><option value="EUR">EUR</option></select>
        <small class="hc-hint">Coin price screen: Coinbase public spot price of the coin your main pool mines (every 5 min, only while the hcukOS LCD screens are on).</small>
      </div>
            <div class="hc-form-row mt-2" style="align-items:flex-start">
        <label style="padding-top:.3rem">Pool link overrides</label>
        <textarea nbInput fullWidth rows="2" [(ngModel)]="poolLinkOverrides"
                  placeholder="Optional: host:port=https://example.com/wallet/{address} (one per line, supports {address})"
                  style="min-width:18rem; flex:1; font-size:.78rem"></textarea>
      </div>
      <div class="hc-hint">Optional custom dashboard URL overrides for the Dashboard Pool Card quick link (saved per browser). Exact <code>host:port</code>, then <code>host</code>, or a bare URL with <code>&#123;address&#125;</code>.</div>
      <div class="hc-actions"><button type="button" nbButton size="small" status="primary" [disabled]="saving" (click)="save()">Save</button>
        <span class="hc-orange" *ngIf="restart"> Saved — restart the miner to apply the miner name.</span></div>
    </nb-card-body>
  </nb-card>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcV2SettingsComponent implements OnInit {
  s?: HcV2Settings;
  arOn = false;
  arHours = 24;
  saving = false;
  restart = false;
  poolLinkOverrides = loadPoolLinkOverridesText();
  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService) {}
  ngOnInit(): void { this.load(); }
  load() {
    this.hc.getV2().subscribe({
      next: s => { this.s = s; this.arOn = (s.autoRebootHours || 0) > 0; this.arHours = s.autoRebootHours || 24; },
      error: () => {},
    });
  }
  /** same rules as hc::sanitizeMinerName / sanitizeHostname */
  get clean(): string {
    let o = '';
    for (const c of (this.s?.minerName || '')) {
      if (o.length >= 24) break;
      if (/[A-Za-z0-9_-]/.test(c)) o += c; else if (c === ' ' && o) o += '-';
    }
    return o.replace(/-+$/, '');
  }
  get host(): string {
    let o = '';
    for (const c of this.clean) {
      if (o.length >= 32) break;
      if (/[A-Za-z0-9]/.test(c)) o += c; else if (o && !o.endsWith('-')) o += '-';
    }
    return o.replace(/-+$/, '');
  }
  save() {
    savePoolLinkOverridesText(this.poolLinkOverrides);
    if (!this.s) return;
    const h = Math.round(+this.arHours || 0);
    const max = this.s.autoRebootMax || 5000;
    if (this.arOn && (h < 1 || h > max)) { this.toastr.warning(`Auto reboot: 1 – ${max} hours`, 'hcukOS'); return; }
    const body: any = { minerName: this.s.minerName || '', autoRebootHours: this.arOn ? h : 0,
      poolQrUrl: (this.s.poolQrUrl || '').trim(), priceCurrency: this.s.priceCurrency || 'GBP' };
    this.saving = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.saveV2(body, totp)),
    ).subscribe({
      next: r => { this.saving = false; this.restart = this.restart || !!r?.restartRequired; this.toastr.success('Saved', 'hcukOS'); this.hc.notifyV2Changed(this.clean); this.load(); },
      error: e => { this.saving = false; this.toastr.danger('NOT saved: ' + e.message + ' (your changes are still in the form)', 'Error'); },
    });
  }
}

/** next to the stock "Auto screen off" checkbox: LCD screen rotation (stats / price / logo [/ pool link]) */
@Component({
  selector: 'hc-lcd-rotate',
  template: `
  <div class="hc-form-row" *ngIf="s">
    <nb-toggle [(ngModel)]="s.lcdRotate">Rotate the hcukOS LCD screens (stats · price · logo) every</nb-toggle>
    <input nbInput fieldSize="tiny" type="number" min="3" max="600" [(ngModel)]="s.lcdRotateSec" style="max-width: 5rem" /> s
    <button type="button" nbButton size="tiny" status="basic" [disabled]="saving" (click)="save()">Save rotation</button>
  </div>
  <div class="hc-hint" *ngIf="s">Stops while you use the button and starts again after the same time. Separate from the form's Save button.</div>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcLcdRotateComponent implements OnInit {
  s?: HcV2Settings;
  saving = false;
  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService) {}
  ngOnInit(): void { this.hc.getV2().subscribe({ next: s => this.s = s, error: () => {} }); }
  save() {
    if (!this.s) return;
    const sec = Math.max(3, Math.min(600, Math.round(+this.s.lcdRotateSec || 10)));
    this.saving = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.saveV2({ lcdRotate: !!this.s!.lcdRotate, lcdRotateSec: sec }, totp)),
    ).subscribe({
      next: () => { this.saving = false; this.s!.lcdRotateSec = sec; this.toastr.success('LCD rotation saved', 'hcukOS'); },
      error: e => { this.saving = false; this.toastr.danger('NOT saved: ' + e.message + ' (your changes are still in the form)', 'Error'); },
    });
  }
}

/** "Buy me a coffee" - Lightning address QR (generated offline from the address; no payment calls) */
@Component({
  selector: 'hc-coffee-card',
  template: `
  <nb-card class="hc-card hc-coffee">
    <nb-card-header class="hc-title">Buy me a coffee ☕</nb-card-header>
    <nb-card-body>
      <div class="hc-coffee-row">
        <svg class="hc-coffee-qr" viewBox="0 0 37 37" shape-rendering="crispEdges" role="img" aria-label="Lightning address QR code">
          <rect width="37" height="37" fill="#fff"/><path fill="#000" [attr.d]="qrPath"/></svg>
        <div class="hc-coffee-text">
          <div class="hc-stat-label">Lightning address</div>
          <div class="hc-coffee-addr"><code>{{ address }}</code>
            <button type="button" nbButton size="tiny" status="basic" (click)="copy()">{{ copied ? 'Copied' : 'Copy' }}</button></div>
          <p class="hc-hint mt-2">Donations are completely optional and just a thank-you. They don't add or unlock anything, because hcukOS is already fully unlocked.</p>
        </div>
      </div>
    </nb-card-body>
  </nb-card>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcCoffeeCardComponent {
  @Input() address = 'chasingtheblocks@mannabitcoin.com';
  copied = false;
  readonly qrPath = DONATE_QR_PATH;
  copy() {
    const done = () => { this.copied = true; setTimeout(() => this.copied = false, 2000); };
    if (navigator.clipboard && window.isSecureContext) { navigator.clipboard.writeText(this.address).then(done, () => this.fallbackCopy(done)); }
    else this.fallbackCopy(done);
  }
  private fallbackCopy(done: () => void) {
    const t = document.createElement('textarea');
    t.value = this.address; t.style.position = 'fixed'; t.style.opacity = '0';
    document.body.appendChild(t); t.select();
    try { document.execCommand('copy'); done(); } catch { /* the address stays selectable */ }
    t.remove();
  }
}

// QR code of "chasingtheblocks@mannabitcoin.com" (the same content as the supplied image), 29 modules + 4 quiet,
// generated with the firmware's qrcodegen (ECC M) - verified with zbarimg.
export const DONATE_QR_PATH = 'M4 4h1v1h-1zM5 4h1v1h-1zM6 4h1v1h-1zM7 4h1v1h-1zM8 4h1v1h-1zM9 4h1v1h-1zM10 4h1v1h-1zM12 4h1v1h-1zM13 4h1v1h-1zM14 4h1v1h-1zM15 4h1v1h-1zM16 4h1v1h-1zM17 4h1v1h-1zM18 4h1v1h-1zM19 4h1v1h-1zM21 4h1v1h-1zM22 4h1v1h-1zM26 4h1v1h-1zM27 4h1v1h-1zM28 4h1v1h-1zM29 4h1v1h-1zM30 4h1v1h-1zM31 4h1v1h-1zM32 4h1v1h-1zM4 5h1v1h-1zM10 5h1v1h-1zM14 5h1v1h-1zM16 5h1v1h-1zM19 5h1v1h-1zM21 5h1v1h-1zM24 5h1v1h-1zM26 5h1v1h-1zM32 5h1v1h-1zM4 6h1v1h-1zM6 6h1v1h-1zM7 6h1v1h-1zM8 6h1v1h-1zM10 6h1v1h-1zM12 6h1v1h-1zM14 6h1v1h-1zM16 6h1v1h-1zM17 6h1v1h-1zM21 6h1v1h-1zM22 6h1v1h-1zM23 6h1v1h-1zM24 6h1v1h-1zM26 6h1v1h-1zM28 6h1v1h-1zM29 6h1v1h-1zM30 6h1v1h-1zM32 6h1v1h-1zM4 7h1v1h-1zM6 7h1v1h-1zM7 7h1v1h-1zM8 7h1v1h-1zM10 7h1v1h-1zM13 7h1v1h-1zM14 7h1v1h-1zM16 7h1v1h-1zM19 7h1v1h-1zM20 7h1v1h-1zM21 7h1v1h-1zM22 7h1v1h-1zM26 7h1v1h-1zM28 7h1v1h-1zM29 7h1v1h-1zM30 7h1v1h-1zM32 7h1v1h-1zM4 8h1v1h-1zM6 8h1v1h-1zM7 8h1v1h-1zM8 8h1v1h-1zM10 8h1v1h-1zM15 8h1v1h-1zM19 8h1v1h-1zM20 8h1v1h-1zM22 8h1v1h-1zM26 8h1v1h-1zM28 8h1v1h-1zM29 8h1v1h-1zM30 8h1v1h-1zM32 8h1v1h-1zM4 9h1v1h-1zM10 9h1v1h-1zM12 9h1v1h-1zM13 9h1v1h-1zM15 9h1v1h-1zM16 9h1v1h-1zM17 9h1v1h-1zM18 9h1v1h-1zM20 9h1v1h-1zM26 9h1v1h-1zM32 9h1v1h-1zM4 10h1v1h-1zM5 10h1v1h-1zM6 10h1v1h-1zM7 10h1v1h-1zM8 10h1v1h-1zM9 10h1v1h-1zM10 10h1v1h-1zM12 10h1v1h-1zM14 10h1v1h-1zM16 10h1v1h-1zM18 10h1v1h-1zM20 10h1v1h-1zM22 10h1v1h-1zM24 10h1v1h-1zM26 10h1v1h-1zM27 10h1v1h-1zM28 10h1v1h-1zM29 10h1v1h-1zM30 10h1v1h-1zM31 10h1v1h-1zM32 10h1v1h-1zM15 11h1v1h-1zM17 11h1v1h-1zM22 11h1v1h-1zM23 11h1v1h-1zM24 11h1v1h-1zM4 12h1v1h-1zM6 12h1v1h-1zM10 12h1v1h-1zM11 12h1v1h-1zM13 12h1v1h-1zM14 12h1v1h-1zM16 12h1v1h-1zM17 12h1v1h-1zM19 12h1v1h-1zM20 12h1v1h-1zM24 12h1v1h-1zM27 12h1v1h-1zM30 12h1v1h-1zM32 12h1v1h-1zM6 13h1v1h-1zM7 13h1v1h-1zM9 13h1v1h-1zM12 13h1v1h-1zM16 13h1v1h-1zM20 13h1v1h-1zM22 13h1v1h-1zM23 13h1v1h-1zM24 13h1v1h-1zM26 13h1v1h-1zM27 13h1v1h-1zM31 13h1v1h-1zM32 13h1v1h-1zM5 14h1v1h-1zM10 14h1v1h-1zM14 14h1v1h-1zM16 14h1v1h-1zM17 14h1v1h-1zM18 14h1v1h-1zM20 14h1v1h-1zM21 14h1v1h-1zM23 14h1v1h-1zM24 14h1v1h-1zM27 14h1v1h-1zM28 14h1v1h-1zM32 14h1v1h-1zM4 15h1v1h-1zM5 15h1v1h-1zM7 15h1v1h-1zM8 15h1v1h-1zM12 15h1v1h-1zM14 15h1v1h-1zM15 15h1v1h-1zM16 15h1v1h-1zM18 15h1v1h-1zM19 15h1v1h-1zM20 15h1v1h-1zM23 15h1v1h-1zM24 15h1v1h-1zM25 15h1v1h-1zM26 15h1v1h-1zM27 15h1v1h-1zM28 15h1v1h-1zM29 15h1v1h-1zM31 15h1v1h-1zM5 16h1v1h-1zM6 16h1v1h-1zM7 16h1v1h-1zM10 16h1v1h-1zM11 16h1v1h-1zM12 16h1v1h-1zM17 16h1v1h-1zM18 16h1v1h-1zM20 16h1v1h-1zM24 16h1v1h-1zM26 16h1v1h-1zM27 16h1v1h-1zM29 16h1v1h-1zM31 16h1v1h-1zM32 16h1v1h-1zM4 17h1v1h-1zM6 17h1v1h-1zM7 17h1v1h-1zM8 17h1v1h-1zM13 17h1v1h-1zM15 17h1v1h-1zM17 17h1v1h-1zM18 17h1v1h-1zM23 17h1v1h-1zM24 17h1v1h-1zM26 17h1v1h-1zM27 17h1v1h-1zM30 17h1v1h-1zM32 17h1v1h-1zM7 18h1v1h-1zM10 18h1v1h-1zM12 18h1v1h-1zM13 18h1v1h-1zM14 18h1v1h-1zM19 18h1v1h-1zM22 18h1v1h-1zM23 18h1v1h-1zM25 18h1v1h-1zM26 18h1v1h-1zM27 18h1v1h-1zM30 18h1v1h-1zM32 18h1v1h-1zM5 19h1v1h-1zM8 19h1v1h-1zM9 19h1v1h-1zM13 19h1v1h-1zM14 19h1v1h-1zM15 19h1v1h-1zM16 19h1v1h-1zM17 19h1v1h-1zM20 19h1v1h-1zM22 19h1v1h-1zM25 19h1v1h-1zM26 19h1v1h-1zM29 19h1v1h-1zM4 20h1v1h-1zM6 20h1v1h-1zM7 20h1v1h-1zM10 20h1v1h-1zM11 20h1v1h-1zM12 20h1v1h-1zM13 20h1v1h-1zM15 20h1v1h-1zM16 20h1v1h-1zM17 20h1v1h-1zM20 20h1v1h-1zM23 20h1v1h-1zM24 20h1v1h-1zM26 20h1v1h-1zM27 20h1v1h-1zM29 20h1v1h-1zM31 20h1v1h-1zM6 21h1v1h-1zM8 21h1v1h-1zM13 21h1v1h-1zM14 21h1v1h-1zM15 21h1v1h-1zM19 21h1v1h-1zM20 21h1v1h-1zM21 21h1v1h-1zM23 21h1v1h-1zM24 21h1v1h-1zM26 21h1v1h-1zM27 21h1v1h-1zM29 21h1v1h-1zM30 21h1v1h-1zM32 21h1v1h-1zM4 22h1v1h-1zM5 22h1v1h-1zM7 22h1v1h-1zM8 22h1v1h-1zM9 22h1v1h-1zM10 22h1v1h-1zM16 22h1v1h-1zM17 22h1v1h-1zM18 22h1v1h-1zM19 22h1v1h-1zM23 22h1v1h-1zM25 22h1v1h-1zM28 22h1v1h-1zM29 22h1v1h-1zM32 22h1v1h-1zM7 23h1v1h-1zM9 23h1v1h-1zM11 23h1v1h-1zM15 23h1v1h-1zM16 23h1v1h-1zM18 23h1v1h-1zM19 23h1v1h-1zM20 23h1v1h-1zM22 23h1v1h-1zM24 23h1v1h-1zM25 23h1v1h-1zM26 23h1v1h-1zM27 23h1v1h-1zM29 23h1v1h-1zM31 23h1v1h-1zM32 23h1v1h-1zM4 24h1v1h-1zM5 24h1v1h-1zM6 24h1v1h-1zM7 24h1v1h-1zM10 24h1v1h-1zM14 24h1v1h-1zM15 24h1v1h-1zM16 24h1v1h-1zM17 24h1v1h-1zM18 24h1v1h-1zM20 24h1v1h-1zM24 24h1v1h-1zM25 24h1v1h-1zM26 24h1v1h-1zM27 24h1v1h-1zM28 24h1v1h-1zM29 24h1v1h-1zM31 24h1v1h-1zM32 24h1v1h-1zM12 25h1v1h-1zM13 25h1v1h-1zM14 25h1v1h-1zM17 25h1v1h-1zM18 25h1v1h-1zM19 25h1v1h-1zM20 25h1v1h-1zM21 25h1v1h-1zM24 25h1v1h-1zM28 25h1v1h-1zM29 25h1v1h-1zM32 25h1v1h-1zM4 26h1v1h-1zM5 26h1v1h-1zM6 26h1v1h-1zM7 26h1v1h-1zM8 26h1v1h-1zM9 26h1v1h-1zM10 26h1v1h-1zM12 26h1v1h-1zM13 26h1v1h-1zM14 26h1v1h-1zM15 26h1v1h-1zM16 26h1v1h-1zM19 26h1v1h-1zM21 26h1v1h-1zM22 26h1v1h-1zM24 26h1v1h-1zM26 26h1v1h-1zM28 26h1v1h-1zM32 26h1v1h-1zM4 27h1v1h-1zM10 27h1v1h-1zM14 27h1v1h-1zM15 27h1v1h-1zM17 27h1v1h-1zM19 27h1v1h-1zM22 27h1v1h-1zM23 27h1v1h-1zM24 27h1v1h-1zM28 27h1v1h-1zM29 27h1v1h-1zM31 27h1v1h-1zM4 28h1v1h-1zM6 28h1v1h-1zM7 28h1v1h-1zM8 28h1v1h-1zM10 28h1v1h-1zM14 28h1v1h-1zM16 28h1v1h-1zM17 28h1v1h-1zM19 28h1v1h-1zM20 28h1v1h-1zM23 28h1v1h-1zM24 28h1v1h-1zM25 28h1v1h-1zM26 28h1v1h-1zM27 28h1v1h-1zM28 28h1v1h-1zM31 28h1v1h-1zM32 28h1v1h-1zM4 29h1v1h-1zM6 29h1v1h-1zM7 29h1v1h-1zM8 29h1v1h-1zM10 29h1v1h-1zM13 29h1v1h-1zM19 29h1v1h-1zM20 29h1v1h-1zM21 29h1v1h-1zM25 29h1v1h-1zM28 29h1v1h-1zM29 29h1v1h-1zM32 29h1v1h-1zM4 30h1v1h-1zM6 30h1v1h-1zM7 30h1v1h-1zM8 30h1v1h-1zM10 30h1v1h-1zM12 30h1v1h-1zM14 30h1v1h-1zM16 30h1v1h-1zM17 30h1v1h-1zM18 30h1v1h-1zM19 30h1v1h-1zM20 30h1v1h-1zM23 30h1v1h-1zM24 30h1v1h-1zM28 30h1v1h-1zM29 30h1v1h-1zM30 30h1v1h-1zM31 30h1v1h-1zM32 30h1v1h-1zM4 31h1v1h-1zM10 31h1v1h-1zM13 31h1v1h-1zM19 31h1v1h-1zM20 31h1v1h-1zM29 31h1v1h-1zM4 32h1v1h-1zM5 32h1v1h-1zM6 32h1v1h-1zM7 32h1v1h-1zM8 32h1v1h-1zM9 32h1v1h-1zM10 32h1v1h-1zM12 32h1v1h-1zM15 32h1v1h-1zM18 32h1v1h-1zM20 32h1v1h-1zM22 32h1v1h-1zM24 32h1v1h-1zM27 32h1v1h-1zM29 32h1v1h-1zM32 32h1v1h-1z';
