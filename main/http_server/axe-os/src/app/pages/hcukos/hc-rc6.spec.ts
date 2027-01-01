// hcukOS v2.1.0-rc6 unit tests: full-semver update comparison (incl. -rcN) and pool links
import { TestBed } from '@angular/core/testing';
import { provideHttpClient } from '@angular/common/http';
import { provideHttpClientTesting } from '@angular/common/http/testing';
import { GithubUpdateService } from '../../services/github-update.service';
import { resolvePoolWalletUrl } from './hc-pool-link';

describe('hcukOS v2.1.0-rc6 update version comparison', () => {
  let svc: GithubUpdateService;
  beforeEach(() => {
    TestBed.configureTestingModule({ providers: [provideHttpClient(), provideHttpClientTesting()] });
    svc = TestBed.inject(GithubUpdateService);
  });

  it('orders dotted release candidates (rc8 fix)', () => {
    expect(svc.compareVersions('hcukOS v2.1.0-rc6.1', 'v2.1.0-rc6')).toBe(1);
    expect(svc.compareVersions('hcukOS v2.1.0-rc6', 'v2.1.0-rc6.1')).toBe(-1);
    expect(svc.compareVersions('hcukOS v2.1.0-rc6.1', 'v2.1.0-rc7')).toBe(-1);
    expect(svc.compareVersions('hcukOS v2.1.0-rc7', 'v2.1.0-rc8')).toBe(-1);
    expect(svc.compareVersions('hcukOS v2.1.0-rc6.1', 'v2.1.0-rc6.1')).toBe(0);
    expect(svc.compareVersions('hcukOS v2.1.0-rc6.1', 'v2.1.0-rc6.2')).toBe(-1);
    expect(svc.compareVersions('hcukOS v2.1.0-rc8', 'v2.1.0')).toBe(-1);
  });

  it('orders release candidates numerically', () => {
    expect(svc.compareVersions('hcukOS v2.1.0-rc5', 'v2.1.0-rc6')).toBe(-1);
    expect(svc.compareVersions('hcukOS v2.1.0-rc6', 'v2.1.0-rc5')).toBe(1);
    expect(svc.compareVersions('hcukOS v2.1.0-rc6', 'v2.1.0-rc6')).toBe(0);
    expect(svc.compareVersions('v2.1.0-rc9', 'v2.1.0-rc10')).toBe(-1);
  });

  it('treats the final release as newer than its release candidates', () => {
    expect(svc.compareVersions('hcukOS v2.1.0-rc6', 'v2.1.0')).toBe(-1);
    expect(svc.compareVersions('hcukOS v2.1.0', 'v2.1.0-rc6')).toBe(1);
  });

  it('compares core versions and pre-release stages', () => {
    expect(svc.compareVersions('hcukOS v2.0.0', 'v2.1.0-rc1')).toBe(-1);
    expect(svc.compareVersions('hcukOS v2.1.0-rc6', 'v2.2.0-alpha.1')).toBe(-1);
    expect(svc.compareVersions('v2.1.0-alpha.3', 'v2.1.0-beta.1')).toBe(-1);
    expect(svc.compareVersions('v2.1.0-beta.9', 'v2.1.0-rc1')).toBe(-1);
    expect(svc.compareVersions('hcukOS v2.1.0-rc5', 'v2.0.0')).toBe(1);
  });

  it('reports update status correctly', () => {
    const rel = (tag: string) => ({ tag_name: tag } as any);
    expect(svc.getUpdateStatus('hcukOS v2.1.0-rc5', rel('v2.1.0-rc6'))).toBe('update-available' as any);
    expect(svc.getUpdateStatus('hcukOS v2.1.0-rc6', rel('v2.1.0-rc6'))).toBe('up-to-date' as any);
  });
});

describe('hcukOS v2.1.0-rc6 pool links', () => {
  it('links known public pools and respects custom overrides', () => {
    expect(resolvePoolWalletUrl('public-pool.io', 21496, 'bc1qabc.x', [])?.label).toBe('Public Pool');
    expect(resolvePoolWalletUrl('solo.example', 3333, 'bc1qabc.x', [])).toBeNull();
    expect(resolvePoolWalletUrl('solo.example', 3333, 'bc1qabc.x',
      'solo.example:3333=https://custom.example/{address}')?.url).toBe('https://custom.example/bc1qabc');
  });
});
