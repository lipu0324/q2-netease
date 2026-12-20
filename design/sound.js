// A quiet, original arpeggio for the offline demo. No calls to an account or media service.
const synth = (() => {
  let context,
    bus,
    next = 0,
    beat = 0,
    timer,
    theme = 0,
    volume = 0.26;
  const notes = [
    [0, 7, 12, 16, 19, 16, 12, 7],
    [-3, 4, 9, 12, 16, 12, 9, 4],
    [-5, 2, 7, 11, 14, 11, 7, 2],
    [-7, 0, 5, 9, 12, 9, 5, 0],
  ];
  const interval = () => [0.38, 0.45, 0.42, 0.48, 0.41, 0.36][theme % 6];
  function strike(at, pitch, loudness, sustain) {
    const node = context.createOscillator(),
      env = context.createGain();
    node.type = "sine";
    node.frequency.value = 220 * Math.pow(2, pitch / 12);
    env.gain.setValueAtTime(0, at);
    env.gain.linearRampToValueAtTime(loudness, at + 0.018);
    env.gain.exponentialRampToValueAtTime(0.0001, at + sustain);
    node.connect(env).connect(bus);
    node.start(at);
    node.stop(at + sustain + 0.03);
  }
  function tick() {
    if (!bus || context.state !== "running") return;
    if (next < context.currentTime - 0.2) next = context.currentTime;
    while (next < context.currentTime + 0.14) {
      const row = notes[(Math.floor(beat / 8) + theme) % notes.length];
      const root = [0, 5, -2, 3, -5, 2][theme % 6];
      const note = row[beat % 8] + root;
      if (beat % 8 === 0) strike(next, row[0] + root - 12, 0.18, 2.6);
      strike(next, note, beat % 4 === 0 ? 0.21 : 0.13, 1.8);
      strike(next, note + 12, 0.025, 0.92);
      ++beat;
      next += interval();
    }
  }
  function stop() {
    clearInterval(timer);
    if (!bus) return;
    const old = bus;
    bus = null;
    old.gain.setTargetAtTime(0, context.currentTime, 0.012);
    setTimeout(() => old.disconnect(), 140);
  }
  function play(id, seconds) {
    stop();
    try {
      const Audio = window.AudioContext || window.webkitAudioContext;
      if (!Audio) return;
      context ??= new Audio();
      context.resume().catch(() => {});
      theme = id;
      beat = Math.floor(seconds / interval());
      next = context.currentTime + 0.025;
      bus = context.createGain();
      bus.gain.value = volume;
      bus.connect(context.destination);
      tick();
      timer = setInterval(tick, 95);
    } catch {
      stop();
    }
  }
  function level(delta) {
    volume = Math.min(0.76, Math.max(0, volume + delta * 0.025));
    if (bus) bus.gain.setTargetAtTime(volume, context.currentTime, 0.015);
  }
  return { play, stop, level };
})();
