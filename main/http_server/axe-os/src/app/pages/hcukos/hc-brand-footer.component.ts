// hcukOS beta4 - dashboard brand footer (bottom right, replaces the Nerd*OS logo):
// "hcukOS · forked from NerdOS" + "Powered by IxTech" with the IxTech mark.
// v2 final (item 10/10b): "Powered by IxTech" only on the NerdQX; the NerdQAxe++ shows
// "Hardware originally designed by shufps" with the GitHub mark used for shufps in the System credits (no link).
import { Component, OnInit } from '@angular/core';
import { HttpClient } from '@angular/common/http';

@Component({
  selector: 'hc-brand-footer',
  template: `
    <div class="hc-brand-foot">
      <div class="hc-bf-os">
        <div class="hc-bf-name hc-wm"><span class="hc-wm-hc">hc</span><span class="hc-wm-uk">uk</span><span class="hc-wm-os">OS</span></div>
        <div class="hc-bf-sub">hcukOS · forked from <a href="https://github.com/shufps/ESP-Miner-NerdQAxePlus" target="_blank" rel="noopener">NerdOS</a></div>
      </div>
      <a class="hc-bf-ix" *ngIf="isQx" href="https://x.com/IxTechCrypto" target="_blank" rel="noopener" title="IxTech on X">
        <img src="assets/hcukos/ixtech-mark.png" alt="IxTech" />
        <span>Powered by<b>IxTech</b></span>
      </a>
      <span class="hc-bf-ix hc-bf-shufps" *ngIf="isPlus">
        <svg viewBox="0 0 16 16" width="26" height="26" aria-hidden="true"><path fill="currentColor" d="M8 0C3.58 0 0 3.58 0 8c0 3.54 2.29 6.53 5.47 7.59.4.07.55-.17.55-.38 0-.19-.01-.82-.01-1.49-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82.64-.18 1.32-.27 2-.27.68 0 1.36.09 2 .27 1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48 0 1.07-.01 1.93-.01 2.2 0 .21.15.46.55.38A8.013 8.013 0 0 0 16 8c0-4.42-3.58-8-8-8z"/></svg>
        <span>Hardware originally<br />designed by<b>shufps</b></span>
      </span>
    </div>
  `,
  styleUrls: ['./hcukos.scss'],
})
export class HcBrandFooterComponent implements OnInit {
  isQx = false;
  isPlus = false;
  constructor(private http: HttpClient) {}
  ngOnInit(): void {
    this.http.get<any>('/api/system/info').subscribe({
      next: r => {
        const m = String(r?.deviceModel || r?.ASICModel || '');
        this.isQx = /QX/i.test(m);
        this.isPlus = !this.isQx && /NerdQAxe\+\+/i.test(m);
      },
      error: () => {},
    });
  }
}
