// Runs the stage viewer's own code (3d.html and the scripts it loads) without a browser, on a stand-in for the page, its
// canvases and WebGL that keeps what is uploaded and drawn. Everything it writes is game art: it stays on this computer.
//   node port/hd2d/bake.js <stage-viewer folder> <out folder> [--marks stage-marks.json] [area ...]
// --marks: the editor's export, used as the viewer would with those marks in the browser
"use strict";
const fs = require('fs'), path = require('path'), zlib = require('zlib'), vm = require('vm');

function png(buffer) {
  let at = 8, width, height, type, deep, palette, alpha;
  const data = [];
  while (at < buffer.length) {
    const n = buffer.readUInt32BE(at), name = buffer.toString('latin1', at + 4, at + 8), body = buffer.subarray(at + 8, at + 8 + n);
    if (name === 'IHDR') { width = body.readUInt32BE(0); height = body.readUInt32BE(4); deep = body[8]; type = body[9]; if (body[12]) throw new Error('interlaced png'); }
    if (name === 'PLTE') palette = body;
    if (name === 'tRNS') alpha = body;
    if (name === 'IDAT') data.push(body);
    at += 12 + n;
  }
  if (deep !== 8 && !(type === 3 && [1, 2, 4].includes(deep))) throw new Error(`png type ${type} depth ${deep}`);
  const step = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[type], line = Math.ceil(width * step * deep / 8), raw = zlib.inflateSync(Buffer.concat(data));
  let flat = Buffer.alloc(line * height);
  for (let y = 0; y < height; y++) {
    const filter = raw[y * (line + 1)];
    for (let x = 0; x < line; x++) {
      const a = x >= step ? flat[y * line + x - step] : 0, b = y ? flat[(y - 1) * line + x] : 0, c = y && x >= step ? flat[(y - 1) * line + x - step] : 0;
      let p = 0;
      if (filter === 1) p = a; else if (filter === 2) p = b; else if (filter === 3) p = (a + b) >> 1;
      else if (filter === 4) { const q = a + b - c, da = Math.abs(q - a), db = Math.abs(q - b), dc = Math.abs(q - c); p = da <= db && da <= dc ? a : db <= dc ? b : c; }
      flat[y * line + x] = (raw[y * (line + 1) + 1 + x] + p) & 255;
    }
  }
  if (deep < 8) {                                   // (palette numbers packed: one a byte)
    const wide = Buffer.alloc(width * height);
    for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) wide[y * width + x] = (flat[y * line + (x * deep >> 3)] >> (8 - deep - (x * deep & 7))) & ((1 << deep) - 1);
    flat = wide;
  }
  const out = new Uint8ClampedArray(width * height * 4);
  for (let i = 0; i < width * height; i++) {
    const s = i * step, o = i * 4;
    if (type === 3) { const n = flat[s]; out[o] = palette[n * 3]; out[o + 1] = palette[n * 3 + 1]; out[o + 2] = palette[n * 3 + 2]; out[o + 3] = alpha && n < alpha.length ? alpha[n] : 255; }
    else if (type === 0 || type === 4) { out[o] = out[o + 1] = out[o + 2] = flat[s]; out[o + 3] = type === 4 ? flat[s + 1] : 255; }
    else { out[o] = flat[s]; out[o + 1] = flat[s + 1]; out[o + 2] = flat[s + 2]; out[o + 3] = type === 6 ? flat[s + 3] : 255; }
  }
  return {width, height, data: out};
}

class ImageData {
  constructor(a, b, c) {
    if (typeof a === 'number') { this.width = a; this.height = b; this.data = new Uint8ClampedArray(a * b * 4); }
    else { this.data = a; this.width = b; this.height = c ?? a.length / 4 / b; }
  }
}

