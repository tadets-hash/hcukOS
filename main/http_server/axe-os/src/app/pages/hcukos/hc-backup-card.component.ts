// hcukOS beta5 - settings backup / restore (System page). The file holds the device settings
// (pools incl. passwords, schedules, theme / LCD, alerts, quiet hours, WiFi) - treat it as private
// user data. OTP secret, boot / safe-mode state and statistics are never exported or restored.
import { Component } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { HcService } from './hc.service';

const MAX_RESTORE_BYTES = 16000; // firmware POST body limit (16 KB) for the settings themselves
const MAX_BACKUP_FILE_BYTES = 400000; // rc8: a backup may also carry the custom header logo (stored separately)

@Component({
  selector: 'hc-backup-card',
  template: `
  <nb-card class="hc-card">
    <nb-card-header class="hc-title">Settings backup <span class="hc-badge hc-badge-gold">hcukOS</span></nb-card-header>
    <nb-card-body>
      <div class="hc-hint">Download every setting (pools, schedules, theme and LCD, alerts, quiet hours, WiFi) as a JSON file, or
        restore it on this or a replacement miner. <b>The file contains your pool and WiFi passwords - keep it private.</b>
        Security (OTP) and statistics are not included. A restore restarts nothing by itself: restart the miner afterwards.</div>
      <div class="hc-actions">
        <button nbButton size="small" status="primary" [disabled]="busy" (click)="download()">Download backup</button>
        <label class="hc-file-btn">Restore from file…<input type="file" accept=".json,application/json" (change)="pick($event)" [disabled]="busy"></label>
      </div>
      <div class="hc-restart-box" *ngIf="pending">
        <span>Restore <b>{{ pendingName }}</b> ({{ pendingKeys }} settings from {{ pendingFw || 'unknown firmware' }}{{ pendingHost ? ', from miner ' + pendingHost : '' }}{{ pendingDate ? ', ' + pendingDate : '' }})?</span>
        <button nbButton size="tiny" status="danger" [disabled]="busy" (click)="restore()">Restore now</button>
        <button nbButton size="tiny" ghost (click)="pending = null">Cancel</button>
      </div>
      <div class="hc-restart-box" *ngIf="restartNeeded">Settings restored ({{ restoredKeys }}). Restart the miner (System → Restart) to apply them.</div>
    </nb-card-body>
  </nb-card>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcBackupCardComponent {
  busy = false;
  pending: any = null;
  pendingName = ''; pendingKeys = 0; pendingFw = ''; pendingHost = ''; pendingDate = '';
  restartNeeded = false; restoredKeys = 0;

  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService) {}

  download() {
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.backup(totp)),
    ).subscribe({
      next: async doc => {
        // rc8: include the custom header logo (and its hidden flag travels in config) in the backup file
        try {
          const sp: any = await new Promise((res, rej) => this.hc.getSplash().subscribe({ next: res, error: rej }));
          if (sp?.logos?.headerCustom) {
            const blob: Blob = await new Promise((res, rej) => this.hc.getHeaderLogoBlob(sp.logos.headerKey).subscribe({ next: res, error: rej }));
            const dataUrl: string = await new Promise((res, rej) => { const fr = new FileReader(); fr.onload = () => res(String(fr.result)); fr.onerror = rej; fr.readAsDataURL(blob); });
            doc.headerLogo = { mime: blob.type || dataUrl.slice(5, dataUrl.indexOf(';')), data: dataUrl.slice(dataUrl.indexOf(',') + 1) };
          }
        } catch { /* logo not readable: back up the settings anyway */ }
        this.busy = false;
        const blob = new Blob([JSON.stringify(doc, null, 1)], { type: 'application/json' });
        const d = new Date();
        const stamp = d.toISOString().slice(0, 10);
        // item 28b: the miner's hostname, not the address typed in the browser (often an IP)
        const host = String(doc?.hostname || doc?.config?.hostname || location.hostname || 'miner').replace(/[^A-Za-z0-9-]+/g, '-').replace(/^-+|-+$/g, '') || 'miner';
        const a = document.createElement('a');
        a.href = URL.createObjectURL(blob);
        a.download = `hcukos-settings-${host}-${stamp}.json`;
        document.body.appendChild(a); a.click(); a.remove();
        setTimeout(() => URL.revokeObjectURL(a.href), 2000);
        this.toastr.success('Backup downloaded - it contains passwords, keep it private', 'Backup');
      },
      error: e => { this.busy = false; this.toastr.danger('Backup failed: ' + e.message, 'Error'); },
    });
  }

  pick(ev: Event) {
    const input = ev.target as HTMLInputElement;
    const f = input.files && input.files[0];
    input.value = '';
    if (!f) return;
    if (f.size > MAX_BACKUP_FILE_BYTES) { this.toastr.danger('File too large for a settings backup', 'Restore'); return; }
    f.text().then(t => {
      let doc: any;
      try { doc = JSON.parse(t); } catch { this.toastr.danger('Not a JSON file', 'Restore'); return; }
      if (!doc || doc.hcukos !== 'settings-backup' || typeof doc.config !== 'object') {
        this.toastr.danger('Not an hcukOS settings backup', 'Restore'); return;
      }
      this.pending = doc; this.pendingName = f.name; this.pendingKeys = Object.keys(doc.config).length;
      this.pendingFw = doc.firmware || ''; this.pendingHost = String(doc.hostname || doc.config?.hostname || ''); this.pendingDate = doc.created ? new Date(doc.created * 1000).toLocaleString('en-GB', { timeZone: 'Europe/London' }) : '';
    });
  }

  restore() {
    const doc = this.pending;
    if (!doc) return;
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.restore({ hcukos: doc.hcukos, format: doc.format, config: doc.config }, totp).pipe(
        // rc8: restore the custom header logo carried in the backup (uploaded separately, same OTP)
        switchMap(r => {
          const lg = doc.headerLogo;
          if (!lg || !lg.data) return [r];
          try {
            const bin = atob(lg.data); const arr = new Uint8Array(bin.length);
            for (let i = 0; i < bin.length; i++) arr[i] = bin.charCodeAt(i);
            return this.hc.uploadHeaderLogo(new Blob([arr], { type: lg.mime || 'image/png' }), totp).pipe(switchMap(() => [r]));
          } catch { return [r]; }
        }),
      )),
    ).subscribe({
      next: r => { this.busy = false; this.pending = null; this.restartNeeded = true; this.restoredKeys = r?.keys || 0;
        window.dispatchEvent(new CustomEvent('hc-header-logo', { detail: 0 }));
        this.toastr.success(`${r?.keys || 0} settings restored - restart to apply`, 'Restore'); },
      error: e => { this.busy = false; this.toastr.danger('Restore failed: ' + e.message, 'Error'); },
    });
  }
}
