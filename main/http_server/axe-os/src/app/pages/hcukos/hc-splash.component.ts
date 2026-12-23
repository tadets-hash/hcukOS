// hcukOS - custom LCD boot splash images (converted in the browser to the LCD's native RGB565)
import { Component, OnInit } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { HcConfirmService } from './hc-confirm.component';
import { switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { SystemService } from '../../services/system.service';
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
  // beta4: running LCD
  runMode = 1;
  runSeconds = 10;
  idleSeconds = 60;
  logoTile = true;
  lcdScreens = true;
  lcdFollowTheme = false;
  sidebarCustom = false;
  sidebarKey = 0;
  sidebarOpacity = 35;
  sidebarPos: 'left' | 'center' | 'right' = 'left';
  sidebarSize: 'small' | 'medium' | 'large' = 'medium';
  get sidebarSrc(): string { return '/api/v2/hc/logo/sidebar?k=' + this.sidebarKey; }
  restartRequired = false;

  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService,
              private systemService: SystemService, private askYes: HcConfirmService) {}

  ngOnInit(): void {
    this.load();
    this.hc.getUiPrefs().subscribe({
      next: p => {
        this.lcdFollowTheme = !!p.lcdFollowTheme;
        if (typeof p.sidebarEmblemOpacity === 'number') this.sidebarOpacity = p.sidebarEmblemOpacity;
        if (p.sidebarEmblemPos === 'left' || p.sidebarEmblemPos === 'center' || p.sidebarEmblemPos === 'right') this.sidebarPos = p.sidebarEmblemPos;
        if (p.sidebarEmblemSize === 'small' || p.sidebarEmblemSize === 'medium' || p.sidebarEmblemSize === 'large') this.sidebarSize = p.sidebarEmblemSize;
      },
      error: () => {},
    });
  }

  load() {
    this.hc.getSplash().subscribe({
      next: info => {
        this.info = info;
        this.mode = info.mode;
        this.fixedSlot = info.fixedSlot || 1;
        if (info.running) {
          this.runMode = info.running.mode;
          this.runSeconds = info.running.seconds;
          this.idleSeconds = info.running.idleSeconds;
          this.logoTile = !!info.running.logoTile;
        }
        if (info.lcd) this.lcdScreens = !!info.lcd.screens;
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
    this.askYes.ask('Delete all custom splash images?', 'Go back to the hcukOS splash?').subscribe(yes => {
    if (!yes) return;
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.resetSplash(totp)),
    ).subscribe({
      next: () => { this.busy = false; this.toastr.success('Default hcukOS splash restored', 'Splash'); this.load(); },
      error: e => { this.busy = false; this.toastr.danger('Reset failed: ' + e.message, 'Error'); },
    });
    });
  }

  /** beta6: show a stored image on the running LCD right now (no reboot) */
  apply(slot: number) {
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.applySplash(slot, totp)),
    ).subscribe({
      next: () => { this.busy = false; this.toastr.success('Applied: the running LCD switches within a few seconds', 'Splash'); },
      error: e => { this.busy = false; this.toastr.danger('Apply failed: ' + e.message, 'Error'); },
    });
  }

  /** beta4: uploaded images on the running LCD + hcukOS LCD screens on/off */
  saveRunning() {
    const running = {
      mode: +this.runMode,
      seconds: Math.max(3, Math.min(600, Math.round(+this.runSeconds || 10))),
      idleSeconds: Math.max(10, Math.min(3600, Math.round(+this.idleSeconds || 60))),
      logoTile: !!this.logoTile,
    };
    const screensChanged = !!this.info?.lcd && this.lcdScreens !== !!this.info.lcd.screens;
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.setSplashRunning(running, screensChanged ? this.lcdScreens : undefined, totp)),
    ).subscribe({
      next: r => {
        this.busy = false;
        this.restartRequired = this.restartRequired || !!r?.restartRequired;
        this.toastr.success(this.restartRequired ? 'Saved — restart to switch the LCD screens' : 'Saved — the LCD picks it up within a few seconds', 'LCD');
        this.load();
      },
      error: e => { this.busy = false; this.toastr.danger('Save failed: ' + e.message, 'Error'); },
    });
  }

  lcdStateText(): string {
    const l = this.info?.lcd;
    if (!l) return '';
    switch (l.state) {
      case 'active': return 'hcukOS screens running';
      case 'waiting': return 'waiting for WiFi, web and mining before building the hcukOS screens';
      case 'fallback': return 'using the stock screens' + (l.reason ? ' (' + l.reason + ')' : '');
      case 'disabled': return 'hcukOS screens switched off' + (l.reason ? ' (' + l.reason + ')' : '');
      case 'safe': return 'safe mode — stock screens';
      default: return l.state;
    }
  }

  restart() {
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code', { disableOtp: true }).pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.systemService.restart('', totp)),
    ).subscribe({
      next: () => this.toastr.success('Restarting…', 'System'),
      error: () => this.toastr.danger('Restart failed', 'Error'),
    });
  }

  saveLcdThemeSync(val: boolean) {
    this.lcdFollowTheme = val;
    this.hc.saveUiPrefs({ lcdFollowTheme: val } as any).subscribe({
      next: () => this.toastr.success(val ? 'LCD will follow your web theme' : 'LCD set to classic hcukOS colours', 'LCD Theme'),
      error: () => this.toastr.danger('Could not save LCD theme sync', 'Error'),
    });
  }

  saveSidebarPrefs() {
    this.hc.saveUiPrefs({ sidebarEmblemOpacity: this.sidebarOpacity, sidebarEmblemPos: this.sidebarPos, sidebarEmblemSize: this.sidebarSize } as any).subscribe({
      next: () => {
        window.dispatchEvent(new CustomEvent('hc-sidebar-emblem'));
        this.toastr.success('Sidebar emblem settings saved', 'Sidebar emblem');
      },
      error: () => this.toastr.danger('Could not save sidebar emblem settings', 'Error'),
    });
  }

  uploadSidebarEmblem(ev: Event) {
    const input = ev.target as HTMLInputElement;
    const file = input.files?.[0];
    input.value = '';
    if (!file) return;
    if (file.size > 30000) {
      this.toastr.warning('Image must be 30 KB or smaller (got ' + Math.round(file.size / 1024) + ' KB)', 'Sidebar emblem');
      return;
    }
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.uploadSidebarLogo(file, file.type || 'image/png', totp)),
    ).subscribe({
        next: r => {
          this.busy = false;
          this.sidebarCustom = !!(r?.logos?.sidebarCustom ?? true);
          this.sidebarKey = r?.logos?.sidebarKey || Date.now();
          window.dispatchEvent(new CustomEvent('hc-sidebar-emblem'));
          this.toastr.success('Sidebar emblem uploaded', 'Sidebar emblem');
        },
        error: e => { this.busy = false; this.toastr.danger(e?.error || e?.message || 'Upload failed', 'Error'); },
      });
  }

  removeSidebarEmblem() {
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.resetSidebarLogo(totp)),
    ).subscribe({
        next: () => {
          this.busy = false;
          this.sidebarCustom = false;
          this.sidebarKey = 0;
          window.dispatchEvent(new CustomEvent('hc-sidebar-emblem'));
          this.toastr.success('Sidebar emblem removed', 'Sidebar emblem');
        },
        error: e => { this.busy = false; this.toastr.danger(e?.error || e?.message || 'Remove failed', 'Error'); },
      });
  }
}