function canvas() {
  const self = {width: 300, height: 150, store: null};
  const pixels = () => { if (!self.store || self.store.width !== self.width || self.store.height !== self.height) self.store = new ImageData(self.width, self.height); return self.store; };
  const over = (to, o, from, s) => {                    // source over, straight alpha
    const a = from[s + 3] / 255, b = to[o + 3] / 255, out = a + b * (1 - a);
    if (!from[s + 3]) return;
    for (let k = 0; k < 3; k++) to[o + k] = (from[s + k] * a + to[o + k] * b * (1 - a)) / out;
    to[o + 3] = out * 255;
  };
  const context = {
    fillStyle: '#000000',
    drawImage(image, ...n) {
      const src = image.store || image, to = pixels();
      let sx = 0, sy = 0, sw = src.width, sh = src.height, dx, dy, dw, dh;
      if (n.length === 2) [dx, dy] = n, dw = sw, dh = sh; else if (n.length === 4) [dx, dy, dw, dh] = n; else [sx, sy, sw, sh, dx, dy, dw, dh] = n;
      if (dw !== sw || dh !== sh) throw new Error('drawImage scaled');
      for (let y = 0; y < sh; y++) for (let x = 0; x < sw; x++) {
        const X = dx + x, Y = dy + y, u = sx + x, v = sy + y;
        if (X >= 0 && X < to.width && Y >= 0 && Y < to.height && u >= 0 && u < src.width && v >= 0 && v < src.height) over(to.data, (Y * to.width + X) * 4, src.data, (v * src.width + u) * 4);
      }
    },
    getImageData(x, y, w, h) {
      const from = pixels(), out = new ImageData(w, h);
      for (let v = 0; v < h; v++) for (let u = 0; u < w; u++) {
        const X = x + u, Y = y + v;
        if (X >= 0 && X < from.width && Y >= 0 && Y < from.height) out.data.set(from.data.subarray((Y * from.width + X) * 4, (Y * from.width + X) * 4 + 4), (v * w + u) * 4);
      }
      return out;
    },
    putImageData(image, x, y) {
      const to = pixels();
      for (let v = 0; v < image.height; v++) for (let u = 0; u < image.width; u++) {
        const X = x + u, Y = y + v;
        if (X >= 0 && X < to.width && Y >= 0 && Y < to.height) to.data.set(image.data.subarray((v * image.width + u) * 4, (v * image.width + u) * 4 + 4), (Y * to.width + X) * 4);
      }
    },
    fillRect(x, y, w, h) {
      const to = pixels(), c = [1, 3, 5].map(i => parseInt(this.fillStyle.slice(i, i + 2), 16));
      for (let v = y; v < y + h; v++) for (let u = x; u < x + w; u++) to.data.set([...c, 255], (v * to.width + u) * 4);
    },
  };
  self.getContext = () => context;
  self.toDataURL = () => ({pixels: pixels()});       // (an image of it is loaded from this, without the round through png)
  return self;
}

// The WebGL calls the viewer makes, kept: textures as pixels, each draw with the state it was made in
function recorder(hooks) {
  const textures = [], uniforms = {}, calls = [];
  let bound = null, vertices = null;
  const state = {depthTest: false, depthFunc: 'LESS', depthMask: true, colorMask: true, stencilTest: false, stencilFunc: 'ALWAYS', ref: 0, scissorTest: false, scissor: null, offset: false};
  const names = {};
  const set = (at, ...v) => { uniforms[at] = v.length === 1 ? v[0] : v; };
  const known = {
    createTexture: () => { const t = {id: textures.length}; textures.push(t); return t; },
    bindTexture: (_, t) => { bound = t; },
    deleteTexture: t => { if (t) t.gone = true; },
    texImage2D: (...a) => { const s = a[a.length - 1], p = s.store || s; bound.width = p.width; bound.height = p.height; bound.data = Uint8Array.from(p.data); },
    getUniformLocation: (_, n) => n,
    uniform1f: set, uniform2f: set, uniform3f: set, uniform4f: set, uniform1i: set,
    bufferData: (_, data) => { vertices = data; },
    drawArrays: (shape, first, count) => calls.push({foot: hooks.foot(), texture: bound.id, vertices: Array.from(vertices), count, uniforms: {...uniforms}, state: {...state}}),
    clear: () => calls.push({clear: state.scissorTest ? [...state.scissor] : null}),
    enable: c => { if (c === 'DEPTH_TEST') state.depthTest = true; if (c === 'STENCIL_TEST') state.stencilTest = true; if (c === 'SCISSOR_TEST') state.scissorTest = true; if (c === 'POLYGON_OFFSET_FILL') state.offset = true; },
    disable: c => { if (c === 'DEPTH_TEST') state.depthTest = false; if (c === 'STENCIL_TEST') state.stencilTest = false; if (c === 'SCISSOR_TEST') state.scissorTest = false; if (c === 'POLYGON_OFFSET_FILL') state.offset = false; },
    depthFunc: f => { state.depthFunc = f; }, depthMask: m => { state.depthMask = m; }, colorMask: r => { state.colorMask = r; },
    stencilFunc: (f, ref) => { state.stencilFunc = f; state.ref = ref; }, scissor: (...r) => { state.scissor = r; },
    getParameter: () => state.depthMask, getShaderParameter: () => true,
    createShader: () => ({}), createProgram: () => ({}), createBuffer: () => ({}), getAttribLocation: () => 0,
  };
  const gl = new Proxy(known, {get: (t, k) => k in t ? t[k] : typeof k === 'string' && /^[A-Z0-9_]+$/.test(k) ? k : () => {}});
  return {gl, textures, calls};
}

