'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

async function main() {
  const source = fs.readFileSync('launcher/unity-overlay/unity-overlay.js', 'utf8')
    .replace(/^import .*;\n/gm, '');
  const logs = [];
  let immediate;
  let interval;
  let clearedInterval = false;
  let ready = false;
  let ticks = 0;
  let released = 0;
  let fail = false;
  const flags = [];
  const context = {
    rpc: { exports: {} },
    Module: { getGlobalExportByName: () => 'log' },
    Memory: { allocUtf8String: value => value },
    NativeFunction: function () { return (_level, _tag, message) => logs.push(message); },
    console: { log: message => logs.push(message) },
    setTimeout: () => 1,
    clearTimeout: () => {},
    setImmediate: callback => { immediate = callback; },
    setInterval: callback => { interval = callback; return 2; },
    clearInterval: id => { assert.equal(id, 2); clearedInterval = true; },
    Il2Cpp: {
      // Managed calls are only safe on a thread that perform() has attached.
      perform: (callback, flag) => { flags.push(flag); return Promise.resolve(callback()); },
      domain: { tryAssembly: () => ready },
    },
    createUnityOverlay: () => ({
      tick() { ticks++; if (fail) throw new Error('test failure'); },
      release() { released++; },
    }),
    Date,
  };
  vm.runInNewContext(source, context);
  context.rpc.exports.init();
  assert.ok(logs.some(message => message.includes('script started')));
  immediate();
  interval();
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(ticks, 0);
  ready = true;
  interval();
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(ticks, 1);
  assert.deepEqual(flags, ['main', 'main', 'main']);
  fail = true;
  interval();
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(released, 1);
  assert.equal(clearedInterval, true);
  assert.ok(logs.some(message => message.includes('Unity overlay stopped: Error: test failure')));
}

main().catch(error => { console.error(error); process.exitCode = 1; });
