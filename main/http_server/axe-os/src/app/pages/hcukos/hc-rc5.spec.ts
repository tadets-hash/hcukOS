// hcukOS v2.1.0-rc5 unit tests: pool-wallet quick link resolver, dynamic tab title, celebration service
import {
  formatTabHashrate,
  formatTabTitle,
  parseOverridesText,
  resolvePoolWalletUrl,
  stripWorker,
} from './hc-pool-link';
import {
  DEFAULT_CELEBRATION_CONFIG,
  HcCelebrationService,
} from './hc-celebration.service';

describe('hcukOS v2.1.0-rc5 Pool-Wallet Quick Link', () => {
  it('strips .worker suffix cleanly', () => {
    expect(stripWorker('bc1qabc123.Tabit')).toBe('bc1qabc123');
    expect(stripWorker('bitcoincash:qz546testaddress1234567890.Rig1')).toBe('bitcoincash:qz546testaddress1234567890');
    expect(stripWorker('bc1qonlyaddress')).toBe('bc1qonlyaddress');
    expect(stripWorker('')).toBe('');
  });

  it('maps DirectPool BTC and BCH', () => {
    expect(resolvePoolWalletUrl('stratum.directpool.io', 3333, 'bc1qtest.Tabit', '')?.url)
      .toBe('https://directpool.io/address/bc1qtest/');
    expect(resolvePoolWalletUrl('bch.directpool.io', 3333, 'qz546cashaddr.Tabit', '')?.url)
      .toBe('https://directpool.io/address/qz546cashaddr/');
  });

  it('maps Mineshop BTC and Mineshop BCH (stripping bitcoincash:)', () => {
    expect(resolvePoolWalletUrl('solo.mineshop.eu', 3333, 'bc1qbtcwallet.Tabit', '')?.url)
      .toBe('https://solo.mineshop.eu/miner/?wallet=bc1qbtcwallet');
    expect(resolvePoolWalletUrl('bch.solo.mineshop.eu', 3333, 'BITCOINCASH:qz546abc12345678901234567890.Tabit', '')?.url)
      .toBe('https://solo.mineshop.eu/miner/bch/?wallet=qz546abc12345678901234567890');
    expect(resolvePoolWalletUrl('solo.mineshop.eu', 3333, 'bitcoincash:qz546abc12345678901234567890.Rig', '')?.url)
      .toBe('https://solo.mineshop.eu/miner/bch/?wallet=qz546abc12345678901234567890');
  });

  it('maps Paperclip, HarloLabs, Public Pool, CKPool, Ocean, Braiins, AtlasPool', () => {
    expect(resolvePoolWalletUrl('stratum.paperclip-xbt.xyz', 3333, 'bc1qpaper.Tabit', '')?.url)
      .toBe('https://pool.paperclip-xbt.xyz/address/#address=bc1qpaper');
    expect(resolvePoolWalletUrl('eu.harlolabs.com', 3333, 'user.Tabit', '')?.url)
      .toBe('https://pool.harlolabs.com/myaccount/workers');
    expect(resolvePoolWalletUrl('34.238.201.48', 3333, 'user.Tabit', '')?.url)
      .toBe('https://pool.harlolabs.com/myaccount/workers');
    expect(resolvePoolWalletUrl('public-pool.io', 21496, 'bc1qpub.Tabit', '')?.url)
      .toBe('https://web.public-pool.io/#/app/bc1qpub');
    expect(resolvePoolWalletUrl('solo.ckpool.org', 3333, 'bc1qck.Tabit', '')?.url)
      .toBe('https://solo.ckpool.org/users/bc1qck');
    expect(resolvePoolWalletUrl('eusolo.ckpool.org', 3333, 'bc1qeuck.Tabit', '')?.url)
      .toBe('https://eusolo.ckpool.org/users/bc1qeuck');
    expect(resolvePoolWalletUrl('mine.ocean.xyz', 3334, 'bc1qocean.Tabit', '')?.url)
      .toBe('https://ocean.xyz/stats/bc1qocean');
    expect(resolvePoolWalletUrl('stratum.braiins.com', 3333, 'worker', '')?.url)
      .toBe('https://braiins.com/pool');
    expect(resolvePoolWalletUrl('solo.atlaspool.io', 3333, 'bc1qatlas', '')?.url)
      .toBe('https://atlaspool.io/');
  });

  it('maps LAN HashChaser Umbrel Pool, DATUM Gateway, and 5tratumOS', () => {
    expect(resolvePoolWalletUrl('192.168.50.124', 4333, 'bc1qlan.Tabit', '')?.url)
      .toBe('http://192.168.50.124:4330/');
    expect(resolvePoolWalletUrl('192.168.50.124', 4337, 'bc1qlan.Tabit', '')?.url)
      .toBe('http://192.168.50.124:4330/');
    expect(resolvePoolWalletUrl('192.168.50.86', 23334, 'bc1qdatum', '')?.url)
      .toBe('http://192.168.50.86:7152/');
    expect(resolvePoolWalletUrl('192.168.50.86', 23336, 'bc1qdatum', '')?.url)
      .toBe('http://192.168.50.86:7153/');
    expect(resolvePoolWalletUrl('192.168.50.250', 7890, 'bc1q5trat.Tabit', '')?.url)
      .toBe('http://192.168.50.250/');
  });

  it('honours custom overrides with exact host:port > host > * and {address} substitution', () => {
    const ov = parseOverridesText([
      '192.168.50.124:4333=https://custom.local/port/{address}',
      '192.168.50.124=https://custom.local/host/{address}',
    ].join('\n'));
    expect(resolvePoolWalletUrl('192.168.50.124', 4333, 'bc1qme.Tabit', ov)?.url)
      .toBe('https://custom.local/port/bc1qme');
    expect(resolvePoolWalletUrl('192.168.50.124', 4335, 'bc1qme.Tabit', ov)?.url)
      .toBe('https://custom.local/host/bc1qme');
  });
});

