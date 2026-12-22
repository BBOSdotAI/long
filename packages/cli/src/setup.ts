// Downloads and verifies the pinned Rattle toolchain archive BEFORE extraction (RTv2#5).
import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { chmodSync, copyFileSync, existsSync, lstatSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, renameSync, rmSync, writeFileSync } from 'node:fs';
import { homedir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { CliError } from './config.ts';

export const RATTLE_SHA = '3237c1496bb7566637d2bacf51c67d8c984d4e56';
export const ARCHIVE_URL = 'https://github.com/BBOSdotAI/long/releases/download/toolchain-3237c1496bb7/rattle-toolchain-3237c1496bb7.tar.xz';
export const ARCHIVE_SHA256 = '1e5c2254754409134ecd21b1be08b850fb1e2a052a402a6d07973ba4e367ac50';

// Pinned SHA-256 digests from docs/toolchain.md (44 files).
export const PINNED_FILES: readonly (readonly [string, string])[] = [
  ['RATTLE_SHA', 'a46ce909b268eed4a19dc81205fc1759f08a30d4966e0dc1970d1a29964e3490'],
  ['library/access.rtb', '3a66cec6ec6030d3ed888d24510c1ec13aff11261e058b70171b6bb8b49a01d3'],
  ['library/access.rtc', 'e717e390cd0a7f8154358cb2f3c501a21571704f02afa72df44abc6da01d98e9'],
  ['library/access.rtg', '935970fd30fe0ed303bd953528a44657d6ab8165fc70469fe57ac5ab3221c07f'],
  ['library/access.rti', '1584ca1c6de7de1bccef0cd4bfd41cda4051c36f8ea0ebb06565c4a0717cd6fb'],
  ['library/access.rto', 'f4ecf14ff1314ae05e701e48cacc8f3abfdec2502a937a0cb67a3ea172227eb5'],
  ['library/access.rts', 'f4ecf14ff1314ae05e701e48cacc8f3abfdec2502a937a0cb67a3ea172227eb5'],
  ['library/alloc.rtb', '58381a1d35b8473f446242e84d5ef9b746edf140346ef66eeaac01f618b1b1fd'],
  ['library/alloc.rtc', '2dccdb17b9ee1486699635279892ec766c5774299ac57fecde4f99564cdc5b10'],
  ['library/alloc.rtg', 'b5c039551cb18e7e61cf955133c61c3568f31b4991ca70c77a4219169a045bc4'],
  ['library/alloc.rti', '122208a6946567c6c336074bb0f53074a051e9141d88cbbf887ab2505fb882be'],
  ['library/alloc.rto', '1df00146f18657006acdf34fdc2c66b94fdea9096baabf1e0878c6b211c8727a'],
  ['library/alloc.rts', '1df00146f18657006acdf34fdc2c66b94fdea9096baabf1e0878c6b211c8727a'],
  ['library/core.rtb', '0b3afc83d3168663c1900fc3a91344b5caf3eec4e33765a45cf63d55134c7582'],
  ['library/core.rtc', '8b9f12f552273e20905a72d6a8b59c8858a3cc97ea36010cb239e3426e61c99b'],
  ['library/core.rtg', 'a06342577b2d8ad5b1c54a51c9bac8c8df60c8133af74c6bec3207a6a78fd761'],
  ['library/core.rti', '92d491b809f5edd1659909b0862469c425d34cd38e239e80346180b1e60fb72f'],
  ['library/core.rto', '3af61476c1f8d3b726222eca4092b485dd29551b02ef90c42febcd224a843b77'],
  ['library/core.rts', '3af61476c1f8d3b726222eca4092b485dd29551b02ef90c42febcd224a843b77'],
  ['library/global.rtb', 'e22b234697ead5201437f6f2d018c6a099059b2f5721505da88b1dfb9120a6fe'],
  ['library/global.rtc', '5f824c2d07739a399fa5a409a017c6e24b3fc16812e364af089ec9a7881f1f78'],
  ['library/global.rtg', '783690d26357642d13b4ac8be9c4e64dce95df8e6de0231818eb781433e166f3'],
  ['library/global.rti', 'a5251724ccdd1a58098d25a646e088dbe7c414be1c87106e2b4edc10ae83404c'],
  ['library/global.rto', 'c57087898ca8a815686ed37cc1260f22620bdc5886c0fe8dd9c3d89acd0810f7'],
  ['library/global.rts', 'c57087898ca8a815686ed37cc1260f22620bdc5886c0fe8dd9c3d89acd0810f7'],
  ['library/heap.rtb', 'b3864dbbbe795911ceee2e36e2c1c603d486425a941229d67e01889a2ebb4a2b'],
  ['library/heap.rtc', '7801466adcf7b558f4c21450c34e41c27876154b3596bc0b9ac3119686980f3d'],
  ['library/heap.rtg', '77f50307765ed04f005ab6329bfe4eaa32aff4ac992f97532c9cec903ba4d402'],
  ['library/heap.rti', 'b76e0a3f2737b2da54e5cb2a00e4273663532aa46b627bc363b20930ab7e688e'],
  ['library/heap.rto', '5902c7bc1a14767a8960d9d2b3dc804102df2d2bb42f75b0e0099cabb55f8078'],
  ['library/heap.rts', '5902c7bc1a14767a8960d9d2b3dc804102df2d2bb42f75b0e0099cabb55f8078'],
  ['library/os.rtb', 'd4f815adfd0f84955b77b138eb75b5999236057268c666172de9cc5a0a7278cb'],
  ['library/os.rtc', '48528621ce0fe19663e1d2379e31639e97efab88dba97fad05de31278471b8e4'],
  ['library/os.rtg', 'c0ecb15134b9e91f66b6894b333f6584d5f0305b306dedfac17bafc7245aa3ec'],
  ['library/os.rti', '50ae54aba8a810ade5125b4b85cd0ac09496671e5d79880443ea09d1f66bd8df'],
  ['library/os.rto', '5ddd80a30a6b92bd48d834832aca72934b9bea1642cf66cebf11a3b2941799bc'],
  ['library/os.rts', '5ddd80a30a6b92bd48d834832aca72934b9bea1642cf66cebf11a3b2941799bc'],
  ['library/std.rtb', 'de9c1064eb914f6246e5f970175ff1406c0361b56debf2816074421a2257048d'],
  ['library/std.rtc', 'b32af7b24f00ef4987db7a6d8aa2415c0a4fc381fe9b5d0acfd1fb76144354ee'],
  ['library/std.rtg', 'cf0a1d5284319f8324cfd38a445e968a4a83187a74f9abcc285c0ba5281243a0'],
  ['library/std.rti', 'dfafd1846edf5a681edb5b5b4666ed3dd6dc5cb6e3bacf9b1bbd2df2f352d246'],
  ['library/std.rto', 'a7f5a932d820c85eea0c2c98cec4dd5d918517351e46e8ed1c8e7ec0d7d02f0b'],
  ['library/std.rts', 'a7f5a932d820c85eea0c2c98cec4dd5d918517351e46e8ed1c8e7ec0d7d02f0b'],
  ['rattle', 'f33002fbf311d44a0c1d4df229dbcbed5bdb06e401a992fb12f615fdc35747e0'],
];

export function sha256File(path: string): string {
  return createHash('sha256').update(readFileSync(path)).digest('hex');
}

function listRegularFiles(root: string, prefix = ''): string[] {
  const out: string[] = [];
  for (const name of readdirSync(join(root, prefix))) {
    const rel = prefix ? `${prefix}/${name}` : name;
    const st = lstatSync(join(root, rel));
    if (st.isDirectory()) out.push(...listRegularFiles(root, rel));
    else if (st.isFile()) out.push(rel);
    else throw new CliError(`toolchain contains non-regular entry: ${rel}`);
  }
  return out;
}

export function verifyInstalledToolchain(dir: string): boolean {
  if (!existsSync(dir)) return false;
  try {
    const files = new Set(listRegularFiles(dir));
    for (const [rel, expected] of PINNED_FILES) {
      if (!files.has(rel) || sha256File(join(dir, rel)) !== expected) return false;
      files.delete(rel);
    }
    files.delete('SHA256SUMS');
    return files.size === 0;
  } catch {
    return false;
  }
}

function inspectArchive(archivePath: string): void {
  const list = spawnSync('tar', ['-tvJf', archivePath], { encoding: 'utf8' });
  if (list.status !== 0) throw new CliError(`tar inspection failed: ${list.stderr}`);
  for (const line of list.stdout.split('\n').filter(Boolean)) {
    if (!/^[-d]/.test(line)) throw new CliError(`archive contains non-regular or link entry: ${line}`);
  }
  const names = spawnSync('tar', ['-tJf', archivePath], { encoding: 'utf8' });
  if (names.status !== 0) throw new CliError(`tar name list failed: ${names.stderr}`);
  for (const entry of names.stdout.split('\n').filter(Boolean)) {
    if (entry.startsWith('/') || /(^|\/)\.\.(\/|$)/.test(entry)) {
      throw new CliError(`archive contains unsafe path: ${entry}`);
    }
  }
}

export async function setupToolchain(opts: { from?: string; dest?: string } = {}): Promise<string> {
  const dest = resolve(opts.dest ?? process.env.LONG_TOOLCHAIN_CACHE ?? join(homedir(), '.cache', 'long', 'toolchain', RATTLE_SHA));
  if (verifyInstalledToolchain(dest)) {
    console.log(`long: toolchain already verified at ${dest}`);
    return dest;
  }
  const source = opts.from ?? ARCHIVE_URL;
  const parent = dirname(dest);
  mkdirSync(parent, { recursive: true });
  // Stage in the same parent directory as dest so renameSync is atomic and avoids EXDEV (RTv2#5).
  const work = mkdtempSync(join(parent, '.long-setup-'));
  try {
    const archive = join(work, 'toolchain.tar.xz');
    if (/^https?:\/\//.test(source)) {
      const res = await fetch(source);
      if (!res.ok) throw new CliError(`failed to download toolchain (${res.status}): ${source}`);
      writeFileSync(archive, Buffer.from(await res.arrayBuffer()));
    } else {
      copyFileSync(resolve(source), archive);
    }
    // RTv2#5: verify archive SHA-256 BEFORE invoking tar.
    const actual = sha256File(archive);
    if (actual !== ARCHIVE_SHA256) {
      throw new CliError(`toolchain archive SHA-256 mismatch: expected ${ARCHIVE_SHA256}, got ${actual}`);
    }
    inspectArchive(archive);
    const stage = join(work, 'tc');
    mkdirSync(stage, { recursive: true });
    const ex = spawnSync('tar', ['--no-same-owner', '--no-same-permissions', '-xJf', archive, '-C', stage], { stdio: 'inherit' });
    if (ex.status !== 0) throw new CliError(`tar extraction failed (${ex.status})`);
    const sums = PINNED_FILES.map(([rel, hash]) => `${hash}  ./${rel}`).join('\n') + '\n';
    writeFileSync(join(stage, 'SHA256SUMS'), sums);
    if (!verifyInstalledToolchain(stage)) {
      throw new CliError('extracted toolchain failed pinned file hash or file-count verification');
    }
    chmodSync(join(stage, 'rattle'), 0o755);
    const backup = join(work, 'old');
    const hadDest = existsSync(dest);
    if (hadDest) renameSync(dest, backup);
    try {
      renameSync(stage, dest);
    } catch (err) {
      if (hadDest && existsSync(backup)) renameSync(backup, dest);
      throw err;
    }
    console.log(`long: installed verified toolchain at ${dest}`);
    return dest;
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
}
