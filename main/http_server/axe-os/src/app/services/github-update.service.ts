import { HttpClient } from '@angular/common/http';
import { Injectable } from '@angular/core';
import { Observable, EMPTY, of } from 'rxjs';
import { map, switchMap, expand, scan, takeWhile, last, catchError } from 'rxjs/operators';

interface GithubAsset {
  id: number;
  name: string;
  browser_download_url: string;
  size: number;
}

export interface GithubRelease {
  id: number;
  tag_name: string;
  name: string;
  prerelease: boolean;
  body: string;
  published_at: string;
  assets: GithubAsset[];
  isLatest?: boolean;
}

export interface VersionComparison {
  isNewer: boolean;
  isSame: boolean;
  isOlder: boolean;
  currentVersion: string;
  latestVersion: string;
}

export enum UpdateStatus {
  UP_TO_DATE = 'up-to-date',
  UPDATE_AVAILABLE = 'update-available',
  OUTDATED = 'outdated',
  UNKNOWN = 'unknown'
}

@Injectable({
  providedIn: 'root'
})
export class GithubUpdateService {

  /** hcukOS v2: the updater lists hcukOS releases by default; the official NerdQAxe releases only on request */
  static readonly HCUKOS_REPO = 'tadets-hash/hcukOS';
  static readonly OFFICIAL_REPO = 'shufps/ESP-Miner-NerdQAxePlus';
  private official = false;
  private get baseReleasesUrl(): string {
    return `https://api.github.com/repos/${this.official ? GithubUpdateService.OFFICIAL_REPO : GithubUpdateService.HCUKOS_REPO}/releases`;
  }

  constructor(
    private httpClient: HttpClient
  ) { }

  /** Fetch a single page of releases */
  private fetchReleasePage(page: number, perPage = 50): Observable<GithubRelease[]> {
    const url = `${this.baseReleasesUrl}?per_page=${perPage}&page=${page}`;
    return this.httpClient.get<GithubRelease[]>(url);
  }

  /**
   * Fetch releases of ONE type (stable or prerelease) until we have
   * at least `targetCount` items or there are no more pages.
   */
  private loadReleasesOfType(
    includePrereleases: boolean,
    targetCount = 10,
    maxPages = 10,
    perPage = 50
  ): Observable<GithubRelease[]> {
    const isStable = (r: GithubRelease) =>
      !r.prerelease && !r.tag_name.includes('-rc');

    const isPre = (r: GithubRelease) =>
      r.prerelease || r.tag_name.includes('-rc');

    const matchesType = includePrereleases ? isPre : isStable;

    // start with page 1
    return this.fetchReleasePage(1, perPage).pipe(
      expand((releases, index) => {
        const nextPage = index + 2; // index starts at 0 (page 1)
        const isLastPage = releases.length < perPage;
        const reachedMaxPages = nextPage > maxPages;

        if (isLastPage || reachedMaxPages) {
          return EMPTY;
        }

        return this.fetchReleasePage(nextPage, perPage);
      }),
      // accumulate only matching releases
      scan((acc, releases) => {
        const filtered = releases.filter(matchesType);
        return acc.concat(filtered);
      }, [] as GithubRelease[]),
      // solange weiter sammeln, bis wir genug haben
      takeWhile(acc => acc.length < targetCount, true),
      // am Ende letztes akkumuliertes Array liefern
      last(),
      // auf gewünschte Anzahl begrenzen
      map(acc => acc.slice(0, targetCount))
    );
  }

  /**
   * Fetch either:
   *  - up to 10 stable releases (includePrereleases = false)
   *  - up to 10 prereleases (includePrereleases = true)
   *
   * Es werden mehrere Seiten geladen, bis genug Releases vom gewünschten Typ
   * gefunden wurden oder keine Releases mehr da sind.
   */
  public getReleases(includePrereleases = false, official = false): Observable<GithubRelease[]> {
    this.official = official;
    // v2: no "latest" (only pre-releases, or a private / missing repo answers 404) must not break the list
    const latest$ = this.httpClient.get<GithubRelease>(
      `${this.baseReleasesUrl}/latest`
    ).pipe(catchError(() => of({ id: -1 } as GithubRelease)));

    const selected$ = this.loadReleasesOfType(includePrereleases, 10, 10, 50);

    return selected$.pipe(
      switchMap((releases: GithubRelease[]) =>
        latest$.pipe(
          map((latest) => {
            const list = releases.map(r => ({
              ...r,
              body: r.body || '',
              isLatest: !includePrereleases && r.id === latest.id
            }));
            // GitHub lists releases by creation date, so e.g. an LTS release made after
            // the latest one would come first. "latest" always goes on top (it is also
            // the default selection in the update dialog).
            const idx = list.findIndex(r => r.isLatest);
            if (idx > 0) {
              list.unshift(...list.splice(idx, 1));
            }
            return list;
          })
        )
      ),
      // v2: a private repo (404 for anonymous requests), rate limit or no network = "no releases found"
      catchError(() => of([] as GithubRelease[]))
    );
  }

