// rc.2 (item 14): transparency banner while the fresh-install donation pools are in use
import { Component, Input } from '@angular/core';
import { DONATION_B_SHORT } from './hc.service';

@Component({
  selector: 'hc-donate-banner',
  template: `
    <div class="hc-donate" role="note">
      <div class="hc-donate-main">💛 Until you add your own pools, this miner donates its hashrate: 50% to the
        <a href="https://www.256foundation.org/" target="_blank" rel="noopener">256 Foundation</a> and 50% to
        <a href="https://x.com/justiceforfury" target="_blank" rel="noopener">Justice for Fury</a>.</div>
      <div class="hc-donate-pools">
        <span><b>Pool 1 · 256 Foundation</b> pool.256foundation.org:3333 → 256 Foundation address · backup solo.ckpool.org:3333</span>
        <span><b>Pool 2 · Justice for Fury</b> stratum.directpool.io:3333 → <code>{{ jffShort }}</code> · backup public-pool.io:13333</span>
      </div>
      <div class="hc-donate-foot" *ngIf="showLink">Set your own pools on the <a routerLink="/pages/hc-pools">Pools</a> page and this banner disappears.</div>
      <div class="hc-donate-foot" *ngIf="!showLink">Enter your own pool and address below (worker <code>.SortemVenor</code> can stay or go) and save: the donation stops and this banner disappears.</div>
    </div>
  `,
  styleUrls: ['./hcukos.scss'],
})
export class HcDonateBannerComponent {
  /** true on the dashboard (link to the Pools page), false on the Pools page itself */
  @Input() showLink = true;
  jffShort = DONATION_B_SHORT;
}
