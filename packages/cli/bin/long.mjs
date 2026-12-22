#!/usr/bin/env node
import { existsSync } from 'node:fs';
const dist = new URL('../dist/cli.js', import.meta.url);
await import(existsSync(dist) ? '../dist/cli.js' : '../src/cli.ts');
