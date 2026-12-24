'use strict';

rpc.exports = {
  init(stage, parameters) {
    try {
      if (!parameters || typeof parameters.library !== 'string')
        throw new Error('Overlay library path missing');
      if (!['auto', 'surface', 'gles'].includes(parameters.renderer))
        throw new Error('Invalid overlay renderer');
      const setenv = new NativeFunction(Module.getGlobalExportByName('setenv'),
                                        'int', ['pointer', 'pointer', 'int']);
      if (setenv(Memory.allocUtf8String('UNIVERSAL_LIB_RENDERER'),
                 Memory.allocUtf8String(parameters.renderer), 1) !== 0)
        throw new Error('Could not select overlay renderer');
      const library = Module.load(parameters.library);
      const hook = new NativeFunction(library.getExportByName('ulib_hook_gipa'),
                                      'void', ['pointer']);
      let done = false;
      Process.attachModuleObserver({
        onAdded(module) {
          if (done || module.name !== 'libopenxr_loader.so') return;
          const target = module.findExportByName('xrGetInstanceProcAddr');
          if (target) {
            done = true;
            hook(target);
          }
        }
      });
      console.log('Universal LIB loaded: ' + library.path);
    } catch (error) {
      console.error('Universal LIB load failed: ' + error);
      throw error;
    }
  }
};
