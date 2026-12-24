import 'frida-il2cpp-bridge';
import { createUnityOverlay } from './unity-ui.js';

const androidLog = new NativeFunction(Module.getGlobalExportByName('__android_log_write'),
  'int', ['int', 'pointer', 'pointer']);
const tag = Memory.allocUtf8String('UniversalLIB');
function log(message) {
  androidLog(4, tag, Memory.allocUtf8String(message));
}

rpc.exports = {
  init() {
    console.log('Universal LIB Unity script started; waiting for IL2CPP.');
    log('Unity overlay script started; waiting for IL2CPP');
    let active = true;
    const timeout = setTimeout(() => {
      if (active) log('Unity overlay is still waiting for IL2CPP or its main thread');
    }, 15000);
    setImmediate(() => {
      Il2Cpp.perform(() => {
        try {
          let overlay = null;
          let pending = false;
          const interval = setInterval(() => {
            if (pending || !active) return;
            pending = true;
            Il2Cpp.mainThread.schedule(() => {
              try {
                if (!overlay) {
                  if (!Il2Cpp.domain.tryAssembly('UnityEngine.CoreModule') ||
                      !Il2Cpp.domain.tryAssembly('UnityEngine.TextRenderingModule')) return;
                  overlay = createUnityOverlay(Il2Cpp, Memory, log);
                  clearTimeout(timeout);
                  log('Unity overlay initialized; waiting for a camera');
                }
                overlay.tick(Date.now());
              } catch (error) {
                active = false;
                clearInterval(interval);
                clearTimeout(timeout);
                log('ERROR: Unity overlay stopped: ' + error);
                try {
                  if (overlay) overlay.release();
                } catch (cleanupError) {
                  log('ERROR: Unity overlay cleanup failed: ' + cleanupError);
                }
              }
            }).catch(error => {
              active = false;
              clearInterval(interval);
              clearTimeout(timeout);
              log('ERROR: Unity main-thread scheduling failed: ' + error);
            }).finally(() => { pending = false; });
          }, 500);
        } catch (error) {
          active = false;
          clearTimeout(timeout);
          log('ERROR: Unity overlay initialization failed: ' + error);
        }
      }, 'main').catch(error => {
        active = false;
        clearTimeout(timeout);
        log('ERROR: Unity IL2CPP initialization failed: ' + error);
      });
    });
  }
};