function viewer(folder) {
  const html = fs.readFileSync(path.join(folder, '3d.html'), 'utf8'), hooks = {}, record = recorder(hooks), stored = {}, elements = {};
  const element = id => elements[id] ||= (() => {
    const tag = html.match(new RegExp(`<\\w+[^>]*id="${id}"[^>]*>`))?.[0] || '';
    const e = {value: tag.match(/value="([^"]*)"/)?.[1] ?? '0', checked: / checked/.test(tag), textContent: '', width: 1600, height: 750, clientWidth: 1600,
      add() {}, setPointerCapture() {}, getContext: () => record.gl};
    return e;
  })();
  class Image {
    set src(url) {
      const p = typeof url === 'string' ? png(url.startsWith('data:') ? Buffer.from(url.slice(url.indexOf(',') + 1), 'base64') : fs.readFileSync(path.join(folder, url))) : url.pixels;
      this.width = p.width; this.height = p.height; this.data = p.data;
      setImmediate(() => this.onload());
    }
  }
  const window = {};
  hooks.foot = () => window.FOOT ?? null;
  const context = vm.createContext({window, console, ImageData, Image, addEventListener() {}, location: {hash: ''},
    Option: class {}, localStorage: {getItem: k => stored[k] ?? null, setItem: (k, v) => { stored[k] = String(v); }},
    document: {title: '', getElementById: element, createElement: canvas, querySelector: () => ({})}});
  context.globalThis = context;
  Object.defineProperty(context, 'AREAS', {get: () => window.AREAS, set: v => { window.AREAS = v; }, configurable: true});
  for (const [, attributes, inline] of html.matchAll(/<script([^>]*)>([\s\S]*?)<\/script>/g)) {
    const src = attributes.match(/src="([^"]+)"/)?.[1];
    if (src === 'stand.js' || (src && !fs.existsSync(path.join(folder, src)))) continue;     // (the stand-in figures: not the stage's)
    vm.runInContext(src ? fs.readFileSync(path.join(folder, src), 'utf8') : inline, context, {filename: src || '3d.html'});
  }
  return {window, record, elements, run: text => vm.runInContext(text, context)};
}

// (the page loads its first area by itself: waited for before asking for another)
async function ready(v) { while (v.run('document.title') !== 'ready') await new Promise(done => setImmediate(done)); }

const BEYOND = 420;                  // (columns recorded past where the board's screen normally goes)

function uniformBlock(u) {
  const out = new Float32Array(30 * 4), put = (at, v) => v !== undefined && out.set([].concat(v), at);
  put(0, u.mode); put(1, u.over); put(2, u.cut); put(4, u.origin); put(5, u.width); put(6, u.top); put(7, u.tall);
  put(8, u.wall); put(9, u.horizon); put(10, u.deep); put(11, u.ref); put(12, u.shear); put(13, u.shearFrom); put(14, u.shearTo); put(15, u.shearAt);
  put(16, u.shearTill); put(17, u.shearEase); put(19, u.tint); put(20, u.fence); put(24, u.posts); put(27, u.doors); put(28 * 4, u.shutL); put(29 * 4, u.shutR);
  ['doorAt', 'doorIs', 'doorFloor', 'doorBend', 'carpet'].forEach((name, k) => { for (let i = 0; i < 4; i++) put((7 + k * 4 + i) * 4, u[`${name}[${i}]`]); });
  return Buffer.from(out.buffer);
}

