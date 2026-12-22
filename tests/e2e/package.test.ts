// Standalone CLI & Linux packaging E2E: packs @long-apps/cli (with the vendored SDK) and @long-apps/api,
// scaffolds outside the repo, builds release binary, checks NX GNU_STACK + RT#10 markers,
// packages .deb & .AppImage, and executes both headless under xvfb-run (RTv2#2, #6, #7, #12).
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { test } from 'node:test';

const root = resolve(import.meta.dirname, '../..');

function mustRun(cmd: string, args: string[], cwd: string, env?: NodeJS.ProcessEnv): string {
  const res = spawnSync(cmd, args, { cwd, env: { ...process.env, ...env }, encoding: 'utf8' });
  const out = `${res.stdout ?? ''}${res.stderr ?? ''}`;
  assert.equal(res.status, 0, `${cmd} ${args.join(' ')} failed (${res.status}):\n${out}`);
  return out;
}

test('standalone packaged CLI builds and runs .deb and .AppImage outside the repo', (t) => {
  const tmp = mkdtempSync(join(tmpdir(), 'long-pkg-e2e-'));
  t.after(() => rmSync(tmp, { recursive: true, force: true }));

  for (const name of ['api', 'cli']) {
    mustRun('npm', ['pack', '--silent', '--pack-destination', tmp], join(root, 'packages', name));
  }
  const tarball = (prefix: string): string => {
    const file = readdirSync(tmp).find((f) => f.startsWith(prefix) && f.endsWith('.tgz'));
    assert.ok(file, `missing packed tarball: ${prefix}`);
    return join(tmp, file);
  };
  const tgz = tarball('long-apps-cli-');

  // Under node_modules, as npm installs it: SDK paths must not be mistaken for app dependencies.
  const cliDir = join(tmp, 'node_modules/@long-apps');
  mkdirSync(cliDir, { recursive: true });
  mustRun('tar', ['-xzf', tgz, '-C', cliDir], tmp);
  const longBin = join(cliDir, 'package/bin/long.mjs');

  const appDir = join(tmp, 'smoke_app');
  mustRun(process.execPath, [longBin, 'init', appDir], tmp);

  // A standalone app depends on the published packages (RTv2#6).
  const pkgPath = join(appDir, 'package.json');
  const pkg = JSON.parse(readFileSync(pkgPath, 'utf8'));
  const { version } = JSON.parse(readFileSync(join(root, 'packages/cli/package.json'), 'utf8'));
  assert.equal(pkg.dependencies['@long-apps/api'], `^${version}`);
  assert.equal(pkg.devDependencies['@long-apps/cli'], `^${version}`);
  // Install the local tarballs, so the test does not depend on what the registry holds.
  pkg.dependencies['@long-apps/api'] = `file:${tarball('long-apps-api-')}`;
  pkg.devDependencies['@long-apps/cli'] = `file:${tgz}`;
  writeFileSync(pkgPath, JSON.stringify(pkg, null, 2));

  // Wire a release-safe smoke command so packaged release binaries prove React -> IPC -> Rattle.
  writeFileSync(
    join(appDir, 'src-rattle/src/main.rt'),
    [
      'use long::{App, CommandError, Ctx, Json};',
      'fn smoke(ctx: &mut Ctx, _args: &Json) -> Result<Json, CommandError> {',
      '    println!("packaged-smoke-ok");',
      '    ctx.close_window();',
      '    Ok(Json::string("ok"))',
      '}',
      'fn main() -> u8 {',
      '    bundle::apply(App::builder()).title("Smoke").size(360, 240).command("smoke", smoke).allow("smoke").run()',
      '}',
      '',
    ].join('\n'),
  );
  writeFileSync(
    join(appDir, 'src/App.tsx'),
    [
      "import { useEffect } from 'react';",
      "import { invoke } from '@long-apps/api';",
      'export function App() {',
      "  useEffect(() => { void invoke('smoke'); }, []);",
      '  return <main><h1>Smoke</h1></main>;',
      '}',
      '',
    ].join('\n'),
  );

  mustRun('pnpm', ['install'], appDir);
  mustRun(process.execPath, [longBin, 'package', '--format', 'all'], appDir, { OUT_ROOT: join(tmp, 'out') });

  // RTv2#2 NX stack + RT#10 marker checks on the release binary.
  const binPath = join(appDir, 'build/smoke_app');
  const stackLine = mustRun('readelf', ['-lW', binPath], appDir)
    .split('\n')
    .find((line) => line.includes('GNU_STACK'));
  assert.ok(stackLine && stackLine.includes('RW ') && !stackLine.includes('RWE'), `bad GNU_STACK: ${stackLine}`);
  const binBytes = readFileSync(binPath);
  for (const marker of ['long.test.report', 'localhost', 'dev_server']) {
    assert.equal(binBytes.includes(marker), false, `release binary contains ${marker}`);
  }

  // .deb metadata, contents, and headless execution (underscore -> hyphen Package: smoke-app).
  const debPath = join(appDir, 'build/packages/smoke-app_0.1.0_amd64.deb');
  assert.ok(existsSync(debPath), 'missing .deb artifact');
  const debInfo = mustRun('dpkg-deb', ['-I', debPath], appDir);
  assert.match(debInfo, /Package:\s+smoke-app\b/);
  assert.match(debInfo, /libwebkit2gtk-4\.1-0/);
  const debList = mustRun('dpkg-deb', ['-c', debPath], appDir);
  assert.match(debList, /\.\/usr\/bin\/smoke_app/);
  assert.match(debList, /com\.example\.smoke-app\.desktop/);
  assert.match(debList, /com\.example\.smoke-app\.png/);

  const debRoot = join(tmp, 'deb-root');
  mustRun('dpkg-deb', ['-x', debPath, debRoot], tmp);
  const debRun = mustRun(
    'timeout',
    ['-k', '5', '60', 'env', 'NO_AT_BRIDGE=1', 'xvfb-run', '-a', 'dbus-run-session', '--', join(debRoot, 'usr/bin/smoke_app')],
    tmp,
  );
  assert.match(debRun, /packaged-smoke-ok/);

  // .AppImage headless execution without FUSE (--appimage-extract-and-run).
  const appImage = join(appDir, 'build/packages/smoke-app-0.1.0-x86_64.AppImage');
  assert.ok(existsSync(appImage), 'missing .AppImage artifact');
  const appImgRun = mustRun(
    'timeout',
    ['-k', '5', '60', 'env', 'NO_AT_BRIDGE=1', 'xvfb-run', '-a', 'dbus-run-session', '--', appImage, '--appimage-extract-and-run'],
    tmp,
  );
  assert.match(appImgRun, /packaged-smoke-ok/);
});
