// Linux .deb packager using dpkg-deb --build --root-owner-group (RTv2#7).
import { spawnSync } from 'node:child_process';
import { chmodSync, copyFileSync, mkdirSync, mkdtempSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { CliError, type LongConfig } from './config.ts';

export function buildDesktopEntry(cfg: LongConfig, execPath: string): string {
  return [
    '[Desktop Entry]',
    'Type=Application',
    `Name=${cfg.productName}`,
    `Comment=${cfg.description}`,
    `Exec=${execPath}`,
    `Icon=${cfg.identifier}`,
    `Categories=${cfg.categories.join(';')};`,
    'Terminal=false',
    '',
  ].join('\n');
}

export function packDeb(appDir: string, binaryPath: string, cfg: LongConfig): string {
  if (!cfg.icon) throw new CliError('icon is required to package .deb');
  const stage = mkdtempSync(join(tmpdir(), 'long-deb-'));
  try {
    const debianDir = join(stage, 'DEBIAN');
    const binDir = join(stage, 'usr', 'bin');
    const appsDir = join(stage, 'usr', 'share', 'applications');
    const iconDir = join(stage, 'usr', 'share', 'icons', 'hicolor', '256x256', 'apps');
    for (const d of [debianDir, binDir, appsDir, iconDir]) mkdirSync(d, { recursive: true });
    chmodSync(debianDir, 0o755);

    const installedKb = Math.max(1, Math.ceil(statSync(binaryPath).size / 1024));
    const control = [
      `Package: ${cfg.debPackage}`,
      `Version: ${cfg.version}`,
      'Section: utils',
      'Priority: optional',
      'Architecture: amd64',
      `Maintainer: ${cfg.maintainer}`,
      `Installed-Size: ${installedKb}`,
      `Depends: ${cfg.debDepends.join(', ')}`,
      `Description: ${cfg.description}`,
      '',
    ].join('\n');
    writeFileSync(join(debianDir, 'control'), control, { mode: 0o644 });

    const stagedBin = join(binDir, cfg.binName);
    copyFileSync(binaryPath, stagedBin);
    chmodSync(stagedBin, 0o755);

    writeFileSync(
      join(appsDir, `${cfg.identifier}.desktop`),
      buildDesktopEntry(cfg, `/usr/bin/${cfg.binName}`),
      { mode: 0o644 },
    );
    copyFileSync(join(appDir, cfg.icon), join(iconDir, `${cfg.identifier}.png`));
    chmodSync(join(iconDir, `${cfg.identifier}.png`), 0o644);

    const outDir = join(appDir, 'build', 'packages');
    mkdirSync(outDir, { recursive: true });
    const outDeb = join(outDir, `${cfg.debPackage}_${cfg.version}_amd64.deb`);
    const res = spawnSync('dpkg-deb', ['--build', '--root-owner-group', stage, outDeb], { stdio: 'inherit' });
    if (res.status !== 0) throw new CliError(`dpkg-deb failed (${res.status ?? res.signal})`);
    console.log(`long: packaged ${outDeb}`);
    return outDeb;
  } finally {
    rmSync(stage, { recursive: true, force: true });
  }
}
