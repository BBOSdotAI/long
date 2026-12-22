// Unit tests for long.config.json sanitization, Debian package naming, and toolchain setup (RTv2#5, #7).
import assert from 'node:assert/strict';
import { existsSync, mkdirSync, mkdtempSync, rmSync, symlinkSync, writeFileSync } from 'node:fs';
import { homedir, tmpdir } from 'node:os';
import { join } from 'node:path';
import { test } from 'node:test';
import { CliError, deriveNames, loadConfig } from '../src/config.ts';
import { RATTLE_SHA, setupToolchain, verifyInstalledToolchain } from '../src/setup.ts';

const PNG_1X1 = Buffer.from([
  0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
  0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1f, 0x15, 0xc4,
  0x89, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xf0,
  0x1f, 0x00, 0x05, 0x00, 0x01, 0xff, 0x89, 0x99, 0x3d, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45,
  0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
]);

function makeApp(t: { after: (fn: () => void) => void }, pkgName: string, cfg: Record<string, unknown>): string {
  const dir = mkdtempSync(join(tmpdir(), 'long-cfg-'));
  t.after(() => rmSync(dir, { recursive: true, force: true }));
  writeFileSync(join(dir, 'package.json'), JSON.stringify({ name: pkgName, version: '0.2.0' }));
  mkdirSync(join(dir, 'assets'), { recursive: true });
  writeFileSync(join(dir, 'assets/icon.png'), PNG_1X1);
  writeFileSync(join(dir, 'long.config.json'), JSON.stringify(cfg));
  return dir;
}

test('deriveNames converts underscores to Debian-safe hyphens', () => {
  assert.deepEqual(deriveNames('my_cool_app'), { binName: 'my_cool_app', debPackage: 'my-cool-app' });
  assert.deepEqual(deriveNames('@scope/Greet-App'), { binName: 'greet_app', debPackage: 'greet-app' });
  assert.throws(() => deriveNames('long'), CliError);
});

test('loadConfig accepts valid manifest and sanitizes fields', (t) => {
  const dir = makeApp(t, 'smoke_app', {
    identifier: 'ai.bbos.long.smoke-app',
    productName: 'Smoke App',
    version: '1.2.3-beta.1',
    maintainer: 'Dev <dev@example.com>',
    icon: 'assets/icon.png',
    build: { devPort: 5180, distDir: 'web/dist' },
    bundle: { formats: ['deb'], categories: ['Utility', 'Development'], description: 'Test app' },
  });
  const cfg = loadConfig(dir, true);
  assert.equal(cfg.binName, 'smoke_app');
  assert.equal(cfg.debPackage, 'smoke-app');
  assert.equal(cfg.devPort, 5180);
  assert.equal(cfg.distDir, 'web/dist');
  assert.deepEqual(cfg.formats, ['deb']);
});

test('loadConfig rejects control/shell injection characters in metadata', (t) => {
  for (const bad of ['App\nDepends: evil', 'App$(id)', 'App`whoami`', 'App\\x']) {
    const dir = makeApp(t, 'demo', {
      identifier: 'com.example.demo', productName: bad, version: '0.1.0', icon: 'assets/icon.png',
    });
    assert.throws(() => loadConfig(dir, true), CliError, `expected rejection for ${JSON.stringify(bad)}`);
  }
  const badDesc = makeApp(t, 'demo', {
    identifier: 'com.example.demo', productName: 'Demo', version: '0.1.0', icon: 'assets/icon.png',
    bundle: { description: 'line1\nline2' },
  });
  assert.throws(() => loadConfig(badDesc, true), CliError);
});

test('loadConfig rejects path traversal, non-PNG icon, and security policy keys', (t) => {
  const escDist = makeApp(t, 'demo', {
    identifier: 'com.example.demo', productName: 'Demo', version: '0.1.0', icon: 'assets/icon.png',
    build: { distDir: '../outside' },
  });
  assert.throws(() => loadConfig(escDist, true), CliError);

  const badPng = makeApp(t, 'demo', {
    identifier: 'com.example.demo', productName: 'Demo', version: '0.1.0', icon: 'assets/fake.png',
  });
  writeFileSync(join(badPng, 'assets/fake.png'), 'not a png');
  assert.throws(() => loadConfig(badPng, true), CliError);

  const outside = mkdtempSync(join(tmpdir(), 'long-outside-'));
  t.after(() => rmSync(outside, { recursive: true, force: true }));
  writeFileSync(join(outside, 'escape.png'), PNG_1X1);
  const symApp = makeApp(t, 'demo', {
    identifier: 'com.example.demo', productName: 'Demo', version: '0.1.0', icon: 'assets/link.png',
  });
  symlinkSync(join(outside, 'escape.png'), join(symApp, 'assets/link.png'));
  assert.throws(() => loadConfig(symApp, true), /symlink/);

  for (const key of ['permissions', 'origins', 'csp', 'allowlist']) {
    const policy = makeApp(t, 'demo', {
      identifier: 'com.example.demo', productName: 'Demo', version: '0.1.0', icon: 'assets/icon.png',
      [key]: ['*'],
    });
    assert.throws(() => loadConfig(policy, true), /main\.rt/);
  }
});

test('setupToolchain rejects tampered archive SHA-256 before extraction', async (t) => {
  const work = mkdtempSync(join(tmpdir(), 'long-setup-test-'));
  t.after(() => rmSync(work, { recursive: true, force: true }));
  const fakeArchive = join(work, 'tampered.tar.xz');
  const dest = join(work, 'dest-toolchain');
  writeFileSync(fakeArchive, 'tampered archive bytes');
  await assert.rejects(() => setupToolchain({ from: fakeArchive, dest }), /SHA-256 mismatch/);
  assert.equal(existsSync(dest), false, 'dest must not be created when archive hash fails');
});

test('verifyInstalledToolchain validates live toolchain if present and rejects empty dir', (t) => {
  const empty = mkdtempSync(join(tmpdir(), 'long-tc-empty-'));
  t.after(() => rmSync(empty, { recursive: true, force: true }));
  assert.equal(verifyInstalledToolchain(empty), false);

  const live = process.env.TOOLCHAIN ?? join(homedir(), 'rattle-toolchain', RATTLE_SHA);
  if (existsSync(live)) {
    assert.equal(verifyInstalledToolchain(live), true, `live toolchain at ${live} failed hash verification`);
  }
});
