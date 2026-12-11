// Web Audio and <audio> on the native mixer. audio/tone.ogg: stereo, 44100 Hz, 1 s,
// 440 Hz left / 660 Hz right at 0.5 (tests/tools/make-tone.c). Output levels come from
// __mvmzTest.audioStats() (peaks since the last call); the virtual clock runs at 60 fps.
const T = __mvmzTest;
const load = (url) => new Promise((res, rej) => {
  const x = new XMLHttpRequest();
  x.open('GET', url); x.responseType = 'arraybuffer';
  x.onload = () => res(x.response); x.onerror = rej; x.send();
});
const ctx = new AudioContext();
let tone = null;
const getTone = async () => tone || (tone = await ctx.decodeAudioData(await load('audio/tone.ogg')));
const crossings = (a, from, to) => { let n = 0; for (let i = from + 1; i < to; i++) if ((a[i - 1] < 0) !== (a[i] < 0)) n++; return n; };
const peaks = () => T.audioStats();
const near = (got, want, tol, what) => ok(Math.abs(got - want) <= tol, (what || 'value') + ' ' + got + ' not within ' + tol + ' of ' + want);
const ended = (node) => new Promise((res) => node.addEventListener('ended', res));

test('context basics', () => {
  eq(ctx.sampleRate, 48000); eq(ctx.state, 'running');
  ok(ctx.destination instanceof AudioDestinationNode);
  eq(typeof ctx.currentTime, 'number');
  ok(window.webkitAudioContext === AudioContext);
});
test('currentTime follows the clock', async () => {
  const t0 = ctx.currentTime;
  await frames(30);
  near(ctx.currentTime - t0, 0.5, 0.05, 'seconds after 30 frames');
});
test('decodeAudioData: Ogg Vorbis', async () => {
  const b = await getTone();
  ok(b instanceof AudioBuffer);
  eq(b.numberOfChannels, 2); eq(b.sampleRate, 44100); eq(b.length, 44100);
  near(b.duration, 1, 1e-9, 'duration');
  const L = b.getChannelData(0), R = b.getChannelData(1);
  ok(L instanceof Float32Array); eq(L.length, 44100);
  // 0.1 s of a 440 Hz sine crosses zero 88 times, 660 Hz 132 times
  near(crossings(L, 22050, 26460), 88, 2, 'left zero crossings');
  near(crossings(R, 22050, 26460), 132, 2, 'right zero crossings');
  let m = 0; for (let i = 4410; i < 40000; i++) m = Math.max(m, Math.abs(L[i]));
  near(m, 0.5, 0.05, 'left amplitude');
});
test('decodeAudioData: callbacks and errors', async () => {
  const bytes = await load('audio/tone.ogg');
  const viaCb = await new Promise((res, rej) => ctx.decodeAudioData(bytes.slice(0), res, rej));
  eq(viaCb.length, 44100);
  let cbErr = null;
  const e = await ctx.decodeAudioData(new Uint8Array([1, 2, 3, 4]).buffer, null, (x) => { cbErr = x; }).then(() => null, (x) => x);
  ok(e, 'rejected'); eq(e.name, 'EncodingError'); ok(cbErr === e, 'error callback got the same error');
});
test('AudioBuffer: create, copy, errors', () => {
  const b = ctx.createBuffer(2, 100, 22050);
  eq([b.numberOfChannels, b.length, b.sampleRate], [2, 100, 22050]);
  near(b.duration, 100 / 22050, 1e-12);
  b.copyToChannel(new Float32Array([0.25, 0.5]), 1, 98);
  const out = new Float32Array(3);
  b.copyFromChannel(out, 1, 97);
  eq(Array.from(out), [0, 0.25, 0.5]);
  eq(b.getChannelData(0)[5], 0);
  throws(() => b.getChannelData(2), (x) => eq(x.name, 'IndexSizeError'));
  throws(() => ctx.createBuffer(0, 10, 44100), (x) => eq(x.name, 'NotSupportedError'));
  throws(() => ctx.createBuffer(1, 0, 44100), (x) => eq(x.name, 'NotSupportedError'));
  throws(() => ctx.createBuffer(1, 10, 1000), (x) => eq(x.name, 'NotSupportedError'));
  const c = new AudioBuffer({ length: 8, sampleRate: 8000 });
  eq(c.numberOfChannels, 1);
});
test('AudioParam: value and errors', () => {
  const g = ctx.createGain();
  eq(g.gain.value, 1); eq(g.gain.defaultValue, 1);
  g.gain.value = 0.25; eq(g.gain.value, 0.25);
  throws(() => { g.gain.value = NaN; }, (x) => ok(x instanceof TypeError));
  throws(() => g.gain.exponentialRampToValueAtTime(0, 1), (x) => ok(x instanceof RangeError));
  throws(() => g.gain.setValueAtTime(1, -1), (x) => ok(x instanceof RangeError));
  eq(g.gain.setValueAtTime(1, 0), g.gain, 'returns the param');
  const p = ctx.createStereoPanner();
  eq([p.pan.value, p.pan.minValue, p.pan.maxValue], [0, -1, 1]);
});
test('AudioParam: linear ramp is followed', async () => {
  const g = ctx.createGain(), t = ctx.currentTime;
  g.gain.setValueAtTime(0, t);
  g.gain.linearRampToValueAtTime(1, t + 1);
  await frames(30);
  near(g.gain.value, 0.5, 0.06, 'halfway');
  await frames(40);
  eq(g.gain.value, 1);
  g.gain.cancelScheduledValues(0);
});
test('source: plays, ends, ended event', async () => {
  const b = await getTone();
  const s = ctx.createBufferSource();
  s.buffer = b; s.connect(ctx.destination);
  let onended = 0; s.onended = () => onended++;
  const t0 = ctx.currentTime;
  peaks();
  s.start();
  await frames(20);
  const p = peaks();
  near(p.peakL, 0.5, 0.06, 'left peak'); near(p.peakR, 0.5, 0.06, 'right peak');
  await ended(s);
  near(ctx.currentTime - t0, 1, 0.1, 'ended after the buffer');
  eq(onended, 1, 'onended called once');
  await frames(3); peaks(); await frames(5);
  eq(peaks().peakL, 0, 'silent after the end');
});
test('limiter: overlapping copies do not clip; a single sound is untouched', async () => {
  const b = await getTone();
  // one copy at 0.5: no limiting
  let lim0 = peaks().limited;
  const one = ctx.createBufferSource(); one.buffer = b; one.connect(ctx.destination); one.start();
  await frames(20);
  near(peaks().peakL, 0.5, 0.06, 'single copy peak');
  eq(peaks().limited, lim0, 'single copy not limited');
  await ended(one);
  // six copies 1 frame apart (a cursor burst): the sum would reach ~3.0
  lim0 = peaks().limited;
  const srcs = [];
  for (let i = 0; i < 6; i++) {
    const s = ctx.createBufferSource(); s.buffer = b; s.connect(ctx.destination); s.start(); srcs.push(s);
    await frames(1);
  }
  await frames(10);
  const p = peaks();
  ok(p.peakL <= 0.967 && p.peakR <= 0.967, 'peak held below the threshold: ' + p.peakL + ' / ' + p.peakR);
  ok(p.limited > lim0, 'limiter engaged');
  await Promise.all(srcs.map(ended));
  await frames(30);
  const lim1 = peaks().limited;
  const again = ctx.createBufferSource(); again.buffer = b; again.connect(ctx.destination); again.start();
  await frames(20);
  near(peaks().peakL, 0.5, 0.06, 'after release: single copy at full level again');
  eq(peaks().limited, lim1, 'released fully');
  await ended(again);
});
test('source: start/stop rules', () => {
  const s = ctx.createBufferSource();
  throws(() => s.stop(), (x) => eq(x.name, 'InvalidStateError'));
  throws(() => s.start(-1), (x) => ok(x instanceof RangeError));
  s.start();
  throws(() => s.start(), (x) => eq(x.name, 'InvalidStateError'));
  throws(() => s.buffer = {}, (x) => ok(x instanceof TypeError));
});
test('source without a buffer ends at once', async () => {
  const s = ctx.createBufferSource();
  s.connect(ctx.destination);
  const t0 = ctx.currentTime;
  s.start();
  await ended(s);
  ok(ctx.currentTime - t0 < 0.2, 'ended quickly');
});
test('source: stop(when), offset and duration', async () => {
  const b = await getTone();
  const s = ctx.createBufferSource();
  s.buffer = b; s.connect(ctx.destination);
  let t0 = ctx.currentTime;
  s.start(); s.stop(t0 + 0.25);
  await ended(s);
  near(ctx.currentTime - t0, 0.25, 0.08, 'stopped at 0.25 s');
  const d = ctx.createBufferSource();
  d.buffer = b; d.connect(ctx.destination);
  t0 = ctx.currentTime;
  d.start(0, 0.5, 0.2);
  await ended(d);
  near(ctx.currentTime - t0, 0.2, 0.08, 'played 0.2 s');
  const o = ctx.createBufferSource();
  o.buffer = b; o.connect(ctx.destination);
  t0 = ctx.currentTime;
  o.start(0, 0.75);
  await ended(o);
  near(ctx.currentTime - t0, 0.25, 0.08, 'from 0.75 s to the end');
});
test('source: delayed start', async () => {
  const b = await getTone();
  const s = ctx.createBufferSource();
  s.buffer = b; s.connect(ctx.destination);
  await frames(2); peaks();
  s.start(ctx.currentTime + 0.5);
  await frames(20);
  eq(peaks().peakL, 0, 'silent before its start');
  await frames(20);
  ok(peaks().peakL > 0.3, 'playing after its start');
  s.stop();
  await ended(s);
});
test('source: loop until stopped', async () => {
  const b = await getTone();
  const s = ctx.createBufferSource();
  s.buffer = b; s.loop = true; s.connect(ctx.destination);
  let done = false; s.onended = () => { done = true; };
  s.start();
  await frames(90);
  ok(!done, 'still playing after 1.5 s'); peaks(); await frames(5);
  ok(peaks().peakL > 0.3, 'audible in its second loop');
  s.stop();
  await ended(s);
  ok(done);
});
test('source: playbackRate 2 halves the time', async () => {
  const b = await getTone();
  const s = ctx.createBufferSource();
  s.buffer = b; s.playbackRate.value = 2; s.connect(ctx.destination);
  const t0 = ctx.currentTime;
  s.start();
  await ended(s);
  near(ctx.currentTime - t0, 0.5, 0.08, 'played in 0.5 s');
});
test('gain node scales the output', async () => {
  const b = await getTone();
  const g = ctx.createGain(); g.gain.value = 0.25; g.connect(ctx.destination);
  const s = ctx.createBufferSource(); s.buffer = b; s.connect(g);
  s.start(); await frames(5); peaks(); await frames(10);
  near(peaks().peakL, 0.125, 0.03, 'peak at gain 0.25');
  s.stop(); await ended(s);
});
test('panning: StereoPanner and PannerNode', async () => {
  const b = await getTone();
  const p = ctx.createStereoPanner(); p.pan.value = -1; p.connect(ctx.destination);
  const s = ctx.createBufferSource(); s.buffer = b; s.connect(p);
  s.start(); await frames(5); peaks(); await frames(10);
  let q = peaks();
  ok(q.peakL > 0.3 && q.peakR < 0.01, 'pan -1: left only (' + q.peakL + ', ' + q.peakR + ')');
  s.stop(); await ended(s);
  // MV's WebAudio: panner.setPosition(pan, 0, 1 - |pan|), equal-power model
  const pn = ctx.createPanner(); pn.panningModel = 'equalpower'; pn.setPosition(1, 0, 0); pn.connect(ctx.destination);
  const s2 = ctx.createBufferSource(); s2.buffer = b; s2.connect(pn);
  s2.start(); await frames(5); peaks(); await frames(10);
  q = peaks();
  ok(q.peakR > 0.3 && q.peakL < 0.02, 'position x=1: right only (' + q.peakL + ', ' + q.peakR + ')');
  s2.stop(); await ended(s2);
});
test('StereoPanner pan 0.5: equal-power gains from the spec', async () => {
  // stereo input, pan > 0: outL = L * cos(pan * pi/2), outR = R + L * sin(pan * pi/2)
  const b = await getTone(), L = b.getChannelData(0), R = b.getChannelData(1), g = Math.SQRT1_2;
  let wantL = 0, wantR = 0;
  for (let i = 4410; i < 40000; i++) { wantL = Math.max(wantL, Math.abs(L[i] * g)); wantR = Math.max(wantR, Math.abs(R[i] + L[i] * g)); }
  const p = ctx.createStereoPanner(); p.pan.value = 0.5; p.connect(ctx.destination);
  const s = ctx.createBufferSource(); s.buffer = b; s.connect(p);
  s.start(); await frames(5); peaks(); await frames(40);
  const q = peaks();
  near(q.peakL, wantL, 0.02, 'left peak'); near(q.peakR, wantR, 0.03, 'right peak');
  s.stop(); await ended(s);
});
test('finished nodes are released', async () => {
  const b = await getTone();
  await frames(5);
  const before = peaks().nodes;
  for (let i = 0; i < 20; i++) {
    const g = ctx.createGain(); g.connect(ctx.destination);
    const s = ctx.createBufferSource(); s.buffer = b; s.connect(g);
    s.start(); s.stop(ctx.currentTime + 0.05);
  }
  await frames(30);
  T.gc();
  await frames(5);
  const after = peaks().nodes;
  ok(after <= before, 'nodes ' + before + ' -> ' + after);
});
test('stop() then disconnect(): still ends (review finding 2)', async () => {
  const b = await getTone();
  const g = ctx.createGain(); g.connect(ctx.destination);
  const s = ctx.createBufferSource(); s.buffer = b; s.connect(g);
  let n = 0; s.onended = () => n++;
  s.start(); await frames(3);
  s.stop(); s.disconnect();
  await frames(10);
  eq(n, 1, 'onended after stop + disconnect');
  const s2 = ctx.createBufferSource(); s2.buffer = b; s2.connect(g);
  let n2 = 0; s2.onended = () => n2++;
  s2.start(); await frames(3);
  s2.stop(); g.disconnect();   // the chain goes, not the source
  await frames(10);
  eq(n2, 1, 'onended after its gain is disconnected');
});
test('a source that is not connected plays out and ends, as in Chrome', async () => {
  const b = await getTone();
  const s = ctx.createBufferSource(); s.buffer = b;
  const t0 = ctx.currentTime;
  s.start();
  await ended(s);
  near(ctx.currentTime - t0, 1, 0.1, 'ended after the buffer');
});
test('<audio> pause, seek and restart release their sources', async () => {
  const a = new Audio('audio/tone.ogg');
  a.loop = true;
  await a.play(); a.pause();
  await frames(10); T.gc(); await frames(5);
  const before = peaks().nodes;
  for (let i = 0; i < 15; i++) {
    await a.play(); await frames(2);
    if (i % 3 === 1) { a.currentTime = 0.25; await frames(2); }
    a.pause();
  }
  await frames(10); T.gc(); await frames(5);
  const after = peaks().nodes;
  ok(after <= before, 'mixer nodes ' + before + ' -> ' + after);
});
test('<audio> element', async () => {
  const a = new Audio();
  const events = [];
  for (const t of ['loadedmetadata', 'canplaythrough', 'play', 'playing', 'pause', 'ended']) a.addEventListener(t, () => events.push(t));
  a.src = 'audio/tone.ogg';
  a.volume = 0.5;
  await a.play();
  eq(a.paused, false);
  near(a.duration, 1, 1e-6, 'duration');
  await frames(5); peaks(); await frames(10);
  near(peaks().peakL, 0.25, 0.04, 'played at volume 0.5');
  a.pause();
  ok(a.currentTime > 0.1 && a.currentTime < 0.6, 'currentTime ' + a.currentTime);
  const at = a.currentTime;
  await frames(5); peaks(); await frames(5);
  eq(peaks().peakL, 0, 'silent when paused');
  await a.play();
  await new Promise((res) => a.addEventListener('ended', res));
  eq(a.ended, true); eq(a.paused, true);
  ok(at > 0, 'resumed');
  eq(events.filter((e) => e === 'ended').length, 1);
  ok(events.indexOf('loadedmetadata') < events.indexOf('play'), 'metadata before play: ' + events.join(','));
  const bad = new Audio('audio/missing.ogg');
  const err = await bad.play().then(() => null, (x) => x);
  ok(err && bad.error && bad.error.code === 4, 'missing file fails');
});
test('decodeAudioData on the worker pool: many at once, all resolve', async () => {
  const bytes = await load('audio/tone.ogg');
  let sync = true;
  const all = [];
  for (let i = 0; i < 12; i++) all.push(ctx.decodeAudioData(bytes.slice(0)));
  all.push(ctx.decodeAudioData(new ArrayBuffer(8)).then(() => 'decoded', () => 'rejected'));
  Promise.resolve().then(() => { sync = false; });
  const got = await Promise.all(all);
  ok(!sync, 'resolved after the current task');
  for (let i = 0; i < 12; i++) eq([got[i].numberOfChannels, got[i].length, got[i].sampleRate], [2, 44100, 44100], 'buffer ' + i);
  eq(got[12], 'rejected', 'garbage rejects');
});
test('stbvorbis substitute: decodeStream', async () => {
  await new Promise((res, rej) => {
    const s = document.createElement('script');
    s.src = 'js/plugins/stbvorbis_stream.js'; s.onload = res; s.onerror = rej;
    document.body.appendChild(s);
  });
  ok(window.stbvorbis && typeof stbvorbis.decodeStream === 'function');
  const bytes = new Uint8Array(await load('audio/tone.ogg'));
  const chunks = [];
  const result = await new Promise((res) => {
    const input = stbvorbis.decodeStream((r) => {
      if (r.error || r.eof) res(r); else chunks.push(r);
    });
    input({ data: bytes.subarray(0, 1000), eof: false });
    input({ data: bytes.subarray(1000).buffer.slice(1000), eof: false });
    input({ data: null, eof: true });
  });
  eq(result.error, null); eq(result.eof, true);
  ok(chunks.length >= 1);
  eq(chunks[0].sampleRate, 44100); eq(chunks[0].data.length, 2);
  eq(chunks.reduce((n, c) => n + c.data[0].length, 0), 44100, 'frames');
  const bad = await new Promise((res) => {
    const input = stbvorbis.decodeStream(res);
    input({ data: new Uint8Array(8), eof: false }); input({ data: null, eof: true });
  });
  ok(bad.error, 'garbage gives an error');
});
runAfterLoad();
