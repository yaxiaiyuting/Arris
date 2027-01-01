// Run locally with Node 20+. No requests leave the process.
import assert from 'node:assert/strict';
import worker from '../src/index.mjs';
import { ALIAS_TAGS } from '../src/alias-tags.mjs';
import { DL_SIZE } from '../src/dl-manifest.mjs';

const main = ALIAS_TAGS['latest.apk'];
const lts = ALIAS_TAGS['lts-latest.apk'];
assert.match(main.tag, /^v(?!3\.7\.)\d+\.\d+\.\d+-gpl$/);
assert.match(lts.tag, /^v3\.7\.\d+-gpl$/);
assert.equal(main.lts, false);
assert.equal(lts.lts, true);

const base = 'https://github.com/yaxiaiyuting/Arris/releases/download/';
function release(tag, files, options = {}) {
  return {
    tag_name: tag, draft: false, prerelease: false, ...options,
    assets: files.map(name => ({
      name, size: DL_SIZE[name] || 1024, browser_download_url: base + tag + '/' + name,
    })),
  };
}

const desktop = 'desktop-v1.2.3';
const names = {
  'Arris-Setup-x64.exe': 'win-setup',
  'Arris-Windows-x64.zip': 'win-zip',
  'Arris-Legacy-Win7-Setup-x64.exe': 'win7-setup',
  'Arris-Legacy-Win7-x64.zip': 'win7-zip',
  'arris-desktop_1.2.3-1_amd64.deb': 'linux-deb',
  'arris-desktop-1.2.3-1.x86_64.rpm': 'linux-rpm',
};
const hash = 'a1'.repeat(32);
const body = Object.keys(names).map(name => '| `' + name + '` | 1 MiB | `' + hash + '` |').join('\n');
const feed = [
  release('apple-v9.0.0-preview.1', ['Arris-iOS-arm64.ipa', 'Arris-macOS-arm64.zip'], { prerelease: true }),
  release('apple-v8.0.0', ['Arris-macOS-x86_64.zip', 'Arris-iOS-arm64.ipa']),
  release('desktop-v9.0.0', ['Arris-Setup-x64.exe'], { draft: true }),
  release('desktop-v8.0.0', ['Arris-Setup-x64.exe'], { prerelease: true }),
  release('desktop-v7.0.0-preview.1', ['Arris-Setup-x64.exe']),
  release(desktop, [...Object.keys(names), 'windows-source.tar.gz', 'SHA256SUMS.txt', 'arch.pkg.tar.zst'], { body }),
  release('v99.0.0-gpl', ['Arris-v99.0.0-gpl.apk'], { draft: true }),
  release('v98.0.0-gpl', ['Arris-v98.0.0-gpl.apk'], { prerelease: true }),
  release(lts.tag, [lts.f]),
  release('lts-3.7', ['Arris-v3.7.24-gpl.apk']),
  release(main.tag, [main.f, 'SHA256SUMS.txt']),
];

