'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

const source = fs.readFileSync('launcher/app/src/main/assets/load_overlay.js', 'utf8');

function run(moduleLoad, parameters, setenvResult = 0, initiallyLoaded = []) {
  const messages = [];
  const calls = [];
  const hooks = [];
  const exports = [];
  let observer;
  const context = {
    rpc: { exports: {} },
    Module: { load: moduleLoad, getGlobalExportByName: name => name },
    Memory: { allocUtf8String: value => value },
    NativeFunction: function (name) {
      if (name === 'setenv')
        return (...args) => { calls.push(args); return setenvResult; };
      if (name === 'ulib_hook_export')
        return (symbol, address) => exports.push([symbol, address]);
      assert.equal(name, 'ulib_hook_gipa');
      return target => hooks.push(target);
    },
    Process: { attachModuleObserver(value) {
      observer = value;
      initiallyLoaded.forEach(module => observer.onAdded(module));
    } },
    console: {
      log: message => messages.push(message),
      error: message => messages.push(message),
    },
  };
  vm.runInNewContext(source, context);
  return { messages, calls, hooks, exports, add: module => observer.onAdded(module),
    init: () => context.rpc.exports.init('early', parameters) };
}

function library(path) {
  return { path, getExportByName: name => {
    assert.match(name, /^ulib_hook_(gipa|export)$/);
    return name;
  } };
}
function loader(target) {
  return { name: 'libopenxr_loader.so', findExportByName: name => {
    if (name === 'xrGetInstanceProcAddr') return target;
    return name === 'xrCreateInstance' ? 'create' : null;
  } };
}

const success = run(library, { library: '/test/overlay.so', renderer: 'surface' });
success.init();
assert.deepEqual(success.messages, ['Universal LIB loaded: /test/overlay.so']);
assert.deepEqual(success.exports, []);
assert.deepEqual(success.calls, [['UNIVERSAL_LIB_RENDERER', 'surface', 1]]);
success.add({ name: 'other.so' });
success.add(loader(null));
success.add(loader('gipa'));
success.add(loader('duplicate'));
assert.deepEqual(success.hooks, ['gipa']);
assert.deepEqual(success.exports, [['xrCreateInstance', 'create']]);
const existing = run(library, { library: '/test/overlay.so', renderer: 'auto' }, 0,
                     [loader('already-loaded')]);
existing.init();
existing.add(loader('duplicate'));
assert.deepEqual(existing.hooks, ['already-loaded']);
for (const renderer of ['auto', 'gles']) {
  const selected = run(library, { library: '/test/overlay.so', renderer });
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

const missingHook = run(path => ({ path, getExportByName: () => {
  throw new Error('missing hook export');
} }), { library: '/test/overlay.so', renderer: 'auto' });
assert.throws(missingHook.init, /missing hook export/);
assert.match(missingHook.messages[0], /Universal LIB load failed:.*missing hook export/);
