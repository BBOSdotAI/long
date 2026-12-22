// Linux thin .AppImage packager using pinned SHA-256 verified appimagetool 1.9.1 (RTv2#7).
import { spawnSync } from 'node:child_process';
import { chmodSync, copyFileSync, existsSync, mkdirSync, mkdtempSync, renameSync, rmSync, writeFileSync } from 'node:fs';
import { homedir, tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { CliError, type LongConfig } from './config.ts';
import { buildDesktopEntry } from './pack-deb.ts';
import { sha256File } from './setup.ts';

export const APPIMAGETOOL_URL = 'https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage';
export const APPIMAGETOOL_SHA256 = 'ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0';

// Zero shell interpolation of config fields (RTv2#7): discovers the single binary under usr/bin/.
const APP_RUN = [
  '#!/bin/sh',
  'set -eu',
  'HERE=$(dirname "$(readlink -f "$0")")',
  'if command -v ldconfig >/dev/null 2>&1; then',
  '  if ! ldconfig -p 2>/dev/null | grep -q "libwebkit2gtk-4\\.1\\.so\\.0"; then',
  '    echo "long: missing libwebkit2gtk-4.1.so.0 (install libwebkit2gtk-4.1-0)" >&2',
  '    exit 127',
  '  fi',
  'fi',
  'for BIN in "$HERE"/usr/bin/*; do',
  '  exec "$BIN" "$@"',
  'done',
  '',
].join('\n');

async function ensureAppImageTool(): Promise<string> {
  const explicit = process.env.LONG_APPIMAGETOOL;
  const toolPath = resolve(explicit ?? join(homedir(), '.cache', 'long', 'tools', 'appimagetool-1.9.1-x86_64.AppImage'));
  if (existsSync(toolPath)) {
    if (sha256File(toolPath) === APPIMAGETOOL_SHA256) { chmodSync(toolPath, 0o755); return toolPath; }
    if (explicit) throw new CliError(`LONG_APPIMAGETOOL SHA-256 mismatch at ${toolPath}`);
  }
  mkdirSync(dirname(toolPath), { recursive: true });
  const res = await fetch(APPIMAGETOOL_URL);
  if (!res.ok) throw new CliError(`failed to download appimagetool (${res.status}): ${APPIMAGETOOL_URL}`);
  const tmp = `${toolPath}.tmp-${process.pid}`;
  try {
    writeFileSync(tmp, Buffer.from(await res.arrayBuffer()));
    const actual = sha256File(tmp);
    if (actual !== APPIMAGETOOL_SHA256) {
      throw new CliError(`appimagetool SHA-256 mismatch: expected ${APPIMAGETOOL_SHA256}, got ${actual}`);
    }
    chmodSync(tmp, 0o755);
    renameSync(tmp, toolPath);
    return toolPath;
  } catch (err) {
    rmSync(tmp, { force: true });
    throw err;
  }
}

export async function packAppImage(appDir: string, binaryPath: string, cfg: LongConfig): Promise<string> {
  if (!cfg.icon) throw new CliError('icon is required to package .AppImage');
  const tool = await ensureAppImageTool();
  const work = mkdtempSync(join(tmpdir(), 'long-appimage-'));
  try {
    const dir = join(work, 'AppDir');
    const binDir = join(dir, 'usr', 'bin');
    mkdirSync(binDir, { recursive: true });

    const stagedBin = join(binDir, cfg.binName);
    copyFileSync(binaryPath, stagedBin);
    chmodSync(stagedBin, 0o755);

    writeFileSync(join(dir, 'AppRun'), APP_RUN, { mode: 0o755 });
    writeFileSync(join(dir, `${cfg.identifier}.desktop`), buildDesktopEntry(cfg, cfg.binName), { mode: 0o644 });
    copyFileSync(join(appDir, cfg.icon), join(dir, `${cfg.identifier}.png`));
    chmodSync(join(dir, `${cfg.identifier}.png`), 0o644);
    copyFileSync(join(appDir, cfg.icon), join(dir, '.DirIcon'));
    chmodSync(join(dir, '.DirIcon'), 0o644);

    const outDir = join(appDir, 'build', 'packages');
    mkdirSync(outDir, { recursive: true });
    const outFile = join(outDir, `${cfg.debPackage}-${cfg.version}-x86_64.AppImage`);
    const res = spawnSync(tool, ['--appimage-extract-and-run', '--no-appstream', dir, outFile], {
      stdio: 'inherit',
      env: { ...process.env, ARCH: 'x86_64' },
    });
    if (res.status !== 0) throw new CliError(`appimagetool failed (${res.status ?? res.signal})`);
    chmodSync(outFile, 0o755);
    console.log(`long: packaged ${outFile}`);
    return outFile;
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
}
