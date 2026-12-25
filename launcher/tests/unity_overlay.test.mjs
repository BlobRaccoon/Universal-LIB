import assert from 'node:assert/strict';
import { createUnityOverlay } from '../unity-overlay/unity-ui.js';

let frames = 100;
let cameraId = null;
let objects = 0;
let destroyed = 0;
let freed = 0;
const updates = [];
const logs = [];
let defaultFontCalls = 0;
const material = { asNullable() { return this; } };
const font = {
  asNullable() { return this; },
  method(name) {
    assert.equal(name, 'get_material');
    return { invoke() { return material; } };
  },
};
const renderer = {
  asNullable() { return this; },
  method(name) {
    assert.equal(name, 'set_sharedMaterial');
    return { invoke(value) { assert.equal(value, material); } };
  },
};

function ref(target) {
  return { target, free() { freed++; } };
}
const transform = {
  method(name) {
    if (name === 'SetParent') return { invoke() {} };
    if (name === 'set_localPosition') return { invoke(value) {
      assert.deepEqual(value.pointer.values, [0.1, 0.1, 0.5]);
    } };
    throw new Error(name);
  },
};
const mesh = {
  isNull() { return false; },
  ref() { return ref(this); },
  method(name) {
    if (name === 'get_font') return { invoke() { return { asNullable() { return null; } }; } };
    if (name === 'set_font') return { invoke(value) { assert.equal(value, font); } };
    if (name === 'set_text') return { invoke(value) { updates.push(value); } };
    if (name === 'set_fontSize' || name === 'set_characterSize') return { invoke() {} };
    throw new Error(name);
  },
};
const classes = {
  'UnityEngine.Camera': { tryMethod() { return null; }, method() {
    return { invoke() { return { asNullable() {
      return cameraId === null ? null : {
        handle: { toString() { return cameraId; } },
        method() { return { invoke() { return transform; } }; },
      };
    } }; } };
  } },
  'UnityEngine.Object': { method() {
    return { invoke() { destroyed++; } };
  } },
  'UnityEngine.GameObject': { new() {
    objects++;
    return {
      ref() { return ref(this); },
      method(name) {
        if (name === 'get_transform') return { invoke() { return transform; } };
        if (name === 'AddComponent' || name === 'GetComponent') return { overload(type) {
          assert.equal(type, 'System.Type');
          return { invoke() { return name === 'AddComponent' ? mesh : renderer; } };
        } };
        throw new Error(name);
      },
    };
  } },
  'UnityEngine.Vector3': { type: 'vector3' },
  'UnityEngine.MeshRenderer': { type: { object: 'renderer-type' } },
  'UnityEngine.Time': { method() { return { invoke() { return frames; } }; } },
  'UnityEngine.TextMesh': { type: { object: 'text-type' } },
  'UnityEngine.Font': { tryMethod() { return { invoke() { defaultFontCalls++; return font; } }; } },
};
const il2cpp = {
  domain: { assembly() { return { image: { class(name) {
    assert.ok(classes[name], `unexpected class ${name}`);
    return classes[name];
  } } }; } },
  ValueType: class { constructor(pointer, type) { this.pointer = pointer; this.type = type; } },
  string(value) { return value; },
};
const memory = { alloc() {
  const values = [];
  return {
    values,
    writeFloat(value) { values[0] = value; },
    add(offset) { return { writeFloat(value) { values[offset / 4] = value; } }; },
  };
} };

const overlay = createUnityOverlay(il2cpp, memory, message => logs.push(message));
overlay.tick(1000);
overlay.tick(1500);
assert.equal(objects, 0);
assert.equal(logs.length, 1);
cameraId = 'camera-a';
overlay.tick(2000);
assert.equal(objects, 1);
assert.equal(defaultFontCalls, 1);
assert.deepEqual(updates, ['FPS: --']);
frames = 145;
overlay.tick(2500);
assert.equal(updates.at(-1), 'FPS: 90.0');
cameraId = 'camera-b';
frames = 200;
overlay.tick(3000);
assert.equal(objects, 2);
assert.equal(destroyed, 1);
assert.equal(freed, 2);
frames = 245;
overlay.tick(3500);
assert.equal(updates.at(-1), 'FPS: 90.0');
cameraId = null;
overlay.tick(4000);
assert.equal(destroyed, 2);
assert.equal(freed, 4);
cameraId = 'camera-b';
overlay.tick(4500);
assert.equal(objects, 3);
overlay.release();
assert.equal(destroyed, 3);
assert.equal(freed, 6);
overlay.release();
assert.equal(destroyed, 3);
