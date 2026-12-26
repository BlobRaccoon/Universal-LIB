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
      const hookExport = new NativeFunction(library.getExportByName('ulib_hook_export'),
                                            'void', ['pointer', 'pointer']);
      // Games may call these directly instead of asking xrGetInstanceProcAddr.
      const exportNames = [
        'xrCreateInstance',
        'xrDestroyInstance',
        'xrCreateSession',
        'xrDestroySession',
        'xrEndFrame',
        'xrPollEvent',
        'xrCreateAction',
        'xrDestroyAction',
        'xrSuggestInteractionProfileBindings',
        'xrGetActionStateBoolean',
        'xrGetActionStateFloat',
      ];
      let done = false;
      Process.attachModuleObserver({
        onAdded(module) {
          if (done || module.name !== 'libopenxr_loader.so') return;
          const target = module.findExportByName('xrGetInstanceProcAddr');
          if (target) {
            done = true;
            hook(target);
            for (const name of exportNames) {
              const address = module.findExportByName(name);
              if (!address) continue;
              hookExport(Memory.allocUtf8String(name), address);
            }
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
