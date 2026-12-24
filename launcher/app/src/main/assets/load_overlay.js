'use strict';

rpc.exports = {
  init(stage, parameters) {
    try {
      if (!parameters || typeof parameters.library !== 'string')
        throw new Error('Overlay library path missing');
      const library = Module.load(parameters.library);
      console.log('Universal LIB loaded: ' + library.path);
    } catch (error) {
      console.error('Universal LIB load failed: ' + error);
      throw error;
    }
  }
};
