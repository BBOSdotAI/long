#!/usr/bin/env node
// long: create, run and build Long apps on Linux (WSL included). An app directory holds a Vite
// frontend (package.json, index.html, src/) and the Rattle backend in src-rattle/src/main.rt.
//   long init DIR                     copy the React template
//   long dev [--port N] [--self-test] Vite dev server + a dev build that loads it (RT#10)
//   long build [--target release|test] vite build, embed, Rattle build -> build/NAME
import { spawn, spawnSync, type ChildProcess, type SpawnSyncOptions } from 'node:child_process';
import { chmodSync, copyFileSync, cpSync, existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { get as httpGet } from 'node:http';
import { homedir } from 'node:os';
import { basename, join, resolve } from 'node:path';
import { parseArgs } from 'node:util';

// shortcut: the CLI drives the Long checkout it lives in (runtime/, platform/, examples/react);
// publishing @long-apps/cli needs those packaged with it.
const LONG_ROOT = resolve(import.meta.dirname, '../../..');
const OUT_ROOT = join(homedir(), 'long-build', 'apps');
const RESERVED = new Set(['long', 'bundle', 'permissions', 'ipc_protocol', 'lng_sys', 'core', 'std', 'alloc', 'os', 'access', 'heap', 'global']);

class CliError extends Error {}

function run(command: string, args: string[], options: SpawnSyncOptions = {}): void {
  const result = spawnSync(command, args, { stdio: 'inherit', ...options });
  if (result.status !== 0) throw new CliError(`${command} ${args.join(' ')} failed (${result.status ?? result.signal})`);
}

/** The Rattle crate and binary name: package.json `name`, without scope, as an identifier. */
function appName(dir: string): string {
  const pkg = JSON.parse(readFileSync(join(dir, 'package.json'), 'utf8')) as { name?: string };
  const name = (pkg.name ?? basename(dir)).replace(/^@[^/]+\//, '').replace(/[^A-Za-z0-9]/g, '_').toLowerCase();
  if (!/^[a-z_][a-z0-9_]*$/.test(name) || RESERVED.has(name)) throw new CliError(`unusable app name: ${name}`);
  return name;
}

function rattleBuild(dir: string, name: string, flags: string[]): string {
  run('bash', [join(LONG_ROOT, 'runtime/build-app.sh'), join(dir, 'src-rattle'), name, ...flags], {
    env: { ...process.env, OUT_ROOT },
  });
  return join(OUT_ROOT, name, name);
}

function build(dir: string, target: string): void {
  if (target !== 'release' && target !== 'test') throw new CliError(`unknown target: ${target}`);
  const name = appName(dir);
  run('pnpm', ['exec', 'vite', 'build', '--mode', target === 'test' ? 'test' : 'production'], { cwd: dir });
  const binary = rattleBuild(dir, name, ['--web', join(dir, 'dist'), ...(target === 'test' ? ['--test'] : [])]);
  mkdirSync(join(dir, 'build'), { recursive: true });
  const output = join(dir, 'build', name);
  copyFileSync(binary, output);
  chmodSync(output, 0o755);
  console.log(`long: built ${output} (${target})`);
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

async function dev(dir: string, port: number, selfTest: boolean): Promise<number> {
  const url = `http://localhost:${port}/`;
  // Bind IPv4 loopback deterministically (avoids Docker localhost ::1/127.0.0.1 mismatch); keep stdin open.
  const vite = spawn(
    'pnpm',
    ['exec', 'vite', '--host', '127.0.0.1', '--port', String(port), '--strictPort', ...(selfTest ? ['--mode', 'test'] : [])],
    { cwd: dir, stdio: ['pipe', 'inherit', 'inherit'], detached: true },
  );
  try {
    const binary = rattleBuild(dir, appName(dir), ['--dev', url, ...(selfTest ? ['--test'] : [])]);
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

function init(target: string): void {
  const dir = resolve(target);
  if (existsSync(dir)) throw new CliError(`${dir} already exists`);
  const skip = /[/\\](node_modules|dist|build)([/\\]|$)/;
  cpSync(join(LONG_ROOT, 'examples/react'), dir, { recursive: true, filter: (source) => !skip.test(source) });
  const pkgPath = join(dir, 'package.json');
  const pkg = JSON.parse(readFileSync(pkgPath, 'utf8'));
  pkg.name = basename(dir);
  // shortcut: @long-apps/* are not on npm yet, so a new app links this checkout's packages.
  pkg.dependencies['@long-apps/api'] = `link:${join(LONG_ROOT, 'packages/api')}`;
  pkg.devDependencies['@long-apps/cli'] = `link:${join(LONG_ROOT, 'packages/cli')}`;
  writeFileSync(pkgPath, `${JSON.stringify(pkg, null, 2)}\n`);
  appName(dir);
  console.log(`long: created ${dir}\n  cd ${target} && pnpm install && pnpm long dev`);
}

async function main(argv: string[]): Promise<number> {
  const { positionals, values } = parseArgs({
    args: argv,
    allowPositionals: true,
    options: {
      port: { type: 'string', default: '5173' },
      'self-test': { type: 'boolean', default: false },
      target: { type: 'string', default: 'release' },
    },
  });
  const [command, ...rest] = positionals;
  const dir = process.cwd();
  if (command === 'init' && rest.length === 1) init(rest[0]);
  else if (command === 'build' && rest.length === 0) build(dir, values.target);
  else if (command === 'dev' && rest.length === 0) return dev(dir, Number(values.port), values['self-test']);
  else throw new CliError('usage: long init DIR | long dev [--port N] [--self-test] | long build [--target release|test]');
  return 0;
}

main(process.argv.slice(2)).then(
  (code) => { process.exitCode = code; },
  (error: unknown) => {
    console.error(`long: ${error instanceof CliError ? error.message : (error as Error).stack}`);
    process.exitCode = 1;
  },
);
