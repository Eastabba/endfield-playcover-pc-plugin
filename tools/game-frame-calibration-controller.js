// Trusted, explicitly loaded bounded diagnostic. No presentation or game settings.
// Run only in the identity-checked current process and unload after completion.
(() => {
  if (Process.id !== 57634) throw Error('PID gate');
  const tag = 'panD57634';
  const unity = Process.getModuleByName('UnityFramework');
  const primary = Process.getModuleByName('libUnityFPSResolutionUnlocker.dylib');
  const symbols = primary.enumerateSymbols();
  const before = symbols.find(s => s.name === '_ZL29ufr_cpp_spatial_before_renderP11objc_objectP23MTLRenderPassDescriptor');
  const key = symbols.find(s => s.name === '_ZL27g_ufr_cpp_spatial_frame_key');
  if (!before || !key) throw Error('Actual Spatial symbols missing');
  const driver = Process.getModuleByName('libUFRGameFrameInputs-b1db8082adea9a1d.dylib');
  const observe = new NativeFunction(driver.getExportByName('ufr_fg_inputs_observe'), 'void', ['pointer', 'pointer', 'int']);
  const state = new NativeFunction(driver.getExportByName('ufr_fg_inputs_state'), 'uint64', []);
  const arm = new NativeFunction(driver.getExportByName('ufr_fg_inputs_arm'), 'int', ['pointer', 'pointer', 'uint', 'double']);
  const isMain = new NativeFunction(Module.getGlobalExportByName('pthread_main_np'), 'int', []);
  const tagPointer = Memory.allocUtf8String(tag);
  let observer, cameraHook, mainHook, timer, poll, finished = false, armed = null;
  let previous = null, callbacks = 0, sceneCalls = 0, trigger = null;
  const records = [], started = Date.now();
  function readState() {
    const v = Number(state());
    return {encoded: v % 65536, completed: Math.floor(v / 65536) % 65536, errors: Math.floor(v / 4294967296)};
  }
  function finish(reason) {
    if (finished) return;
    finished = true;
    observer?.detach(); cameraHook?.detach(); mainHook?.detach(); clearTimeout(timer); clearInterval(poll);
    send({kind: 'calibration-finished', tag, pid: Process.id, at: new Date().toISOString(),
      reason, armed, callbacks, sceneCalls, trigger, records, elapsedMs: Date.now() - started,
      state: readState(), controllerHooksDetached: true, displayUnchanged: true,
      cameraPairing: 'CPU scene parameter snapshots only; exact GPU frame association remains unproven'});
  }
  observer = Interceptor.attach(before.address, {
    onEnter(args) { this.cb = args[0]; this.descriptor = args[1]; callbacks++; observe(this.cb, this.descriptor, 0); },
    onLeave() { observe(this.cb, this.descriptor, 1); }
  });
  // Actual resolve_icall target + exact runtime metadata in fg-render-params-metadata.
  // CPU camera movement is only an arm trigger, not an asserted GPU-frame identity.
  cameraHook = Interceptor.attach(unity.base.add(0x117d3418), {
    onEnter(args) {
      if (finished) return;
      try {
        const p = args[1];
        if (p.isNull() || p.add(216).readInt() !== 2016 || p.add(220).readInt() !== 1260) return;
        const v = p.add(40).readPointer(), o = p.add(24).readPointer();
        if (v.isNull() || o.isNull()) return;
        sceneCalls++;
        const rotation = Array.from({length: 12}, (_, i) => v.add(i * 4).readFloat());
        const change = previous ? Math.max(...rotation.map((x, i) => Math.abs(x - previous[i]))) : 0;
        previous = rotation;
        const record = {at: new Date().toISOString(), frame: p.add(96).readUInt(),
          threadId: this.threadId, main: isMain(), rotationChange: change,
          sceneFrameCount: o.add(64).readUInt(), time: o.add(40).readFloat(), deltaTime: o.add(56).readFloat(),
          jitter: Array.from({length: 4}, (_, i) => o.add(16 + i * 4).readFloat()),
          view: Array.from({length: 16}, (_, i) => v.add(i * 4).readFloat()),
          projection: Array.from({length: 16}, (_, i) => v.add(128 + i * 4).readFloat())};
        if (armed === null && !trigger && change > .002) {
          trigger = record;
          send({kind: 'calibration-motion-triggered', tag, trigger});
        }
        if (trigger && records.length < 16) records.push(record);
      } catch (e) { finish('camera-read-error:' + e); }
    }
  });
  const apply = symbols.find(s => s.name === '_ZL9apply_allv');
  if (!apply) throw Error('main tick symbol missing');
  mainHook = Interceptor.attach(apply.address, {onLeave() {
    if (armed !== null || !trigger || !isMain()) return;
    armed = arm(key.address, tagPointer, 2, 5);
    send({kind: 'calibration-armed', tag, result: armed, at: new Date().toISOString()});
    if (armed !== 1) finish('main-arm-rejected');
  }});
  poll = setInterval(() => {
    if (armed !== 1) return;
    const s = readState();
    if (s.errors) finish('native-error');
    else if (s.completed === 2) finish('two-actual-GPU-readbacks-completed');
  }, 100);
  timer = setTimeout(() => finish('bounded-timeout'), 20000);
  send({kind: 'calibration-ready', pid: Process.id, tag, at: new Date().toISOString(),
    trigger: 'actual CPU scene view rotation changes >0.002; 20s maximum, native2frame/5s budget'});
})();
