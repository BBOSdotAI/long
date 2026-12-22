// App manifest loader and strict sanitizer for long.config.json (RTv2#7).
// Security policy (origins, permissions, CSP) stays compiled in src-rattle/src/main.rt.
import { existsSync, readFileSync, realpathSync } from 'node:fs';
import { basename, dirname, isAbsolute, join, relative, resolve } from 'node:path';

export class CliError extends Error {}

export interface LongConfig {
  identifier: string;
  productName: string;
  version: string;
  maintainer: string;
  icon: string | null;
  binName: string;
  debPackage: string;
  devPort: number;
  distDir: string;
  formats: ('deb' | 'appimage')[];
  categories: string[];
  description: string;
  debDepends: string[];
}

const RESERVED = new Set([
  'long', 'bundle', 'permissions', 'ipc_protocol', 'lng_sys',
  'core', 'std', 'alloc', 'os', 'access', 'heap', 'global',
]);
const FORBIDDEN_KEYS = new Set(['permissions', 'origins', 'csp', 'allowlist', 'devOrigin']);
const DEFAULT_DEPENDS = ['libgtk-3-0t64 | libgtk-3-0', 'libwebkit2gtk-4.1-0', 'libsoup-3.0-0'];
const PNG_MAGIC = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);

function safeText(value: unknown, field: string, maxLen: number): string {
  if (typeof value !== 'string' || value.trim().length === 0 || value.length > maxLen) {
    throw new CliError(`long.config.json: ${field} must be a non-empty string (<= ${maxLen} chars)`);
  }
  for (let i = 0; i < value.length; i++) {
    const code = value.charCodeAt(i);
    if (code <= 0x1f || code === 0x7f || value[i] === '$' || value[i] === '`' || value[i] === '\\') {
      throw new CliError(`long.config.json: ${field} contains disallowed characters`);
    }
  }
  return value;
}

function insideAppRoot(appDir: string, rel: unknown, field: string): string {
  if (typeof rel !== 'string' || rel.length === 0 || isAbsolute(rel) || rel.includes('\0')) {
    throw new CliError(`long.config.json: ${field} must be a relative path inside the app directory`);
  }
  const root = resolve(appDir);
  const abs = resolve(root, rel);
  const r = relative(root, abs);
  if (r === '' || r === '.' || r.startsWith('..') || isAbsolute(r)) {
    throw new CliError(`long.config.json: ${field} escapes the app directory: ${rel}`);
  }
  // Also prevent symlink escapes via existing path or nearest existing ancestor (RTv2#7).
  const realRoot = realpathSync(root);
  let probe = abs;
  while (!existsSync(probe)) {
    const up = dirname(probe);
    if (up === probe) break;
    probe = up;
  }
  if (existsSync(probe)) {
    const realRel = relative(realRoot, realpathSync(probe));
    if (realRel.startsWith('..') || isAbsolute(realRel)) {
      throw new CliError(`long.config.json: ${field} escapes the app directory via symlink: ${rel}`);
    }
  }
  return r;
}

function readJson(path: string, label: string): unknown {
  try {
    return JSON.parse(readFileSync(path, 'utf8'));
  } catch (err) {
    throw new CliError(`invalid JSON in ${label}: ${(err as Error).message}`);
  }
}

