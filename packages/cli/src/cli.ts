#!/usr/bin/env node
// long: create, run, build and package Long apps on Linux (WSL included).
//   long setup [--from URL_OR_PATH]
//   long init DIR
//   long dev [--port N] [--self-test]
//   long build [--target release|test]
//   long package [--format deb|appimage|all]
import { spawn, spawnSync, type ChildProcess, type SpawnSyncOptions } from 'node:child_process';
import { chmodSync, copyFileSync, cpSync, existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { get as httpGet } from 'node:http';
import { homedir } from 'node:os';
import { basename, join, resolve } from 'node:path';
import { parseArgs } from 'node:util';
import { CliError, deriveNames, loadConfig } from './config.ts';
import { packAppImage } from './pack-appimage.ts';
import { packDeb } from './pack-deb.ts';
import { setupToolchain } from './setup.ts';

interface SdkInfo { root: string; monorepo: boolean }

function resolveSdk(): SdkInfo {
  if (process.env.LONG_SDK_DIR) {
    const root = resolve(process.env.LONG_SDK_DIR);
    if (!existsSync(join(root, 'runtime/build-app.sh'))) throw new CliError(`LONG_SDK_DIR invalid: ${root}`);
    return { root, monorepo: false };
  }
  const repo = resolve(import.meta.dirname, '../../..');
  if (existsSync(join(repo, 'pnpm-workspace.yaml')) && existsSync(join(repo, 'runtime/build-app.sh'))) {
    return { root: repo, monorepo: true };
  }
  const vendor = resolve(import.meta.dirname, '../vendor');
  if (existsSync(join(vendor, 'runtime/build-app.sh'))) return { root: vendor, monorepo: false };
  throw new CliError('Long SDK files not found; set LONG_SDK_DIR or reinstall @long-apps/cli');
}

function outRoot(): string {
  return process.env.OUT_ROOT ? resolve(process.env.OUT_ROOT) : join(homedir(), 'long-build', 'apps');
}

function run(command: string, args: string[], options: SpawnSyncOptions = {}): void {
  const result = spawnSync(command, args, { stdio: 'inherit', ...options });
  if (result.status !== 0) throw new CliError(`${command} ${args.join(' ')} failed (${result.status ?? result.signal})`);
}

function viteCommand(dir: string, args: string[]): [string, string[]] {
  const local = join(dir, 'node_modules', '.bin', 'vite');
  return existsSync(local) ? [local, args] : ['pnpm', ['exec', 'vite', ...args]];
}

function rattleBuild(sdk: SdkInfo, dir: string, name: string, flags: string[]): string {
  const out = outRoot();
  run('bash', [join(sdk.root, 'runtime/build-app.sh'), join(dir, 'src-rattle'), name, ...flags], {
    env: { ...process.env, OUT_ROOT: out },
  });
  return join(out, name, name);
}

function build(sdk: SdkInfo, dir: string, target: string): string {
  if (target !== 'release' && target !== 'test') throw new CliError(`unknown target: ${target}`);
  const cfg = loadConfig(dir, false);
  const [cmd, args] = viteCommand(dir, ['build', '--outDir', cfg.distDir, '--mode', target === 'test' ? 'test' : 'production']);
  run(cmd, args, { cwd: dir });
  const binary = rattleBuild(sdk, dir, cfg.binName, ['--web', join(dir, cfg.distDir), ...(target === 'test' ? ['--test'] : [])]);
  mkdirSync(join(dir, 'build'), { recursive: true });
  const output = join(dir, 'build', cfg.binName);
  copyFileSync(binary, output);
  chmodSync(output, 0o755);
  console.log(`long: built ${output} (${target})`);
  return output;
}

function probeLocal(port: number): Promise<string | null> {
  return new Promise((done) => {
    const req = httpGet({ host: '127.0.0.1', port, path: '/', timeout: 1000 }, (res) => {
      res.resume();
      done(res.statusCode && res.statusCode < 400 ? null : `HTTP ${res.statusCode ?? 0}`);
    });
    req.on('error', (err: NodeJS.ErrnoException) => done(err.code ?? err.message));
    req.on('timeout', () => { req.destroy(); done('timeout'); });
  });
}

async function waitFor(port: number, vite: ChildProcess, timeoutMs: number): Promise<void> {
  const deadline = Date.now() + timeoutMs;
  let last = 'no response';
  while (Date.now() < deadline) {
    if (vite.exitCode !== null || vite.signalCode !== null) {
      throw new CliError(`vite exited early (${vite.exitCode ?? vite.signalCode})`);
    }
    const err = await probeLocal(port);
    if (err === null) return;
    last = err;
    await new Promise((done) => setTimeout(done, 200));
  }
  throw new CliError(`no dev server at http://localhost:${port}/: ${last}`);
}

async function dev(sdk: SdkInfo, dir: string, portArg: string | undefined, selfTest: boolean): Promise<number> {
  const cfg = loadConfig(dir, false);
  const port = portArg !== undefined ? Number(portArg) : cfg.devPort;
  if (!Number.isInteger(port) || port < 1024 || port > 65535) throw new CliError(`invalid --port: ${portArg}`);
  const url = `http://localhost:${port}/`;
  const [cmd, args] = viteCommand(dir, [
    '--host', '127.0.0.1', '--port', String(port), '--strictPort', ...(selfTest ? ['--mode', 'test'] : []),
  ]);
  // Bind IPv4 loopback deterministically (avoids Docker localhost ::1/127.0.0.1 mismatch); keep stdin open.
  const vite = spawn(cmd, args, { cwd: dir, stdio: ['pipe', 'inherit', 'inherit'], detached: true });
  try {
    const binary = rattleBuild(sdk, dir, cfg.binName, ['--dev', url, ...(selfTest ? ['--test'] : [])]);
    await waitFor(port, vite, 30_000);
    const app = spawnSync(binary, [], { stdio: 'inherit' });
    return app.status ?? 1;
  } finally {
    vite.stdin?.end();
    if (vite.pid) {
      try { process.kill(-vite.pid, 'SIGTERM'); } catch { /* already exited */ }
    }
  }
}

function init(sdk: SdkInfo, target: string): void {
  const dir = resolve(target);
  if (existsSync(dir)) throw new CliError(`${dir} already exists`);
  const appBase = basename(dir);
  const { debPackage } = deriveNames(appBase);
  const identifier = `com.example.${debPackage}`;
  if (!/^[a-z][a-z0-9-]*(\.[a-z][a-z0-9-]*)+$/.test(identifier)) throw new CliError(`unusable app identifier: ${identifier}`);
  const skip = /[/\\](node_modules|dist|build)([/\\]|$)/;
  const template = join(sdk.root, 'examples/react');
  // Match below the template only: an installed CLI itself lives under node_modules.
  cpSync(template, dir, { recursive: true, filter: (source) => !skip.test(source.slice(template.length)) });
  const pkgPath = join(dir, 'package.json');
  const pkg = JSON.parse(readFileSync(pkgPath, 'utf8'));
  pkg.name = appBase;
  if (sdk.monorepo) {
    pkg.dependencies['@long-apps/api'] = `link:${join(sdk.root, 'packages/api')}`;
    pkg.devDependencies['@long-apps/cli'] = `link:${join(sdk.root, 'packages/cli')}`;
  } else {
    // @long-apps/api and @long-apps/cli are released together under one version.
    const { version } = JSON.parse(readFileSync(join(import.meta.dirname, '../package.json'), 'utf8'));
    pkg.dependencies['@long-apps/api'] = `^${version}`;
    pkg.devDependencies['@long-apps/cli'] = `^${version}`;
  }
  writeFileSync(pkgPath, `${JSON.stringify(pkg, null, 2)}\n`);
  const cfgPath = join(dir, 'long.config.json');
  const cfgJson = JSON.parse(readFileSync(cfgPath, 'utf8'));
  cfgJson.identifier = identifier;
  cfgJson.productName = appBase;
  writeFileSync(cfgPath, `${JSON.stringify(cfgJson, null, 2)}\n`);
  loadConfig(dir, true);
  console.log(`long: created ${dir}\n  cd ${target} && pnpm install && pnpm long dev`);
}

async function packageApp(sdk: SdkInfo, dir: string, formatArg: string | undefined): Promise<void> {
  const cfg = loadConfig(dir, true);
  const formats: ('deb' | 'appimage')[] =
    formatArg === undefined ? cfg.formats
    : formatArg === 'all' ? ['deb', 'appimage']
    : formatArg === 'deb' || formatArg === 'appimage' ? [formatArg]
    : (() => { throw new CliError(`unknown format: ${formatArg} (expected deb, appimage, or all)`); })();
  const binary = build(sdk, dir, 'release');
  if (formats.includes('deb')) packDeb(dir, binary, cfg);
  if (formats.includes('appimage')) await packAppImage(dir, binary, cfg);
}

async function main(argv: string[]): Promise<number> {
  const { positionals, values } = parseArgs({
    args: argv,
    allowPositionals: true,
    options: {
      port: { type: 'string' },
      'self-test': { type: 'boolean', default: false },
      target: { type: 'string', default: 'release' },
      format: { type: 'string' },
      from: { type: 'string' },
    },
  });
  const [command, ...rest] = positionals;
  const dir = process.cwd();
  if (command === 'setup' && rest.length === 0) { await setupToolchain({ from: values.from }); return 0; }
  const sdk = resolveSdk();
  if (command === 'init' && rest.length === 1) init(sdk, rest[0]);
  else if (command === 'build' && rest.length === 0) build(sdk, dir, values.target);
  else if (command === 'dev' && rest.length === 0) return dev(sdk, dir, values.port, values['self-test']);
  else if (command === 'package' && rest.length === 0) await packageApp(sdk, dir, values.format);
  else throw new CliError('usage: long setup [--from URL] | init DIR | dev [--port N] | build [--target release|test] | package [--format deb|appimage|all]');
  return 0;
}

main(process.argv.slice(2)).then(
  (code) => { process.exitCode = code; },
  (error: unknown) => {
    console.error(`long: ${error instanceof CliError ? error.message : (error as Error).stack}`);
    process.exitCode = 1;
  },
);
