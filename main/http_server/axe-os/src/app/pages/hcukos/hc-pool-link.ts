// hcukOS v2.1.0-rc5: Live Pool-Wallet Quick Link resolver + Dynamic Browser Tab Title helper
// Live-verified URL map (25 Dec 2026)

export interface PoolLinkOverride {
  match: string;   // exact "host:port", "host", or "*" (global fallback)
  template: string; // URL template supporting {address}
}

export interface PoolWalletLink {
  url: string;
  label: string;
}

const OVERRIDES_KEY = 'hcukos_pool_link_overrides';

/** Strip trailing .workername from a Stratum username to get the bare wallet address. */
export function stripWorker(user: string | undefined | null): string {
  const s = String(user || '').trim();
  if (!s) return '';
  const dot = s.indexOf('.');
  return dot > 0 ? s.slice(0, dot).trim() : s;
}

/** Check if a host looks like a private LAN IPv4 address or local hostname. */
export function isLanHost(host: string): boolean {
  const h = host.toLowerCase();
  if (h === 'localhost' || h.endsWith('.local') || h.endsWith('.lan') || h.endsWith('.home')) return true;
  if (/^10\.\d{1,3}\.\d{1,3}\.\d{1,3}$/.test(h)) return true;
  if (/^192\.168\.\d{1,3}\.\d{1,3}$/.test(h)) return true;
  if (/^172\.(1[6-9]|2\d|3[01])\.\d{1,3}\.\d{1,3}$/.test(h)) return true;
  if (/^127\.\d{1,3}\.\d{1,3}\.\d{1,3}$/.test(h)) return true;
  // Bare single-label hostname (e.g. "umbrel", "schedar", "thuban")
  if (/^[a-z0-9-]+$/i.test(h) && !h.includes('.')) return true;
  return false;
}

