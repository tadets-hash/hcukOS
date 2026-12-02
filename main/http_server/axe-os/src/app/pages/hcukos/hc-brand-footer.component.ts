// hcukOS beta4 - dashboard brand footer (bottom right, replaces the Nerd*OS logo):
// "hcukOS · forked from NerdOS" + "Powered by IxTech" with the IxTech mark
import { Component } from '@angular/core';

@Component({
  selector: 'hc-brand-footer',
  template: `
    <div class="hc-brand-foot">
      <div class="hc-bf-os">
        <div class="hc-bf-name">hcuk<em>OS</em></div>
        <div class="hc-bf-sub">hcukOS · forked from <a href="https://github.com/shufps/ESP-Miner-NerdQAxePlus" target="_blank" rel="noopener">NerdOS</a></div>
      </div>
      <a class="hc-bf-ix" href="https://x.com/IxTechCrypto" target="_blank" rel="noopener" title="IxTech on X">
        <img src="assets/hcukos/ixtech-mark.png" alt="IxTech" />
        <span>Powered by<b>IxTech</b></span>
      </a>
    </div>
  `,
  styleUrls: ['./hcukos.scss'],
})
export class HcBrandFooterComponent {}