const originalFetch = globalThis.fetch;
const originalCaches = globalThis.caches;
const get = path => worker.fetch(new Request(new URL(path, 'https://test.invalid')), {});
const cache = new Map();
try {
  globalThis.fetch = async url => {
    assert.match(String(url), /^https:\/\/api\.github\.com\/repos\/yaxiaiyuting\/Arris\/releases\?/);
    return Response.json(feed);
  };
  globalThis.caches = { default: {
    async match(key) { return cache.get(String(key))?.clone(); },
    async put(key, response) { cache.set(String(key), response.clone()); },
  } };

  for (const query of ['?nocache=1', '']) {
    const android = await (await get('/api/releases' + query)).json();
    assert(!android.some(r => r.draft));
    const apks = android.filter(r => !r.prerelease).flatMap(r => r.assets.map(a => a.name));
    assert.deepEqual(apks, [lts.f, 'Arris-v3.7.24-gpl.apk', main.f]);
    const latest = await (await get('/api/latest' + query)).json();
    assert.equal(latest.version, main.tag);
    assert.equal(latest.apk.name, main.f);

    const info = await (await get('/api/desktop/latest' + query)).json();
    assert.equal(info.tag, desktop);
    assert.deepEqual(info.assets.map(a => a.name).sort(), Object.keys(names).sort());
    for (const asset of info.assets) {
      assert.equal(asset.platform, names[asset.name]);
      assert.equal(asset.sha256, hash);
      assert.equal(asset.githubUrl, base + desktop + '/' + asset.name);
      const download = new URL(asset.url);
      download.searchParams.set('m', 'direct');
      const response = await get(download);
      assert.equal(response.status, 302);
      assert.equal(response.headers.get('location'), asset.githubUrl);
    }
  }
  for (const alias of ['latest.apk', 'lts-latest.apk']) {
    const target = ALIAS_TAGS[alias];
    const version = target.tag.slice(0, -4);
    const allowed = ['Arris-' + version + '-gpl.apk'];
    if (target.lts) allowed.push('Arris-' + version + '-lts-gpl.apk');
    assert(allowed.includes(target.f));
    assert(DL_SIZE[target.f] > 0);
    assert.equal(DL_SIZE[alias], DL_SIZE[target.f]);
    const response = await get('/get/' + alias + '?m=direct');
    assert.equal(response.status, 302);
    assert.equal(response.headers.get('location'), base + target.tag + '/' + target.f);
  }

  // Apple preview mirror-accelerated routes and /ios/source.json
  const appleBase = base + 'apple-v1.0.1-preview.1/';
  const appleRoutes = [
    ['/get/Arris-1.0.1-iOS-arm64-preview.ipa?m=direct', appleBase + 'Arris-1.0.1-iOS-arm64-preview.ipa'],
    ['/get/Arris-1.0.1-iOS-arm64-preview.ipa?geo=CN', 'https://github.chenc.dev/' + appleBase + 'Arris-1.0.1-iOS-arm64-preview.ipa'],
    ['/get/Arris-1.0.1-macOS-arm64-preview.zip?m=net', 'https://ghproxy.net/' + appleBase + 'Arris-1.0.1-macOS-arm64-preview.zip'],
    ['/get/Arris-1.0.1-macOS-x86_64-preview.zip?geo=CN', 'https://github.chenc.dev/' + appleBase + 'Arris-1.0.1-macOS-x86_64-preview.zip'],
  ];
  for (const [reqPath, expectedLocation] of appleRoutes) {
    const response = await get(reqPath);
    assert.equal(response.status, 302, reqPath);
    assert.equal(response.headers.get('location'), expectedLocation, reqPath);
  }

  for (const [reqPath, suffix] of [['/ios/source.json', ''], ['/ios/source.json?m=net', '?m=net']]) {
    const response = await get(reqPath);
    assert.equal(response.status, 200, reqPath);
    assert.match(response.headers.get('content-type') || '', /application\/json/i);
    const src = await response.json();
    assert.equal(src.sourceURL, 'https://test.invalid/ios/source.json' + suffix);
    const app = src.apps[0];
    assert.equal(app.bundleIdentifier, 'net.de5.arris.mobile');
    assert.equal(app.size, 9354573);
    assert.equal(app.downloadURL, 'https://test.invalid/get/Arris-1.0.1-iOS-arm64-preview.ipa' + suffix);
    assert.equal(app.versions[0].sha256, 'a430050a636f1ca1ee12480bcbbfa398ce91e6d761fe55fa7b4b457bf74c630a');
    assert.equal(app.versions[0].downloadURL, app.downloadURL);
  }

  console.log('Android main/LTS, desktop and Apple release selection passed.');
} finally {
  globalThis.fetch = originalFetch;
  if (originalCaches === undefined) delete globalThis.caches;
  else globalThis.caches = originalCaches;
}