/** Parse custom overrides stored as newline-separated "host[:port]=https://.../{address}" or a bare URL template. */
export function parseOverridesText(raw: string | undefined | null): PoolLinkOverride[] {
  const out: PoolLinkOverride[] = [];
  if (!raw) return out;
  for (const line of String(raw).split(/\r?\n/)) {
    const t = line.trim();
    if (!t || t.startsWith('#')) continue;
    const eq = t.indexOf('=');
    if (eq > 0 && !t.startsWith('http://') && !t.startsWith('https://')) {
      const match = t.slice(0, eq).trim().toLowerCase();
      const tpl = t.slice(eq + 1).trim();
      if (match && /^https?:\/\//i.test(tpl)) out.push({ match, template: tpl });
    } else if (/^https?:\/\//i.test(t)) {
      out.push({ match: '*', template: t });
    }
  }
  return out;
}

export function loadPoolLinkOverridesText(): string {
  try { return localStorage.getItem(OVERRIDES_KEY) || ''; } catch { return ''; }
}

export function savePoolLinkOverridesText(raw: string): void {
  try {
    const v = String(raw || '').trim();
    if (v) localStorage.setItem(OVERRIDES_KEY, v);
    else localStorage.removeItem(OVERRIDES_KEY);
  } catch {}
}

function applyTemplate(tpl: string, addr: string): string {
  return tpl.replace(/\{address\}/gi, encodeURIComponent(addr));
}

function isCashAddr(addr: string): boolean {
  return /^(bitcoincash:)?[qp][a-z0-9]{20,}$/i.test(addr);
}

/**
 * Resolve a clickable live pool wallet / stats dashboard URL for a Stratum pool slot.
 * Checks custom overrides first (exact host:port -> host -> *), then the built-in verified map.
 */
export function resolvePoolWalletUrl(
  rawHost: string | undefined | null,
  port: number | undefined | null,
  rawUser: string | undefined | null,
  overridesInput?: string | PoolLinkOverride[],
): PoolWalletLink | null {
  let host = String(rawHost || '').trim();
  if (!host) return null;
  // Strip any leading stratum+tcp:// or similar scheme
  host = host.replace(/^[a-z0-9+.-]+:\/\//i, '').replace(/\/.*$/, '');
  let p = port && port > 0 ? Number(port) : 0;
  // Handle host:port passed directly inside rawHost
  const colonIdx = host.lastIndexOf(':');
  if (colonIdx > 0 && /^\d+$/.test(host.slice(colonIdx + 1))) {
    if (!p) p = Number(host.slice(colonIdx + 1));
    host = host.slice(0, colonIdx);
  }
  const h = host.toLowerCase();
  if (!h) return null;

  const addr = stripWorker(rawUser);

  // 1. Custom overrides (exact host:port, then host, then wildcard *)
  const overrides = Array.isArray(overridesInput)
    ? overridesInput
    : parseOverridesText(overridesInput !== undefined ? overridesInput : loadPoolLinkOverridesText());
  if (overrides.length) {
    const hp = p ? `${h}:${p}` : '';
    const hit = (hp ? overrides.find(o => o.match === hp) : undefined)
      || overrides.find(o => o.match === h)
      || overrides.find(o => o.match === '*');
    if (hit) {
      return { url: applyTemplate(hit.template, addr), label: 'Pool Stats' };
    }
  }

  // 2. DirectPool (BTC & BCH)
  if (h.includes('directpool.io')) {
    return {
      url: addr ? `https://directpool.io/address/${encodeURIComponent(addr)}/` : 'https://directpool.io/',
      label: 'DirectPool',
    };
  }

  // 3. Mineshop Solo (BCH vs BTC)
  if (h.includes('mineshop.eu')) {
    const bch = h.startsWith('bch.') || h.includes('.bch.') || isCashAddr(addr);
    if (bch) {
      const bchAddr = addr.replace(/^bitcoincash:/i, '');
      return {
        url: bchAddr
          ? `https://solo.mineshop.eu/miner/bch/?wallet=${encodeURIComponent(bchAddr)}`
          : 'https://solo.mineshop.eu/?coin=bch',
        label: 'Mineshop BCH',
      };
    }
    return {
      url: addr ? `https://solo.mineshop.eu/miner/?wallet=${encodeURIComponent(addr)}` : 'https://solo.mineshop.eu/',
      label: 'Mineshop',
    };
  }

  // 4. Paperclip Pool
  if (h.includes('paperclip')) {
    return {
      url: addr
        ? `https://pool.paperclip-xbt.xyz/address/#address=${encodeURIComponent(addr)}`
        : 'https://pool.paperclip-xbt.xyz/address/',
      label: 'Paperclip',
    };
  }

  // 5. HarloLabs Pool
  if (h === 'harlolabs.com' || h.endsWith('.harlolabs.com') || h === '34.238.201.48') {
    return { url: 'https://pool.harlolabs.com/myaccount/workers', label: 'HarloLabs' };
  }

  // 6. Public Pool
  if (h.includes('public-pool.io')) {
    return {
      url: addr ? `https://web.public-pool.io/#/app/${encodeURIComponent(addr)}` : 'https://web.public-pool.io/',
      label: 'Public Pool',
    };
  }

  // 7. EU CKPool & Solo CKPool
  if (h === 'eusolo.ckpool.org' || h.endsWith('.eusolo.ckpool.org')) {
    return {
      url: addr ? `https://eusolo.ckpool.org/users/${encodeURIComponent(addr)}` : 'https://eusolo.ckpool.org/',
      label: 'EU CKPool',
    };
  }
  if (h.includes('ckpool.org')) {
    return {
      url: addr ? `https://solo.ckpool.org/users/${encodeURIComponent(addr)}` : 'https://solo.ckpool.org/',
      label: 'CKPool',
    };
  }

  // 8. Ocean
  if (h.includes('ocean.xyz')) {
    return {
      url: addr ? `https://ocean.xyz/stats/${encodeURIComponent(addr)}` : 'https://ocean.xyz/',
      label: 'Ocean',
    };
  }

  // 9. Braiins / Slushpool
  if (h.includes('braiins') || h.includes('slushpool')) {
    return { url: 'https://braiins.com/pool', label: 'Braiins' };
  }

  // 9b. rc6 (X-06): Rabid Mining z0 (SHA-256 lane :23333)
  if (h === 'z0.rabidmining.com' || h.endsWith('.rabidmining.com') || h === 'rabidmining.com') {
    return { url: 'https://pool.rabidmining.com/z0#mystats', label: 'Rabid Mining z0' };
  }

  // 10. AtlasPool
  if (h.includes('atlaspool.io')) {
    return { url: 'https://atlaspool.io/', label: 'AtlasPool' };
  }

  // 11. LAN HashChaser Umbrel Pool (:4331 - :4337)
  if (p >= 4331 && p <= 4337 && isLanHost(h)) {
    return { url: `http://${host}:4330/`, label: 'hcukPOOL' };
  }

  // 12. LAN DATUM Gateway (:23334 -> :7152, :23335/:23336/:28915 -> :7153)
  if (isLanHost(h)) {
    if (p === 23334) return { url: `http://${host}:7152/`, label: 'DATUM' };
    if (p === 23335 || p === 23336 || p === 28915) return { url: `http://${host}:7153/`, label: 'DATUM' };
    // 13. LAN 5tratumOS / local pool web UI
    return { url: `http://${host}/`, label: 'Local Pool' };
  }

  return null;
}

/** Format live hashrate (in GH/s) for the browser tab title. */
export function formatTabHashrate(hashGh: number | null | undefined): string {
  const g = Number(hashGh || 0);
  if (!isFinite(g) || g <= 0) return '';
  if (g >= 1000) return `${(g / 1000).toFixed(2)} TH/s`;
  if (g >= 1) return `${g.toFixed(0)} GH/s`;
  return `${(g * 1000).toFixed(0)} MH/s`;
}

/** Build the dynamic browser tab title: "<DeviceName> | <LiveHashrate>" with clean pre-telemetry fallback. */
export function formatTabTitle(deviceName: string | null | undefined, hashGh: number | null | undefined): string {
  const name = String(deviceName || '').trim();
  const rate = formatTabHashrate(hashGh);
  if (name && rate) return `${name} | ${rate}`;
  if (name) return `${name} | hcukOS`;
  if (rate) return `hcukOS | ${rate}`;
  return 'hcukOS';
}
