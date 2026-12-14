(() => {
  const unity = Process.findModuleByName('UnityFramework');
  if (!unity) {
    send({ kind: 'error', error: 'UnityFramework not loaded' });
    return;
  }

  const base = unity.base;
  const consume = base.add(0x11665c70);
  let calls = 0;
  let frames = 0;

  Interceptor.attach(consume, {
    onEnter(args) {
      calls++;
      if (calls > 12 && calls % 200 !== 0) return;
      const out = { kind: 'motion-pcm', call: calls };
      try {
        const self = args[0];
        const buffer = args[1];
        out.self = self.toString();
        out.buffer = buffer.toString();
        out.data = buffer.readPointer().toString();
        out.valid = buffer.add(8).readU8();
        out.samples = buffer.add(0x10).readU16();
        out.v18 = buffer.add(0x18).readU32();
        out.v1c = buffer.add(0x1c).readU32();
        out.v20 = buffer.add(0x20).readU32();
        out.self20 = self.add(0x20).readU32();
        out.self24 = self.add(0x24).readU32();
        out.self2c = self.add(0x2c).readU32();
        out.self34 = self.add(0x34).readFloat();
        out.self38 = self.add(0x38).readFloat();
        out.peak = self.add(0x30).readFloat();
        out.gain0 = this.context.s0.toString();
        out.gain1 = this.context.s1.toString();
        const total = out.samples || 0;
        const half = out.self24 || 0;
        const ptr = buffer.readPointer();
        const values = [];
        for (let i = 0; i < Math.min(total, 12); i++) values.push(ptr.add(i * 4).readFloat());
        out.first = values;
        if (total > 0 && half > 0 && half * 2 <= total) {
          const summarize = (start) => {
            let sum = 0, peak = 0, crossings = 0, previous = 0;
            for (let i = 0; i < half; i++) {
              const value = ptr.add((start + i) * 4).readFloat();
              sum += value * value;
              peak = Math.max(peak, Math.abs(value));
              if (i && ((value < 0) !== (previous < 0))) crossings++;
              previous = value;
            }
            return { rms: Math.sqrt(sum / half), peak, crossings };
          };
          out.half = [summarize(0), summarize(half)];
          const interleaved = [];
          for (let i = 0; i < Math.min(half, 8); i++) interleaved.push(ptr.add((half + i) * 4).readFloat());
          out.secondFirst = interleaved;
        }
        frames += out.samples || 0;
        out.totalSamples = frames;
      } catch (error) {
        out.error = String(error);
      }
      send(out);
    }
  });

  send({ kind: 'ready', base: base.toString(), consume: consume.toString() });
})();
