// MVP end to end: the React example built by the CLI, run on the real long-platform under xvfb.
// Runs in WSL/Linux with the Rattle toolchain: npm run test:e2e
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, readdirSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { test } from 'node:test';

const root = resolve(import.meta.dirname, '../..');
const example = join(root, 'examples/react');
const binary = join(example, 'build/greet_react');
const cli = join(root, 'packages/cli/src/cli.ts');
const gui = ['-k', '5', '120', 'xvfb-run', '-a', 'dbus-run-session', '--'];

function long(...args: string[]): void {
  const result = spawnSync(process.execPath, [cli, ...args], { cwd: example, stdio: 'inherit' });
  assert.equal(result.status, 0, `long ${args.join(' ')} failed`);
}

/** Runs a command under xvfb with a hard timeout and returns the app's test report. */
function report(command: string[], cwd = example): Record<string, unknown> {
  const result = spawnSync('timeout', [...gui, ...command], { cwd, encoding: 'utf8' });
  const output = `${result.stdout}${result.stderr}`;
  assert.equal(result.status, 0, `exit ${result.status}:\n${output}`);
  const line = output.split('\n').find((text) => text.startsWith('long-test-report: '));
  assert.ok(line, `no report:\n${output}`);
  return JSON.parse(line.slice('long-test-report: '.length));
}

const expected = {
  greeting: 'Hello, Long!',
  emptyName: 'Please enter a name.',
  unknown: 'unknown_command',
  title: 'Greet',
};

test('test build: React invoke("greet") through the Rattle runtime', () => {
  long('build', '--target', 'test');
  // The release test below looks for this marker; here it must be found.
  assert.ok(readFileSync(binary).includes('long.test.report'), 'test binary lacks the test command');
  assert.deepEqual(report([binary]), { ...expected, origin: 'long://app' });
});

test('dev: the page from the Vite dev server reaches Rattle', () => {
  assert.deepEqual(report([process.execPath, cli, 'dev', '--port', '5199', '--self-test']), {
    ...expected,
    origin: 'http://localhost:5199',
  });
});

// RT#10: the release binary has no dev origin and no test command; its long-platform has no
// devtools (platform/tests/e2e, RELEASE=1). The test code is not in the frontend either.
test('release build: no dev origin, no test command', () => {
  long('build');
  const bytes = readFileSync(binary);
  for (const marker of ['long.test.report', 'localhost', 'dev_server']) {
    assert.equal(bytes.includes(marker), false, `release binary contains ${marker}`);
  }
  const assets = join(example, 'dist/assets');
  for (const file of readdirSync(assets)) {
    assert.equal(readFileSync(join(assets, file), 'utf8').includes('long.test.report'), false, `${file} has test code`);
  }
});

test('init: scaffolded app runs long dev --self-test outside the repo', (t) => {
  const tmp = mkdtempSync(join(tmpdir(), 'long-init-'));
  t.after(() => rmSync(tmp, { recursive: true, force: true }));
  const appDir = join(tmp, 'my-app');
  const initRes = spawnSync(process.execPath, [cli, 'init', appDir], { cwd: tmp, stdio: 'inherit' });
  assert.equal(initRes.status, 0, 'long init failed');
  const installRes = spawnSync('pnpm', ['install'], { cwd: appDir, stdio: 'inherit' });
  assert.equal(installRes.status, 0, 'pnpm install failed');
  assert.deepEqual(report([process.execPath, cli, 'dev', '--port', '5198', '--self-test'], appDir), {
    ...expected,
    origin: 'http://localhost:5198',
  });
});
