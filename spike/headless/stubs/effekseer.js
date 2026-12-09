// Headless spike stand-in for js/libs/effekseer.min.js (the real runtime will put a native
// Effekseer behind this API). Effects "load" and finish at once; nothing is drawn.
var effekseer = (() => {
  const handle = () => ({ exists: false, stop() {}, setLocation() {}, setRotation() {}, setScale() {}, setSpeed() {},
    setAllColor() {}, setTargetLocation() {}, setPaused() {}, setShown() {}, setMatrix() {}, setDynamicInput() {} });
  const context = () => ({
    init() { return true; }, setRestorationOfStatesFlag() {}, update() {}, beginUpdate() {}, endUpdate() {}, updateHandle() {},
    draw() {}, beginDraw() {}, endDraw() {}, drawHandle() {}, setProjectionMatrix() {}, setCameraMatrix() {},
    setProjectionPerspective() {}, setProjectionOrthographic() {}, setCameraLookAt() {}, stopAll() {}, releaseEffect() {},
    loadEffect(path, scale, onload, onerror) { const e = { isLoaded: false }; setTimeout(() => { e.isLoaded = true; if (onload) onload(); }, 0); return e; },
    play() { return handle(); }, setResourceLoader() {}, getRestorationOfStatesFlag() { return false; },
  });
  return { initRuntime(path, onload, onerror) { setTimeout(() => onload && onload(), 0); }, createContext: context,
    releaseContext() {}, setImageCrossOrigin() {}, isMinimumRequirementMet: () => true };
})();
