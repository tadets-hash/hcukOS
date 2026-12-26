// hcukOS beta5 - Alerts page card: POSSIBLE BLOCK! / NEW BEST alerts on the LCD + web, optional
// webhook (Telegram bot sendMessage URL or Discord webhook URL). The URL is stored on the device and
// only shown masked.
import { Component, OnInit } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { HcAlertConfig, HcService } from './hc.service';
import { HC_CELEBRATION_OPTIONS, HcCelebrationConfig, HcCelebrationService, HcCelebrationStyle } from './hc-celebration.service';

@Component({
  selector: 'hc-alerts-card',
  template: `
  <nb-card class="hc-card" *ngIf="cfg">
    <nb-card-header class="hc-title">hcukOS alerts <span class="hc-badge hc-badge-gold">LCD · web · webhook</span></nb-card-header>
    <nb-card-body>
      <div class="hc-form-row">
        <nb-toggle [(ngModel)]="cfg.possibleBlock">POSSIBLE BLOCK! when a share reaches the network difficulty</nb-toggle>
      </div>
      <div class="hc-hint">The miner cannot know whether the pool accepted the block, so hcukOS never says "block found" - check your pool to confirm.</div>
      <div class="hc-form-row mt-2">
        <label>NEW BEST alert</label>
        <nb-select [(selected)]="cfg.newBest" size="small">
          <nb-option [value]="0">Off</nb-option>
          <nb-option [value]="1">New all-time best</nb-option>
          <nb-option [value]="2">All-time best + best of the last 24 hours</nb-option>
        </nb-select>
      </div>
      <div class="hc-form-row">
        <nb-checkbox [(ngModel)]="cfg.lcd">Show on the LCD</nb-checkbox>
        <nb-checkbox [(ngModel)]="cfg.web">Show in the web interface</nb-checkbox>
      </div>
      <div class="hc-hint">On the LCD, <b>Possible Block!</b> and <b>New All-Time Best</b> stay until you press the button on the miner
        or Dismiss here; Possible Block! always has priority. Other alerts close by themselves.</div>
      <div class="hc-form-row hc-lcd-latched" *ngIf="lcdAlert === 'possible_block' || lcdAlert === 'best_all_time'">
        <span>LCD is holding <b>{{ lcdAlert === 'possible_block' ? 'Possible Block!' : 'New All-Time Best' }}</b></span>
        <button nbButton size="tiny" status="warning" (click)="dismissLcd()">Dismiss</button>
      </div>
      <div class="hc-celeb-box mt-2">
        <div class="hc-celeb-title">Web UI celebrations <span class="hc-badge hc-badge-gold">lightweight · zero hash overhead</span></div>
        <div class="hc-form-row hc-celeb-row">
          <label for="hc-celeb-best">New All-Time Best celebration</label>
          <select id="hc-celeb-best" class="hc-select" [(ngModel)]="celebCfg.bestStyle" (ngModelChange)="saveCelebrations()">
            <option *ngFor="let opt of celebOptions" [value]="opt.value">{{ opt.label }}</option>
          </select>
          <button type="button" nbButton size="tiny" status="warning" [disabled]="celebCfg.bestStyle === 'off'" (click)="previewCelebration('best')">Preview</button>
        </div>
        <div class="hc-form-row hc-celeb-row">
          <label for="hc-celeb-block">Possible Block celebration</label>
          <select id="hc-celeb-block" class="hc-select" [(ngModel)]="celebCfg.blockStyle" (ngModelChange)="saveCelebrations()">
            <option *ngFor="let opt of celebOptions" [value]="opt.value">{{ opt.label }}</option>
          </select>
          <button type="button" nbButton size="tiny" status="warning" [disabled]="celebCfg.blockStyle === 'off'" (click)="previewCelebration('block')">Preview</button>
        </div>
        <div class="hc-hint">Celebrations are saved per browser and trigger automatically when a web alert arrives.</div>
      </div>
      <div class="hc-form-row mt-2">
        <nb-toggle [(ngModel)]="cfg.webhook">Webhook (Telegram / Discord)</nb-toggle>
      </div>
      <ng-container *ngIf="cfg.webhook">
        <div class="hc-form-row">
          <label>Webhook URL</label>
          <input nbInput class="hc-url" fieldSize="small" [(ngModel)]="url" autocomplete="off"
                 [placeholder]="cfg.webhookUrlSet ? 'stored: ' + cfg.webhookUrlMasked + ' (leave empty to keep)' : 'https://discord.com/api/webhooks/… or https://api.telegram.org/bot…/sendMessage?chat_id=…'">
          <button nbButton size="tiny" ghost status="danger" *ngIf="cfg.webhookUrlSet" (click)="clearUrl = true; url = ''">Remove</button>
        </div>
        <div class="hc-hint" *ngIf="clearUrl">The stored URL is removed when you save.</div>
        <div class="hc-form-row">
          <nb-checkbox [(ngModel)]="cfg.webhookBlock">Send POSSIBLE BLOCK!</nb-checkbox>
          <nb-checkbox [(ngModel)]="cfg.webhookBest">Send NEW BEST</nb-checkbox>
        </div>
        <div class="hc-hint" *ngIf="cfg.lastSend && cfg.lastSend.state !== 'none'">
          Last outbound message ({{ cfg.lastSend.type.replace('_', ' ') }}, {{ lastAgo(cfg.lastSend.agoS) }}):
          <b [style.color]="cfg.lastSend.state === 'sent' ? '#3ddc84' : cfg.lastSend.state === 'queued' || cfg.lastSend.state === 'retrying' ? '#ffd36b' : '#ff6b5f'">{{ cfg.lastSend.state }}</b>
          <span *ngIf="cfg.lastSend.http"> · HTTP {{ cfg.lastSend.http }}</span>
          <span *ngIf="cfg.lastSend.attempts > 1"> · {{ cfg.lastSend.attempts }} attempts</span>
          <span *ngIf="cfg.lastSend.reason"> · {{ cfg.lastSend.reason }}</span>
        </div>
        <div class="hc-hint">Telegram: <code>https://api.telegram.org/bot&lt;token&gt;/sendMessage?chat_id=&lt;id&gt;</code> ·
          Discord: the channel's webhook URL. Messages are sent from the miner (HTTPS), never with your wallet address.</div>
      </ng-container>
      <div class="hc-actions">
        <button nbButton size="small" status="primary" [disabled]="saving" (click)="save()">Save alerts</button>
        <button nbButton size="small" ghost (click)="test()" [disabled]="saving">Send test alert</button>
        <button nbButton size="small" ghost (click)="simulate()" [disabled]="saving"
                title="Runs a fake share above a fake network difficulty through the real block-alert check (nothing is submitted, no history is written)">Simulate block alert</button>
      </div>
    </nb-card-body>
  </nb-card>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcAlertsCardComponent implements OnInit {
  cfg?: HcAlertConfig;
  lcdAlert = 'none';
  url = '';
  clearUrl = false;
  saving = false;
  readonly celebOptions = HC_CELEBRATION_OPTIONS;
  celebCfg: HcCelebrationConfig;

  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService, private celeb: HcCelebrationService) {
    this.celebCfg = this.celeb.getConfig();
  }
  saveCelebrations() {
    this.celebCfg = this.celeb.saveConfig(this.celebCfg);
  }
  previewCelebration(kind: 'best' | 'block') {
    const style: HcCelebrationStyle = kind === 'block' ? this.celebCfg.blockStyle : this.celebCfg.bestStyle;
    this.celeb.preview(style, kind);
  }

  ngOnInit(): void { this.load(); }
  load() {
    this.hc.getAlerts(1 << 30).subscribe({
      next: r => { this.cfg = r.config; this.lcdAlert = r.lcdAlert || 'none'; this.url = ''; this.clearUrl = false; },
      error: e => this.toastr.danger('Could not load hcukOS alerts: ' + e.message, 'Error'),
    });
  }
  dismissLcd() {
    this.hc.dismissLcdAlert().subscribe({
      next: () => { this.lcdAlert = 'none'; this.toastr.success('LCD alert dismissed', 'Alerts'); },
      error: e => this.toastr.danger('Could not dismiss: ' + e.message, 'Alerts'),
    });
  }
  save() {
    if (!this.cfg) return;
    const c = this.cfg;
    const body: any = { possibleBlock: c.possibleBlock, newBest: +c.newBest, lcd: c.lcd, web: c.web, webhook: c.webhook,
      webhookBlock: c.webhookBlock, webhookBest: c.webhookBest };
    const u = this.url.trim();
    if (u) {
      if (!/^https:\/\/\S+$/i.test(u)) { this.toastr.warning('The webhook URL must start with https://', 'Alerts'); return; }
      body.webhookUrl = u;
    } else if (this.clearUrl) body.webhookUrl = '';
    this.saving = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.saveAlerts(body, totp)),
    ).subscribe({
      next: () => { this.saving = false; this.toastr.success('Alert settings saved', 'Alerts'); this.load(); },
      error: e => { this.saving = false; this.toastr.danger('NOT saved: ' + e.message + ' (your changes are still in the form)', 'Error'); },
    });
  }
  lastAgo(s: number): string { return s < 90 ? s + ' s ago' : s < 5400 ? Math.round(s / 60) + ' min ago' : Math.round(s / 3600) + ' h ago'; }
  simulate() {
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.simulateBlock(totp)),
    ).subscribe({
      next: (r: any) => this.toastr.success('Fake block sent through the real alert check — LCD / web as enabled; webhook: ' + (r?.webhook || 'unknown'), 'Alerts'),
      error: e => this.toastr.danger('Simulation failed: ' + e.message, 'Error'),
    });
  }
  test() {
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.testAlert(totp)),
    ).subscribe({
      next: (r: any) => this.toastr.success('Test alert raised (LCD / web as enabled); webhook: ' + (r?.webhook || 'unknown'), 'Alerts'),
      error: e => this.toastr.danger('Test failed: ' + e.message, 'Error'),
    });
  }
}
