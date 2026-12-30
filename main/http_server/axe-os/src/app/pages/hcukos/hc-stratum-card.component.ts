// rc.2 (item 7): the stock "Stratum" card moved from Settings to the Pools page.
// Per pool where the firmware has it per pool (TLS, Extranonce Subscribe, coinbase verification: the pools table,
// pools 1/2 keep the stock keys), protocol / SV2 options for the stock pools 1/2, keepalive and the stock pool mode global.
// Saves only these fields (partial PATCH /api/v2/settings), so nothing else on the Settings page is touched.
import { Component, EventEmitter, OnInit, Output } from '@angular/core';
import { NbToastrService } from '@nebular/theme';
import { switchMap } from 'rxjs';
import { SystemService } from '../../services/system.service';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';

interface StockPoolOpts { protocol: number; sv2AuthorityPubkey: string; sv2ChannelType: number; sv2RequireAuth: boolean; }

@Component({
  selector: 'hc-stratum-card',
  template: `
    <div class="hc-strat" *ngIf="loaded; else loadingS">
      <div class="hc-strat-grid">
        <div class="hc-strat-col">
          <div class="hc-strat-h">Connection (all pools)</div>
          <nb-checkbox [(checked)]="keepalive">Enable Stratum TCP Keepalive</nb-checkbox>
          <div class="hc-hint">Global: the firmware has one keepalive switch for every connection.</div>
          <div class="hc-strat-h mt-3">Stock pool mode <small>(multi-pool manager off)</small></div>
          <div class="hc-strat-row">
            <select class="hc-select" [(ngModel)]="poolMode">
              <option [ngValue]="0">Failover (primary / fallback)</option>
              <option [ngValue]="1">Dual pool (split)</option>
            </select>
            <ng-container *ngIf="poolMode === 1">
              <input type="range" class="hc-range" min="1" max="99" step="1" [(ngModel)]="poolBalance" style="max-width: 12rem" />
              <span class="hc-hint">{{ poolBalance }}% / {{ 100 - poolBalance }}%</span>
            </ng-container>
          </div>
          <div class="hc-hint">Only used when the hcukOS multi-pool manager is off (pools 1 and 2 are then the stock primary / fallback).</div>
        </div>
        <div class="hc-strat-col" *ngFor="let p of pools; let i = index">
          <div class="hc-strat-h">Pool {{ i + 1 }} protocol <small>({{ i === 0 ? 'stock primary' : 'stock fallback' }})</small></div>
          <div class="hc-strat-row">
            <select class="hc-select" [(ngModel)]="p.protocol">
              <option [ngValue]="0">Stratum V1</option>
              <option [ngValue]="1">Stratum V2 (experimental)</option>
            </select>
          </div>
          <ng-container *ngIf="p.protocol === 1">
            <label class="hc-hint">SV2 Authority Public Key</label>
            <input nbInput fullWidth fieldSize="small" [(ngModel)]="p.sv2AuthorityPubkey" placeholder="pool authority key (base58)" />
            <nb-checkbox [(checked)]="p.sv2RequireAuth">Require authentication</nb-checkbox>
          </ng-container>
          <div class="hc-hint">Same setting as the Protocol column of this pool in the pools table above (multi-pool manager on or off).
            TLS, Extranonce Subscribe and Coinbase verification for this pool are in the pools table.</div>
        </div>
      </div>
      <div class="mt-3 hc-strat-actions">
        <button nbButton size="small" status="danger" [disabled]="saving" (click)="save()">Save stratum settings</button>
        <span class="hc-hint" *ngIf="saved">Saved. Restart the miner for protocol / keepalive changes to take effect.</span>
      </div>
    </div>
    <ng-template #loadingS><span class="hc-hint">Loading…</span></ng-template>
  `,
  styleUrls: ['./hcukos.scss'],
})
export class HcStratumCardComponent implements OnInit {
  @Output() savedChange = new EventEmitter<void>();
  loaded = false;
  saving = false;
  saved = false;
  keepalive = false;
  poolMode = 0;
  poolBalance = 50;
  pools: StockPoolOpts[] = [];

  constructor(private system: SystemService, private toastr: NbToastrService, private otpAuth: OtpAuthService) {}

  ngOnInit(): void { this.load(); }

  load() {
    this.system.getSettingsV2().subscribe({
      next: (s: any) => {
        this.keepalive = !!s.stratumKeep;
        this.poolMode = +s.poolMode || 0;
        this.poolBalance = +s.poolBalance || 50;
        this.pools = [0, 1].map(i => {
          const p = (s.pools || [])[i] || {};
          return { protocol: +p.protocol || 0, sv2AuthorityPubkey: p.sv2AuthorityPubkey || '', sv2ChannelType: +p.sv2ChannelType || 0,
                   sv2RequireAuth: !!p.sv2RequireAuth };
        });
        this.loaded = true;
      },
      error: e => this.toastr.danger('Could not load stratum settings: ' + e.message, 'Error'),
    });
  }

  save() {
    const payload = {
      poolMode: this.poolMode, poolBalance: Math.max(1, Math.min(99, Math.round(+this.poolBalance || 50))),
      stratumKeep: this.keepalive ? 1 : 0,
      pools: this.pools.map(p => ({ protocol: p.protocol, sv2AuthorityPubkey: (p.sv2AuthorityPubkey || '').trim(),
                                    sv2ChannelType: p.sv2ChannelType, sv2RequireAuth: !!p.sv2RequireAuth })),
    };
    this.saving = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.system.updateSettingsV2('', payload, totp)),
    ).subscribe({
      next: () => { this.saving = false; this.saved = true; this.toastr.success('Stratum settings saved', 'Pools'); this.savedChange.emit(); },
      error: e => { this.saving = false; this.toastr.danger('Not saved: ' + e.message, 'Pools'); },
    });
  }
}
