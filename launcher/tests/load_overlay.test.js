'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

const source = fs.readFileSync('launcher/app/src/main/assets/load_overlay.js', 'utf8');

function run(moduleLoad, parameters) {
  const messages = [];
  const context = {
    rpc: { exports: {} },
    Module: { load: moduleLoad },
    console: {
      log: message => messages.push(message),
      error: message => messages.push(message),
    },
  };
  vm.runInNewContext(source, context);
  return { messages, init: () => context.rpc.exports.init('early', parameters) };
}

const success = run(path => ({ path }), { library: '/test/overlay.so' });
success.init();
assert.deepEqual(success.messages, ['Universal LIB loaded: /test/overlay.so']);

const missing = run(() => { throw new Error('unexpected load'); }, {});
assert.throws(missing.init, /Overlay library path missing/);
assert.match(missing.messages[0], /Universal LIB load failed:.*path missing/);

const failure = run(() => { throw new Error('permission denied'); }, { library: '/test/overlay.so' });
assert.throws(failure.init, /permission denied/);
assert.match(failure.messages[0], /Universal LIB load failed:.*permission denied/);