async function bake(v, index, folder) {
  await v.run(`load(${index})`);
  const name = v.run('area.name'), textures = new Map(), texture = id => { if (!textures.has(id)) textures.set(id, textures.size); return textures.get(id); };
  const pool = [], uniforms = [], commands = [], lists = [];
  const seen = (map, list, key, value) => { let n = map.get(key); if (n === undefined) { n = list.length; list.push(value()); map.set(key, n); } return n; };
  const vertexKeys = new Map(), uniformKeys = new Map(), commandKeys = new Map(), listKeys = new Map(), positions = [];
  let floats = 0;
  const [first, last] = v.run('CAMERA[area.name]'), painted = v.run('!!level.painted');
  const [from, to] = v.run('travel()').map(Math.round), ends = v.run('ENDS()');
  const lo = from - BEYOND, hi = to + BEYOND;      // (the scripted entrances take the screen past its travel)
  const draws = (at, open) => {
    v.window.AT = at;
    v.run(open ? 'for (const q of doorways) if (q.open) opened.add(q.key)' : 'opened.clear()');
    v.record.calls.length = 0;
    v.run('place()');
    return v.record.calls.filter(c => !('clear' in c));
  };
  for (let at = lo; at <= hi; at++) {
    const shut = draws(at, false), open = v.run('doorways.some(q => q.open)') ? draws(at, true) : shut;
    const list = shut.map((c, i) => {
      const vertices = Buffer.from(new Float32Array(c.vertices).buffer), block = uniformBlock(c.uniforms);
      const offset = seen(vertexKeys, pool, vertices.toString('latin1'), () => { const o = floats; floats += c.vertices.length; return {o, vertices}; });
      const s = c.state;
      const flags = (s.depthTest && s.depthFunc === 'LEQUAL' ? 1 : 0) | (s.depthTest && s.depthMask ? 2 : 0) | (s.colorMask ? 4 : 0) |
        (s.stencilFunc === 'EQUAL' ? 8 : 0) | (s.ref ? 16 : 0) | (s.offset ? 32 : 0) | (s.scissorTest ? 64 : 0);
      const command = Buffer.alloc(32);
      command.writeUInt32LE(texture(c.texture), 0); command.writeUInt32LE(texture(open[i].texture), 4);
      command.writeUInt32LE(pool[offset].o, 8); command.writeUInt32LE(c.vertices.length / 5, 12);
      command.writeUInt32LE(seen(uniformKeys, uniforms, block.toString('latin1'), () => block), 16);
      command.writeUInt32LE(flags, 20); command.writeFloatLE(c.foot ?? -1, 24);
      command.writeInt16LE(s.scissorTest ? s.scissor[0] : 0, 28); command.writeInt16LE(s.scissorTest ? s.scissor[0] + s.scissor[2] : 0, 30);
      return seen(commandKeys, commands, command.toString('latin1'), () => command);
    });
    positions.push(seen(listKeys, lists, list.join(), () => list));
  }
  v.window.AT = undefined;
  const words = a => Buffer.from(Uint32Array.from(a).buffer);
  const [wall, horizon, deep, back] = v.run('[geometry.wall, geometry.horizon, geometry.deep, geometry.back]');
  const meta = [wall, horizon, deep, back, v.run('lowered()'), v.run('lifted()'), v.run('H + (H - FRONT_LINE) * stretched()'),
    ...v.run('usualRoom()'), lo, hi, first, last, painted ? 1 : 0, ...ends, v.run('area.origin'), v.run('area.width')];
  const body = [Buffer.from(new Float32Array(meta).buffer), words([textures.size])];
  for (const [id] of textures) { const t = v.record.textures[id]; body.push(words([t.width, t.height]), Buffer.from(t.data.buffer, t.data.byteOffset, t.data.length)); }
  const add = list => { for (const b of list) body.push(b); };       // (too many for one call's arguments)
  body.push(words([floats])); add(pool.map(p => p.vertices)); body.push(words([uniforms.length])); add(uniforms);
  body.push(words([commands.length])); add(commands); body.push(words([lists.length])); add(lists.map(l => words([l.length, ...l])));
  body.push(words([positions.length]), words(positions));
  const doors = v.run('doorways.map(q => [q.x0, q.mid, q.x1, q.far, q.near])');
  body.push(words([doors.length]), Buffer.from(Float32Array.from(doors.flat()).buffer));
  const raw = Buffer.concat(body), head = words([0x4d324448, 2, raw.length]);
  const file = Buffer.concat([head, zlib.deflateSync(raw, {level: 6})]);
  fs.writeFileSync(path.join(folder, name + '.hd2m'), file);
  console.log(name, `cameras ${lo}-${hi}`, textures.size, 'textures', commands.length, 'commands', uniforms.length, 'uniform blocks', (file.length / 1e6).toFixed(1), 'MB');
}

async function main([from, to, ...only]) {
  const at = only.indexOf('--marks'), marks = at < 0 ? null : JSON.parse(fs.readFileSync(only.splice(at, 2)[1], 'utf8'));
  if (!from || !to) throw new Error('usage: node bake.js <stage-viewer folder> <out folder> [area ...]');
  fs.mkdirSync(to, {recursive: true});
  const v = viewer(from);
  await ready(v);
  for (const [name, m] of Object.entries(marks || {})) v.run(`localStorage.setItem('marks:${name}', ${JSON.stringify(JSON.stringify(m))})`);
  const names = v.run('AREAS.map(a => a.name)');
  for (let i = 0; i < names.length; i++) if (!only.length || only.includes(names[i])) await bake(v, i, to);
}

module.exports = {viewer, ready};
if (require.main === module) main(process.argv.slice(2)).catch(e => { console.error(e); process.exit(1); });
