'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

const source = fs.readFileSync('launcher/app/src/main/assets/load_overlay.js', 'utf8');

function run(moduleLoad, parameters, setenvResult = 0) {
  const messages = [];
  const calls = [];
  const context = {
    rpc: { exports: {} },
    Module: { load: moduleLoad, getGlobalExportByName: name => name },
    Memory: { allocUtf8String: value => value },
    NativeFunction: function (name) {
      assert.equal(name, 'setenv');
      return (...args) => { calls.push(args); return setenvResult; };
    },
    console: {
      log: message => messages.push(message),
      error: message => messages.push(message),
    },
  };
  vm.runInNewContext(source, context);
  return { messages, calls, init: () => context.rpc.exports.init('early', parameters) };
}

const success = run(path => ({ path }), { library: '/test/overlay.so', renderer: 'surface' });
success.init();
assert.deepEqual(success.messages, ['Universal LIB loaded: /test/overlay.so']);
assert.deepEqual(success.calls, [['UNIVERSAL_LIB_RENDERER', 'surface', 1]]);
for (const renderer of ['auto', 'gles']) {
  const selected = run(path => ({ path }), { library: '/test/overlay.so', renderer });
  selected.init();
  assert.deepEqual(selected.calls, [['UNIVERSAL_LIB_RENDERER', renderer, 1]]);
}

const missing = run(() => { throw new Error('unexpected load'); }, {});
assert.throws(missing.init, /Overlay library path missing/);
assert.match(missing.messages[0], /Universal LIB load failed:.*path missing/);

const failure = run(() => { throw new Error('permission denied'); },
                    { library: '/test/overlay.so', renderer: 'auto' });
assert.throws(failure.init, /permission denied/);
assert.match(failure.messages[0], /Universal LIB load failed:.*permission denied/);

const invalid = run(() => { throw new Error('unexpected load'); },
                    { library: '/test/overlay.so', renderer: 'vulkan' });
assert.throws(invalid.init, /Invalid overlay renderer/);
const noEnvironment = run(() => { throw new Error('unexpected load'); },
                          { library: '/test/overlay.so', renderer: 'gles' }, -1);
assert.throws(noEnvironment.init, /Could not select overlay renderer/);