  /**
   * Compare two semantic versions
   * Returns: 1 if v1 > v2, -1 if v1 < v2, 0 if equal
   */
  public compareVersions(v1: string, v2: string): number {
    // rc6: full semantic-version comparison. The firmware reports e.g. "hcukOS v2.1.0-rc5";
    // the old code compared parseInt() parts only, so rc5, rc6 and 2.1.0 all looked equal.
    const parse = (v: string) => {
      let s = String(v || '').trim().replace(/^hcukOS\s*/i, '').replace(/^v/i, '');
      s = s.split('+')[0];
      const dash = s.indexOf('-');
      const core = (dash >= 0 ? s.slice(0, dash) : s).split('.').map(p => parseInt(p, 10) || 0);
      const pre = dash >= 0 ? s.slice(dash + 1) : '';
      return { core, pre };
    };
    const a = parse(v1);
    const b = parse(v2);
    for (let i = 0; i < 3; i++) {
      const p1 = a.core[i] || 0;
      const p2 = b.core[i] || 0;
      if (p1 > p2) return 1;
      if (p1 < p2) return -1;
    }
    // same x.y.z: a release without a pre-release suffix is newer than any pre-release
    if (!a.pre && !b.pre) return 0;
    if (!a.pre) return 1;
    if (!b.pre) return -1;
    const rank = (p: string) => (/^alpha/i.test(p) ? 0 : /^beta/i.test(p) ? 1 : /^rc/i.test(p) ? 2 : 1);
    // rc8: compare every numeric part of the pre-release, so dotted builds order correctly
    // (rc6 < rc6.1 < rc7 < rc8). rc6 only looked at the last number, so rc6.1 (1) looked older than rc6 (6).
    const nums = (p: string) => (p.match(/\d+/g) || []).map(x => parseInt(x, 10));
    const ra = rank(a.pre), rb = rank(b.pre);
    if (ra !== rb) return ra > rb ? 1 : -1;
    const na = nums(a.pre), nb = nums(b.pre);
    for (let i = 0; i < Math.max(na.length, nb.length); i++) {
      const x = na[i] ?? 0, y = nb[i] ?? 0;
      if (x !== y) return x > y ? 1 : -1;
    }
    return 0;
  }

  /**
   * Compare current version with latest release
   */
  public getVersionComparison(currentVersion: string, latestRelease: GithubRelease): VersionComparison {
    const comparison = this.compareVersions(currentVersion, latestRelease.tag_name);

    return {
      isNewer: comparison > 0,
      isSame: comparison === 0,
      isOlder: comparison < 0,
      currentVersion,
      latestVersion: latestRelease.tag_name
    };
  }

  /**
   * Get update status based on version comparison
   */
  public getUpdateStatus(currentVersion: string, latestRelease: GithubRelease | null): UpdateStatus {
    if (!latestRelease) {
      return UpdateStatus.UNKNOWN;
    }

    const comparison = this.compareVersions(currentVersion, latestRelease.tag_name);

    if (comparison === 0) {
      return UpdateStatus.UP_TO_DATE;
    } else if (comparison < 0) {
      return UpdateStatus.UPDATE_AVAILABLE;
    } else {
      return UpdateStatus.OUTDATED;
    }
  }

  /**
   * Download firmware directly from GitHub
   */
  public downloadFirmware(url: string): Observable<any> {
    return this.httpClient.get(url, {
      responseType: 'blob',
      reportProgress: true,
      observe: 'events'
    });
  }

  /**
   * Get changelog formatted as HTML
   */
  public getChangelog(release: GithubRelease): string {
    if (!release.body) {
      return 'No changelog available';
    }

    // Convert markdown to basic HTML (simple conversion)
    return release.body
      .replace(/### (.*)/g, '<h4>$1</h4>')
      .replace(/## (.*)/g, '<h3>$1</h3>')
      .replace(/# (.*)/g, '<h2>$1</h2>')
      .replace(/\*\*(.*?)\*\*/g, '<strong>$1</strong>')
      .replace(/\*(.*?)\*/g, '<em>$1</em>')
      .replace(/\n/g, '<br>');
  }

  /**
   * Find asset in release by filename
   */
  public findAsset(release: GithubRelease, filename: string): GithubAsset | undefined {
    return release.assets.find(asset => asset.name === filename);
  }


}