export function deriveNames(rawName: string): { binName: string; debPackage: string } {
  const binName = rawName.replace(/^@[^/]+\//, '').replace(/[^A-Za-z0-9]/g, '_').toLowerCase();
  if (!/^[a-z_][a-z0-9_]*$/.test(binName) || RESERVED.has(binName)) {
    throw new CliError(`unusable app name: ${binName}`);
  }
  const debPackage = binName.replace(/_/g, '-').replace(/^-+/, '');
  if (!/^[a-z0-9][a-z0-9+.-]+$/.test(debPackage)) {
    throw new CliError(`cannot derive valid Debian package name from: ${rawName}`);
  }
  return { binName, debPackage };
}

function assertPng(path: string, field: string): void {
  if (!existsSync(path)) throw new CliError(`long.config.json: ${field} not found: ${path}`);
  const head = readFileSync(path).subarray(0, 8);
  if (head.length < 8 || !head.equals(PNG_MAGIC)) {
    throw new CliError(`long.config.json: ${field} must be a valid PNG file`);
  }
}

export function loadConfig(dir: string, requirePackageFields = false): LongConfig {
  const pkgPath = join(dir, 'package.json');
  const pkg = existsSync(pkgPath)
    ? (readJson(pkgPath, 'package.json') as { name?: string; version?: string; description?: string })
    : {};
  const { binName, debPackage } = deriveNames(pkg.name ?? basename(dir));

  const cfgPath = join(dir, 'long.config.json');
  const raw = existsSync(cfgPath) ? (readJson(cfgPath, 'long.config.json') as Record<string, unknown>) : {};
  if (typeof raw !== 'object' || raw === null || Array.isArray(raw)) {
    throw new CliError('long.config.json must be a JSON object');
  }
  for (const key of Object.keys(raw)) {
    if (FORBIDDEN_KEYS.has(key)) {
      throw new CliError(`long.config.json must not define security policy "${key}" (configure it in src-rattle/src/main.rt)`);
    }
  }

  const identifier = typeof raw.identifier === 'string'
    ? raw.identifier
    : `com.example.${debPackage}`;
  if (!/^[a-z][a-z0-9-]*(\.[a-z][a-z0-9-]*)+$/.test(identifier) || identifier.length > 128) {
    throw new CliError(`long.config.json: invalid reverse-DNS identifier: ${identifier}`);
  }
  const productName = safeText(raw.productName ?? pkg.name ?? basename(dir), 'productName', 80);
  const version = typeof raw.version === 'string' ? raw.version : (pkg.version ?? '0.1.0');
  if (!/^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?$/.test(version)) {
    throw new CliError(`long.config.json: invalid semver version: ${version}`);
  }
  const maintainer = safeText(raw.maintainer ?? 'Long App <noreply@example.com>', 'maintainer', 128);

  const build = (typeof raw.build === 'object' && raw.build !== null ? raw.build : {}) as Record<string, unknown>;
  const devPort = build.devPort === undefined ? 5173 : Number(build.devPort);
  if (!Number.isInteger(devPort) || devPort < 1024 || devPort > 65535) {
    throw new CliError(`long.config.json: build.devPort must be 1024..65535`);
  }
  const distDir = build.distDir === undefined ? 'dist' : insideAppRoot(dir, build.distDir, 'build.distDir');

  let icon: string | null = null;
  if (raw.icon !== undefined && raw.icon !== null) {
    icon = insideAppRoot(dir, raw.icon, 'icon');
    assertPng(join(dir, icon), 'icon');
  } else if (requirePackageFields) {
    throw new CliError('long.config.json: icon is required for packaging');
  }

  const bundle = (typeof raw.bundle === 'object' && raw.bundle !== null ? raw.bundle : {}) as Record<string, unknown>;
  const rawFormats = Array.isArray(bundle.formats) ? bundle.formats : ['deb', 'appimage'];
  const formats: ('deb' | 'appimage')[] = rawFormats.map((f) => {
    if (f !== 'deb' && f !== 'appimage') throw new CliError(`long.config.json: unsupported bundle format: ${String(f)}`);
    return f;
  });
  const rawCats = Array.isArray(bundle.categories) ? bundle.categories : ['Utility'];
  if (rawCats.length === 0) throw new CliError('long.config.json: bundle.categories must not be empty');
  const categories = rawCats.map((c) => {
    if (typeof c !== 'string' || !/^[A-Za-z0-9-]+$/.test(c)) {
      throw new CliError(`long.config.json: invalid desktop category: ${String(c)}`);
    }
    return c;
  });
  const description = safeText(bundle.description ?? pkg.description ?? `${productName} desktop application`, 'bundle.description', 240);
  const rawDeps = Array.isArray(bundle.debDepends) ? bundle.debDepends : DEFAULT_DEPENDS;
  if (rawDeps.length === 0) throw new CliError('long.config.json: bundle.debDepends must not be empty');
  const debDepends = rawDeps.map((d) => {
    if (typeof d !== 'string' || !/^[a-z0-9][a-z0-9+.:|~ (),<>=-]*$/.test(d)) {
      throw new CliError(`long.config.json: invalid Debian dependency: ${String(d)}`);
    }
    return d;
  });

  if (requirePackageFields && !existsSync(cfgPath)) {
    throw new CliError('long.config.json is required for `long package`');
  }

  return {
    identifier, productName, version, maintainer, icon, binName, debPackage,
    devPort, distDir, formats, categories, description, debDepends,
  };
}
