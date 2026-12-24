export function createUnityOverlay(il2cpp, memory, log) {
  const core = il2cpp.domain.assembly('UnityEngine.CoreModule').image;
  const textImage = il2cpp.domain.assembly('UnityEngine.TextRenderingModule').image;
  const cameraClass = core.class('UnityEngine.Camera');
  const objectClass = core.class('UnityEngine.Object');
  const gameObjectClass = core.class('UnityEngine.GameObject');
  const vectorClass = core.class('UnityEngine.Vector3');
  const rendererClass = core.class('UnityEngine.MeshRenderer');
  const timeClass = core.class('UnityEngine.Time');
  const textClass = textImage.class('UnityEngine.TextMesh');
  const fontClass = textImage.class('UnityEngine.Font');
  const getCamera = cameraClass.method('get_main', 0);
  const getFrameCount = timeClass.method('get_frameCount', 0);
  const destroy = objectClass.method('Destroy', 1);
  let cameraHandle = null;
  let gameObject = null;
  let text = null;
  let previousFrames = null;
  let previousTime = null;
  let waitingLogged = false;

  function vector(x, y, z) {
    const pointer = memory.alloc(12);
    pointer.writeFloat(x);
    pointer.add(4).writeFloat(y);
    pointer.add(8).writeFloat(z);
    return new il2cpp.ValueType(pointer, vectorClass.type);
  }

  function release() {
    if (text) {
      text.free();
      text = null;
    }
    if (gameObject) {
      try {
        const target = gameObject.target;
        if (target) destroy.invoke(target);
      } finally {
        gameObject.free();
        gameObject = null;
        cameraHandle = null;
      }
    }
  }

  function attach(camera) {
    const object = gameObjectClass.new();
    const handle = object.ref(false);
    let textHandle = null;
    try {
      const transform = object.method('get_transform', 0).invoke();
      const cameraTransform = camera.method('get_transform', 0).invoke();
      transform.method('SetParent', 2).invoke(cameraTransform, false);
      transform.method('set_localPosition', 1).invoke(vector(0.10, 0.10, 0.5));
      const mesh = object.method('AddComponent', 1)
        .overload('System.Type').invoke(textClass.type.object);
      if (mesh.isNull()) throw new Error('Unity did not create TextMesh');
      let font = mesh.method('get_font', 0).invoke().asNullable();
      if (!font) {
        const getDefault = fontClass.tryMethod('GetDefault', 0);
        if (getDefault) font = getDefault.invoke().asNullable();
        if (!font) throw new Error('Unity has no available default TextMesh font');
        mesh.method('set_font', 1).invoke(font);
      }
      const renderer = object.method('GetComponent', 1)
        .overload('System.Type').invoke(rendererClass.type.object).asNullable();
      const material = font.method('get_material', 0).invoke().asNullable();
      if (!renderer || !material) throw new Error('Unity TextMesh renderer or font material is unavailable');
      renderer.method('set_sharedMaterial', 1).invoke(material);
      mesh.method('set_fontSize', 1).invoke(48);
      mesh.method('set_characterSize', 1).invoke(0.01);
      mesh.method('set_text', 1).invoke(il2cpp.string('FPS: --'));
      textHandle = mesh.ref(false);
      const newCameraHandle = camera.handle.toString();
      log('Unity FPS text created and attached to the main camera');
      gameObject = handle;
      text = textHandle;
      cameraHandle = newCameraHandle;
    } catch (error) {
      if (textHandle) textHandle.free();
      try {
        destroy.invoke(object);
      } finally {
        handle.free();
      }
      throw error;
    }
  }

  function tick(now) {
    const camera = getCamera.invoke().asNullable();
    if (!camera) {
      release();
      if (!waitingLogged) log('Waiting for Unity main camera');
      waitingLogged = true;
      previousFrames = null;
      previousTime = null;
      return;
    }
    waitingLogged = false;
    if (!gameObject || cameraHandle !== camera.handle.toString()) {
      release();
      attach(camera);
      previousFrames = null;
      previousTime = null;
    }
    const frames = getFrameCount.invoke();
    if (previousTime !== null && now > previousTime && frames >= previousFrames) {
      const fps = (frames - previousFrames) * 1000 / (now - previousTime);
      const target = text.target;
      if (!target) throw new Error('Unity FPS text was destroyed');
      target.method('set_text', 1).invoke(il2cpp.string(`FPS: ${fps.toFixed(1)}`));
    }
    previousFrames = frames;
    previousTime = now;
  }

  return { tick, release };
}