describe('hcukOS v2.1.0-rc5 Dynamic Browser Tab Title', () => {
  it('formats DeviceName | LiveHashrate and falls back cleanly before telemetry', () => {
    expect(formatTabHashrate(5200)).toBe('5.20 TH/s');
    expect(formatTabHashrate(842)).toBe('842 GH/s');
    expect(formatTabTitle('Tabit', 5200)).toBe('Tabit | 5.20 TH/s');
    expect(formatTabTitle('Tabit', 0)).toBe('Tabit | hcukOS');
    expect(formatTabTitle('', 0)).toBe('hcukOS');
  });
});

describe('hcukOS v2.1.0-rc5 HcCelebrationService', () => {
  beforeEach(() => localStorage.removeItem('hcukos_celebrations'));
  afterEach(() => localStorage.removeItem('hcukos_celebrations'));

  it('uses Forge Sparks for Best and Confetti for Block by default', () => {
    const svc = new HcCelebrationService();
    expect(svc.getConfig()).toEqual(DEFAULT_CELEBRATION_CONFIG);
    expect(svc.getConfig().bestStyle).toBe('forge_sparks');
    expect(svc.getConfig().blockStyle).toBe('confetti');
  });

  it('persists selections and suppresses trigger when set to off', () => {
    const svc = new HcCelebrationService();
    svc.saveConfig({ bestStyle: 'shooting_star', blockStyle: 'off' });
    expect(svc.getConfig()).toEqual({ bestStyle: 'shooting_star', blockStyle: 'off' });

    const seen: string[] = [];
    const sub = svc.events$.subscribe(e => seen.push(`${e.kind}:${e.style}:${e.preview}`));
    svc.trigger('best');
    svc.trigger('block');
    svc.preview('gold_forcefield', 'block');
    sub.unsubscribe();

    expect(seen).toEqual(['best:shooting_star:false', 'block:gold_forcefield:true']);
  });
});
