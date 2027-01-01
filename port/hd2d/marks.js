// The marks of a stage: which pixels of its art stand upright, as numbered pieces, and the line each stands on. Shared
// by the editor and the 3D view. Kept in the browser, saved to and read from a file; until edited, taken from the
// exported cut-outs. Holds no game art itself.
"use strict";
const H = 224;
const imageOf = url => new Promise(done => { const i = new Image(); i.onload = () => done(i); i.src = url; });
function pixels(img) {
  const c = document.createElement('canvas'); c.width = img.width; c.height = img.height;
  const g = c.getContext('2d', {willReadFrequently: true}); g.drawImage(img, 0, 0);
  return g.getImageData(0, 0, c.width, c.height);
}
const packRuns = mask => { const out = []; for (let i = 0; i < mask.length;) { let j = i; while (j < mask.length && mask[j] === mask[i]) j++; out.push(mask[i], j - i); i = j; } return out; };
const unpackRuns = (runs, n) => { const m = new Uint16Array(n); for (let k = 0, i = 0; k < runs.length; k += 2) { m.fill(runs[k], i, i + runs[k + 1]); i += runs[k + 1]; } return m; };

async function marksFromCuts(area) {
  const W = area.width, mask = new Uint16Array(W * H), pieces = [];
  for (const cut of area.cuts) {
    const d = pixels(await imageOf(cut.png)).data, seen = new Uint8Array(W * H);
    for (let i = 0; i < seen.length; i++) {
      if (seen[i] || d[i * 4 + 3] < 128) continue;
      const found = [i], stack = [i]; seen[i] = 1;
      while (stack.length) {
        const k = stack.pop(), x = k % W, y = k / W | 0;
        for (let dy = -2; dy <= 2; dy++) for (let dx = -2; dx <= 2; dx++) {
          const a = x + dx, b = y + dy, m = b * W + a;
          if (a >= 0 && a < W && b >= 0 && b < H && !seen[m] && d[m * 4 + 3] >= 128) { seen[m] = 1; stack.push(m); found.push(m); }
        }
      }
      if (found.length <= 12) continue;
      const id = pieces.length + 1, wall = area.view[0];
      pieces.push({id, foot: Math.min(Math.max(cut.foot > H ? wall : cut.foot, wall), H), move: 0, size: 1});
      for (const k of found) mask[k] = id;
    }
  }
  return {pieces, mask};
}
// The surfaces that are editable, until edited. A plane is an outline of points on the art's pixel edges [column, line],
// which says what art is its, and a floor line (`feet`), which says where it stands: what lies between the outline's top
// and the floor line is the plane, filled from its own art where something else is painted over it. `back` is the line the
// back wall meets the floor on. The fence of level 1's start has two points: where it vanishes, and the column it is full
// size at.
function floorLine(points) {                    // the lowest of the outline's flatter lines, run out to its two ends
  const xs = points.map(p => p[0]), lo = Math.min(...xs), hi = Math.max(...xs);
  let best = null;
  points.forEach((a, i) => { const b = points[(i + 1) % points.length];
    if (a[0] !== b[0] && Math.abs(a[0] - b[0]) >= Math.abs(a[1] - b[1]) && (!best || a[1] + b[1] > best[0][1] + best[1][1])) best = [a, b]; });
  if (!best) best = [[lo, Math.max(...points.map(p => p[1]))], [hi, Math.max(...points.map(p => p[1]))]];
  const [[ax, ay], [bx, by]] = best, at = x => Math.max(0, Math.min(H, Math.round(ay + (by - ay) * (x - ax) / (bx - ax))));
  return [[lo, at(lo)], [hi, at(hi)]];
}
// the things standing in level 1's basement, outlined by hand: [standing line, columns and lines around one, wooden], nearest
// first; of a wooden thing's outline only the browns are taken (the floor and the mesh behind are green)
const BASEMENT = [
  [181, [[1668, 112], [1686, 112], [1705, 174], [1692, 183], [1688, 182], [1668, 115]]],   // the leaning plank
  [176, [[1759, 145], [1808, 145], [1808, 175], [1795, 176], [1759, 168]]],                 // crate
  [176, [[1803, 148], [1837, 148], [1837, 176], [1803, 176]]],                              // bucket and can
  [176, [[1856, 144], [1904, 144], [1904, 176], [1893, 176], [1856, 169]]],                 // crate
  [167, [[1700, 122], [1704, 120], [1731, 120], [1735, 123], [1735, 165], [1729, 169], [1707, 169], [1700, 165]]], // barrel
  [168, [[1740, 137], [1746, 135], [1761, 135], [1768, 145], [1768, 164], [1760, 169], [1747, 169], [1740, 160]]], // jar
  [168, [[1836, 137], [1842, 135], [1857, 135], [1864, 145], [1864, 164], [1856, 169], [1843, 169], [1836, 160]]], // jar
  [168, [[1895, 141], [1945, 141], [1945, 152], [1931, 155], [1931, 167], [1909, 167], [1909, 155], [1895, 152]]], // middle
  [155, [[1813, 130], [1823, 119], [1833, 108], [1857, 107], [1863, 119], [1872, 130], [1872, 153], [1813, 153]]], // stacked boxes
];
const inside = (poly, x, y) => poly.reduce((on, [ax, ay], i) => { const [bx, by] = poly[(i + 1) % poly.length];
  return (ay > y) !== (by > y) && x < ax + (bx - ax) * (y - ay) / (by - ay) ? !on : on; }, false);
const box = (x0, y0, x1, y1) => [[x0, y0], [x1, y0], [x1, y1], [x0, y1]];
// a new piece of what is inside an outline, not yet marked, drawn on in the art and passing `is`
function cutOut(area, marks, poly, foot, is = () => true) {
  const d = pixels(area.image).data, w = area.width, id = marks.pieces.reduce((a, p) => Math.max(a, p.id), 0) + 1;
  let n = 0;
  for (let y = 0; y < H; y++) for (let x = 0; x < w; x++) {
    const i = y * w + x;
    if (!marks.mask[i] && d[i * 4 + 3] >= 128 && inside(poly, x + area.origin + 0.5, y + 0.5) && is(d[i * 4], d[i * 4 + 1], d[i * 4 + 2])) { marks.mask[i] = id; n++; }
  }
  if (n) marks.pieces.push({id, foot, move: 0, size: 1});
}
const wood = (r, g) => r >= g;
function addBasement(area, marks) {
  for (const [foot, half] of BASEMENT) {
    const x = half[0][0], plank = x === 1668 && area.name === '0_2';                      // (grey in section 3's light)
    const whole = foot === 167 || x === 1895 || x === 1803 || plank;
    cutOut(area, marks, half, foot, whole ? undefined : wood);
    if (x !== 1895) cutOut(area, marks, half.map(([x, y]) => [3840 - x, y]).reverse(), foot, whole ? undefined : wood);   // (the room is mirrored)
  }
}
// section 3's street, nearest first: rubble and crates, then the two wrecks, then the poles and barrels behind them; what is
// behind all of it is sky, so whatever is drawn in an outline is the thing
function addStreet(area, marks) {
  const brown = (r, g, b) => r >= g && g > b && r - g < 50;
  for (const [x0, x1] of [[2432, 2478], [2512, 2545], [2697, 2737], [2768, 2800]]) cutOut(area, marks, box(x0, 127, x1, 176), 177, brown);
  cutOut(area, marks, box(2448, 156, 2800, 176), 179, brown);
  for (const [x0, x1] of [[2478, 2512], [2737, 2768]]) cutOut(area, marks, box(x0, 130, x1, 156), 176, brown);
  cutOut(area, marks, [[2543, 162], [2545, 137], [2562, 120], [2590, 115], [2609, 102], [2662, 96], [2686, 110], [2712, 126], [2692, 131], [2679, 147], [2600, 162]], 174,
         (r, g, b) => !brown(r, g, b));
  cutOut(area, marks, box(2408, 94, 2530, 150), 173, (r, g, b) => b > r);
  for (const x of [2442, 2698]) cutOut(area, marks, box(x, 62, x + 44, 130), 172, brown);
  cutOut(area, marks, box(2774, 100, 2800, 131), 173);
}
// Take the background off a rough mark: from its edge inwards, whatever has a colour found just outside it.
function trim(d, w, mask) {
  const colour = i => d[i * 4] << 16 | d[i * 4 + 1] << 8 | d[i * 4 + 2], around = new Map(), edge = [];
  for (let i = 0; i < mask.length; i++) {
    if (!mask[i]) continue;
    const x = i % w, y = i / w | 0;
    let border = false;
    for (let dy = -3; dy <= 3; dy++) for (let dx = -3; dx <= 3; dx++) {
      const a = x + dx, b = y + dy, k = b * w + a;
      if (a < 0 || a >= w || b < 0 || b >= H || mask[k]) continue;
      around.set(k, colour(k));
      if (Math.abs(dx) + Math.abs(dy) === 1) border = true;
    }
    if (border) edge.push(i);
  }
  const tally = list => { const n = new Map(); for (const c of list) n.set(c, (n.get(c) || 0) + 1); return n; };
  const within = [];
  mask.forEach((on, i) => { if (on) within.push(colour(i)); });
  const out = tally(around.values()), in_ = tally(within);
  const ground = i => { const c = colour(i); return (out.get(c) || 0) / around.size > (in_.get(c) || 0) / within.length; };
  const stack = edge.filter(ground);
  for (const i of stack) mask[i] = 0;
  while (stack.length) {
    const i = stack.pop(), x = i % w;
    for (const k of [x > 0 ? i - 1 : -1, x < w - 1 ? i + 1 : -1, i - w, i + w])
      if (k >= 0 && k < mask.length && mask[k] && ground(k)) { mask[k] = 0; stack.push(k); }
  }
}
const BUILD = 'build 140';                       // (shown by both pages: which code a tab is running)
// section 3's two spiked fences at the head of the basement stairs, each only its own yellow rails and bars: the front one
// (thick rail, big post) near, the one behind it (thin rail, tall spikes) farther back
// (the four tall bars belong to the front fence: they pass in front of the rear fence's rail and end at the front one's)
const TALL = [2355, 2364, 2371, 2380].map(x => [x, 112, x + 4, 160]);
function moveTall(area, marks) {
  const at = (x, y) => y * area.width + x - area.origin, front = marks.mask[at(2320, 140)], rear = marks.mask[at(2345, 131)];
  if (!front || !rear || front === rear) return;
  for (const [x0, y0, x1, y1] of TALL) for (let y = y0; y < y1; y++) for (let x = x0; x < x1; x++)
    if (marks.mask[at(x, y)] === rear) marks.mask[at(x, y)] = front;
  for (let y = 112; y < 125; y++) for (let x = 2340; x < 2355; x++) if (marks.mask[at(x, y)] === rear) marks.mask[at(x, y)] = 0;   // (window sill)
}
// The bars between the two posts and the far post are the rear fence's too, standing where that post does. The plane
// outlined there before stays in the marks, switched off: drawn, it would stand in front of them.
function moveGate(area, marks) {
  const at = (x, y) => y * area.width + x - area.origin, rear = marks.mask[at(2345, 131)];
  if (!rear) return;
  const d = pixels(area.image).data;
  for (let y = 50; y < 193; y++) for (let x = 2400; x < 2429; x++) {
    const i = at(x, y);
    if (!marks.mask[i] && d[i * 4 + 3] >= 128 && d[i * 4 + 1] - d[i * 4 + 2] > 20) marks.mask[i] = rear;
  }
  marks.pieces.find(p => p.id === rear).foot = 187;
  for (const p of marks.planes) if (p.points && p.points.every(([x]) => x >= 2396 && x <= 2430)) p.off = true;
}
function addFences(area, marks, mirror = false) {
  const turn = ([x0, y0, x1, y1]) => mirror ? [MIRROR - x1, y0, MIRROR - x0, y1] : [x0, y0, x1, y1];
  const d = pixels(area.image).data, w = area.width;
  const yellow = i => d[i * 4 + 3] >= 128 && d[i * 4 + 1] - d[i * 4 + 2] > 20;
  // the old cuts' stray spike tips are the rear fence's
  const stray = new Set(marks.pieces.map(p => p.id).filter(id => {
    let n = 0, inside = true;
    marks.mask.forEach((v, i) => { if (v !== id) return; const x = i % w + area.origin, y = i / w | 0; n++; inside = inside && x >= 2340 && x < 2389 && y >= 112 && y < 127; });
    return n && inside;
  }));
  marks.mask.forEach((v, i) => { if (stray.has(v)) marks.mask[i] = 0; });
  marks.pieces = marks.pieces.filter(p => !stray.has(p.id));
  for (const [foot, boxes] of [[203, [[2304, 128, 2340, 145], [2340, 137, 2389, 144], [2304, 144, 2353, 193], [2353, 185, 2389, 193], [2389, 50, 2400, 204], ...TALL]],
                               [181, [[2355, 112, 2389, 137], [2340, 125, 2355, 137], [2340, 144, 2389, 185]]]]) {
    const id = marks.pieces.reduce((a, p) => Math.max(a, p.id), 0) + 1;
    for (const [x0, y0, x1, y1] of boxes.map(turn)) for (let y = y0; y < y1; y++) for (let x = x0; x < x1; x++) {
      const i = y * w + x - area.origin;
      if (!marks.mask[i] && yellow(i)) marks.mask[i] = id;
    }
    marks.pieces.push({id, foot, move: 0, size: 1, kind: 'wall'});
  }
}
// Section 1 ends at the same stairwell, painted the other way round (column x there is 3695 - x of section 3's): the same
// rails standing on the same lines, the floor between them flat, and the one side wall above them. The two solid planes
// first outlined there stay in the marks, switched off.
const MIRROR = 3696;
function addStairs(area, marks) {
  for (const p of marks.planes) if (p.points.every(([x]) => x >= 1242)) p.off = true;
  addFences(area, marks, true);
  const d = pixels(area.image).data, w = area.width, at = (x, y) => y * w + x - area.origin, rear = marks.mask[at(MIRROR - 1 - 2345, 131)];
  const yellow = (r, g, b) => g - b > 20;
  for (let y = 50; y < 193; y++) for (let x = MIRROR - 2429; x < MIRROR - 2400; x++) {      // (the far post and its bars)
    const i = at(x, y);
    if (!marks.mask[i] && d[i * 4 + 3] >= 128 && yellow(d[i * 4], d[i * 4 + 1], d[i * 4 + 2])) marks.mask[i] = rear;
  }
  marks.pieces.find(p => p.id === rear).foot = 187;
  cutOut(area, marks, box(MIRROR - 2389, 78, MIRROR - 2355, 112), 172, yellow);             // (the barbs on the big post)
  marks.planes.push({points: [[1344, 0], [1392, 0], [1393, 128], [1344, 127]], feet: [[1344, 172], [1392, 201]]});
}
// Level 1's subway entrance, at the end of section 3, has a back and a front, as the gates do, and the walk down is
// between them: the back wall and the middle block stand just off the building, the front wall and its post stay near.
function moveSubway(area, marks) {
  const at = (x, y) => y * area.width + x - area.origin, near = marks.mask[at(3128, 180)];
  if (!near) return;
  const id = marks.pieces.reduce((a, p) => Math.max(a, p.id), 0) + 1;
  let moved = 0;
  for (let y = 0; y < 160; y++) for (let x = 3152; x < area.origin + area.width; x++)
    if (marks.mask[at(x, y)] === near) { marks.mask[at(x, y)] = id; moved++; }
  if (moved) marks.pieces.push({id, foot: 176, move: 0, size: 1, kind: 'wall'});
}
// Each section's top edge of floor: the farthest line where its art has the floor meet what stands on it, read off the
// art's pixels (above it everything is upright). Sections not listed have no edge that could be read.
const TOP = {'0_0': 172, '0_1': 145, '0_2': 145, '1_0': 163, '1_1': 162, '1_2': 162, '1_3': 160, '2_0': 160, '2_1': 144, '3_0': 128, '4_0': 176, '7_0': 136};
// the column each section's own play starts at (the art before it is the last section's)
const STARTS_AT = {'0_0': 96, '1_1': 1280, '1_2': 3840, '1_3': 4608, '2_1': 3840, '2_2': 1792, '3_1': 3328, '5_1': 5136, '5_2': 9984};
// Where that edge changes height along a section: [first column, end column, line], measured the same way.
const STRETCHES = {
  '1_0': [[0,90,163],[90,1280,169],[1280,5568,163]],
  '1_1': [[1280,3712,162],[3712,5568,169]],
  '1_2': [[3840,4608,162],[4608,5568,160]],
  '3_0': [[0,857,128],[857,2783,168],[2783,2816,128],[2816,3904,168]]};
// the height of a line of points at a column (two points on one column make a step)
function lineAt(points, x) {
  const f = [...points].sort((a, b) => a[0] - b[0]);
  if (x <= f[0][0]) return f[0][1];
  for (let i = 1; i < f.length; i++) if (x <= f[i][0]) return f[i - 1][1] + (f[i][1] - f[i - 1][1]) * (x - f[i - 1][0]) / (f[i][0] - f[i - 1][0] || 1);
  return f[f.length - 1][1];
}
// The wall's line across a whole section, as it starts: the measured stretches where there are some and the line is still
// the measured one; else level, stepping back for a room set in it.
function wallLine(area, marks) {
  const left = STARTS_AT[area.name] ?? area.left, right = area.right, level = (a, b, y) => [[a, y], [b, y]];
  if (marks.span) {
    const [s0, s1] = marks.span, street = Math.round(area.view[0]);
    return [...(s0 > left ? level(left, s0, street) : []), ...level(s0, s1, marks.back), ...(right > s1 ? level(s1, right, street) : [])];
  }
  const stretches = STRETCHES[area.name];
  if (stretches && marks.back === TOP[area.name]) return stretches.flatMap(([a, b, y]) => level(Math.max(a, left), Math.min(b, right), y));
  return level(left, right, marks.back);
}
// Level 3's street into the distance is painted as a mirror image about column 3663.5. A wall marked on its left side is
// copied to its right: corners and floor line flipped, and cut off at column 3840, where the section's art of it ends.
function mirrorStreet(marks) {
  const flip = 7328, end = 3840;
  const left = marks.planes.find(p => { const xs = p.points.map(c => c[0]); return Math.min(...xs) > 3440 && Math.min(...xs) < 3500 && Math.max(...xs) < 3664; });
  if (!left) return false;
  // where a side runs past the end, the corner goes to where the side crosses it
  const cut = (points, closed) => points.flatMap(([x, y], i) => {
    const out = x > end ? [] : [[x, y]], next = points[i + 1] || (closed ? points[0] : null);
    if (next && (x > end) !== (next[0] > end)) out.push([end, Math.round(y + (next[1] - y) * (end - x) / (next[0] - x))]);
    return out;
  });
  const turn = points => points.map(([x, y]) => [flip - x, y]);
  marks.planes.push({points: cut(turn(left.points), true), feet: cut(turn(left.feet).reverse(), false)});
  return true;
}
// Level 3's street into the distance: its crowd cut out as standing pieces (all but the street's and the haze's four flat
// colours, between the two walls), and the wall's line following those walls back, so nothing shows through beside them.
function openStreet(area, marks) {
  const walls = marks.planes.filter(p => p.points.every(c => c[0] >= 3440 && c[0] <= 3840)).map(p => [...p.feet].sort((a, b) => a[0] - b[0]));
  if (walls.length < 2) return false;
  walls.sort((a, b) => a[0][0] - b[0][0]);
  const [left, right] = [walls[0], walls[walls.length - 1]], near0 = left[0], far0 = left[left.length - 1], far1 = right[0], near1 = right[right.length - 1];
  const old = marks.line;
  marks.line = [...old.filter(p => p[0] < near0[0]), [near0[0], Math.round(lineAt(old, near0[0]))], [...far0], [...far1], [near1[0], Math.round(lineAt(old, near1[0]))], ...old.filter(p => p[0] > near1[0])];
  const d = pixels(area.image).data, w = area.width, X0 = 3536, X1 = 3792, Y0 = 101, Y1 = 176, n = X1 - X0, rows = Y1 - Y0;
  const flat = new Set([0x441122, 0x551133, 0x662244, 0x442233]);
  const back = new Uint8Array(n * rows), seen = new Uint8Array(n * rows), todo = [];
  for (let y = 0; y < rows; y++) for (let x = 0; x < n; x++) {
    const at = ((y + Y0) * w + x + X0 - area.origin) * 4;
    back[y * n + x] = d[at + 3] < 128 || flat.has(d[at] << 16 | d[at + 1] << 8 | d[at + 2]) ? 1 : 0;
    if (back[y * n + x] && (!x || !y || x === n - 1 || y === rows - 1)) seen[y * n + x] = 1, todo.push(y * n + x);
  }
  // (the same colours closed in by a figure are part of it)
  while (todo.length) {
    const k = todo.pop(), x = k % n;
    for (const q of [x ? k - 1 : -1, x < n - 1 ? k + 1 : -1, k - n, k + n]) if (q >= 0 && q < n * rows && back[q] && !seen[q]) seen[q] = 1, todo.push(q);
  }
  // one piece for each stretch of the crowd that stands about as far off, on its own lowest line
  for (const [a, b] of [[3536, 3629], [3629, 3668], [3668, 3760], [3760, 3792]]) {
    const id = Math.max(0, ...marks.pieces.map(p => p.id)) + 1;
    let foot = 0;
    for (let x = a; x < b; x++) for (let y = Y0; y < Y1; y++) {
      const at = y * w + x - area.origin;
      if (seen[(y - Y0) * n + x - X0] || marks.mask[at]) continue;
      marks.mask[at] = id; foot = Math.max(foot, y + 1);
    }
    if (foot) marks.pieces.push({id, foot, move: 0, size: 1, kind: 'face'});
  }
  return true;
}
// a section's cuts as they come: only pixels not marked yet are taken, so what is there stays
function startingCuts(area, marks) {
  if (area.name === '0_0') cutOut(area, marks, box(1246, 127, 1266, 170), 173, wood);
  if (area.name === '0_1') addBasement(area, marks);
  if (area.name === '0_2') { addBasement(area, marks); addStreet(area, marks); addFences(area, marks); }
}
// The stairwell beside each gate of level 1's first alley, where no one walks: it lies flat as the pavement does, and only
// its railings and posts stand (their yellow): the side one (its end post, its bars), the far one (the pipe on the wall
// above it stays), the corner post. No wall goes up round it.
const STAIRWELLS = {
  '0_0': {from: 1242, to: 1392, posts: [[188, box(1266, 56, 1277, 190)], [195, box(1277, 56, 1296, 198)],
    [190, [[1306, 56], [1340, 56], [1340, 125], [1392, 125], [1392, 196], [1306, 196]]], [202, box(1296, 56, 1306, 202)]]},
  '0_2': {from: 2304, to: 2430, posts: [[188, box(2419, 56, 2430, 190)], [195, box(2399, 56, 2419, 198)],
    [190, [[2389, 56], [2352, 56], [2352, 125], [2304, 125], [2304, 196], [2389, 196]]], [202, box(2389, 56, 2399, 202)]]},
};
const yellow = (r, g, b) => r > b + 30 && g > b + 20;
function openStairwell(area, marks) {
  const {from, to, posts} = STAIRWELLS[area.name], w = area.width;
  for (const p of marks.planes) if (p.points.every(c => c[0] >= from && c[0] <= to)) p.off = true;
  // the wall pieces that stood there go back into the street
  const walls = new Set(marks.pieces.filter(p => p.kind === 'wall').map(p => p.id));
  marks.mask.forEach((id, at) => { const x = at % w + area.origin; if (walls.has(id) && (x < from || x >= to)) walls.delete(id); });
  marks.mask.forEach((id, at) => { if (walls.has(id)) marks.mask[at] = 0; });
  marks.pieces = marks.pieces.filter(p => !walls.has(p.id));
  for (const [foot, poly] of posts) cutOut(area, marks, poly, foot, yellow);
  marks.stairwells = true;
}
function surfaces(area, marks) {
  if (!marks.planes) marks.planes = area.sides.filter(s => Math.abs(s[2]) < 1000).map(([inner, outer, foot, run]) => {
    const l0 = Math.abs(foot), l1 = Math.min(H, l0 + Math.abs(run));
    const [a, la, b, lb] = inner < outer ? [inner, l0, outer, l1] : [outer, l1, inner, l0];
    return [[a, 0], [b, 0], [b, lb], [a, la]];
  });
  marks.planes = marks.planes.map(p => Array.isArray(p) ? {points: p, feet: floorLine(p)} : p);
  if (marks.back == null) marks.back = Math.min(Math.round(area.view[0]), ...marks.planes.flatMap(p => p.feet.map(f => f[1])));
  if (!marks.fence && area.name === '0_0') marks.fence = {end: [96 - (+localStorage.getItem('fence') || 30), 154], near: 232};
  if (marks.added !== 2 && area.name === '0_1') { startingCuts(area, marks); marks.added = 2; }
  if (!marks.more && area.name === '0_2') {
    // the basement again, seen from outside: section 2's walls as they were drawn there, its back wall as far back
    const room = JSON.parse(localStorage.getItem('marks:0_1') || 'null');
    if (room && room.planes && room.planes.length === 2) {
      marks.planes.splice(0, 2, ...room.planes.map(p => Array.isArray(p) ? {points: p, feet: floorLine(p)} : JSON.parse(JSON.stringify(p))));
      marks.back = room.back || Math.min(...marks.planes.slice(0, 2).flatMap(p => p.feet.map(f => f[1])));
      marks.span = [1616, 2224];
    }
    startingCuts(area, marks); marks.more = true;
  }
  if (!marks.fences && area.name === '0_2') { addFences(area, marks); marks.fences = true; }
  if (marks.fences !== 3 && area.name === '0_2') { moveTall(area, marks); moveGate(area, marks); marks.fences = 3; }
  if (!marks.more && area.name === '0_0') { startingCuts(area, marks); marks.more = true; }
  if (area.name === '0_2') moveSubway(area, marks);
  if (!marks.stairs && area.name === '0_0') { addStairs(area, marks); marks.stairs = true; }
  if (!marks.measured && TOP[area.name]) { marks.back = TOP[area.name]; marks.measured = true; }
  // (the ring's line was first set without its floor in the art)
  if (!marks.ring && area.name === '2_1') { if (marks.line && marks.line.every(p => p[1] === 160)) { marks.line = null; marks.back = TOP['2_1']; } marks.ring = true; }
  // the ring's left fence and back fence had each other's floor lines (swap asked for)
  if (area.name === '2_1') {
    const span = c => { const xs = c.map(v => v[0]); return `${Math.min(...xs)}-${Math.max(...xs)}`; };
    const left = marks.planes.find(p => span(p.points) === '3840-3888' && span(p.feet) === '3888-4176');
    const back = marks.planes.find(p => span(p.points) === '3888-4176' && span(p.feet) === '3840-3888');
    if (left && back) [left.feet, back.feet] = [back.feet, left.feet];
    // and the wall's line made level: the side fences stand on their own floor lines now, and its dips bent the roof
    if (marks.line && marks.line.filter(c => c[1] === 168 && (c[0] === 3840 || c[0] === 4224)).length === 2) marks.line = [[3840, 144], [4240, 144]];
  }
  if (!marks.mirrored && area.name === '2_0') marks.mirrored = mirrorStreet(marks);
  if (!marks.shared && area.name === '2_2') {
    // level 3's section 3 walks back over section 1's art (the same from column 1792 on): section 1's wall line is its line
    const first = JSON.parse(localStorage.getItem('marks:2_0') || 'null');
    if (first && first.line) {
      const a = STARTS_AT['2_2'], b = area.right;
      marks.line = [[a, lineAt(first.line, a)], ...first.line.filter(c => c[0] > a && c[0] < b), [b, lineAt(first.line, b)]].map(c => [c[0], Math.round(c[1])]);
      marks.shared = true;
    }
  }
  if (!marks.walls && area.name === '2_2') {
    // and its two walls of the street into the distance
    const first = JSON.parse(localStorage.getItem('marks:2_0') || 'null');
    const street = first && (first.planes || []).filter(p => p.points && p.points.every(c => c[0] >= 3440 && c[0] <= 3840));
    if (street && street.length) { marks.planes.push(...JSON.parse(JSON.stringify(street))); marks.walls = true; }
  }
  if (!marks.line) marks.line = wallLine(area, marks);
  // level 6's last room: a pillar's 16-column edges were cut apart from it, nearer. One pillar, one depth
  if (area.name === '5_2') for (const p of marks.pieces) if (p.foot === 224) {
    const at = marks.mask.findIndex((id, i) => id === p.id && i % area.width + area.origin >= 12200);
    if (at >= 0) p.foot = 172;
  }
  // level 4's orange corridor: its side wall starts far back (row 126) and ends on the wall's line, and the floor goes with it
  if (area.name === '3_0' && !marks.line.some(([x]) => x === 1971)) {
    for (const p of marks.planes) for (const c of [...p.points, ...p.feet]) if (c[0] === 2048 && c[1] === 164) c[1] = 168;
    marks.line = [...marks.line.filter(c => c[0] < 1971), [1971, 168], [1971, 126], [2048, 168], ...marks.line.filter(c => c[0] > 2048)];
  }
  // level 2's ring, seen from the sections before it: its left side ropes and the tunnel's end pillar stand, as in its own
  if (!marks.ropes && ['1_0', '1_1', '1_2'].includes(area.name)) {
    marks.ropes = true;
    cutOut(area, marks, box(4576, 0, 4608, H), Math.round(area.view[0]));
    cutOut(area, marks, box(4560, 80, 4724, H), Math.round(area.view[0]), (r, g, b) => g - r > 12 && g > b);
  }
  // level 5's floor starts where the game lets a fighter stand, row 176, under the feet of the benches, the fence, the
  // motorcycles and the stalls: one line, as any step smears the post on it
  if (area.name === '4_0') { marks.line = marks.line.map(([x, y]) => [x, [129, 168, 171].includes(y) ? 176 : y]); marks.back = 176; }
  // its front fence is painted from the art's first column, and cut from column 0 only: the rest is the same fence, every
  // 128 columns, taken into the cut (left in the floor it lay there as a broken line)
  if (area.name === '4_0') for (let y = 184; y < H; y++) for (let x = 0; x < -area.origin; x++) {
    const at = y * area.width + x, like = marks.mask[at + 128 * Math.ceil((-area.origin - x) / 128)];
    if (like && !marks.mask[at]) marks.mask[at] = like;
  }

  // doorways. Level 3 section 3's was measured off its art; its slanted plane gives way to it. Behind it the street goes on
  // with section 1's art: section 3's view (columns 2256 to 2432) is that art's columns 3488 to 3664 the other way round
  if (!marks.doors) {
    marks.doors = [];
    if (area.name === '2_2') {
      marks.doors.push({x0: 2128, far: 176, mid: 2224, near: 224, x1: 2256, turn: 2176, reach: 64, floor: [2000, 128, 2256, 176], behind: {area: '2_0', column: 3664}});
      for (const p of marks.planes) if (p.points.every(c => c[0] >= 2128 && c[0] <= 2256)) p.off = true;
    }
  }
  // Level 3's other two doors are the same drawing with no end piece, their foot from line 160
  if (!marks.doorsAll && (area.name === '2_0' || area.name === '2_2')) {
    marks.doorsAll = true;
    for (const x0 of [896, 1632]) if (!marks.doors.some(d => d.x0 === x0)) marks.doors.push({x0, far: 160, mid: x0 + 128, near: 224, x1: x0 + 128, turn: x0 + 48, reach: 64});
    if (area.name === '2_0' && !marks.doors.some(d => d.x0 === 2128)) marks.doors.push({x0: 2128, far: 176, mid: 2224, near: 224, x1: 2256, turn: 2176, reach: 64, floor: [2000, 128, 2256, 176]});
    for (const q of marks.doors) for (const p of marks.planes) if (p.points.every(c => c[0] >= q.x0 && c[0] <= q.x1)) p.off = true;
  }
  // Level 6's hallway doors are one drawing: the user's outline and floor line for the near one (columns 5136 to 5220),
  // the other way round at the hall's far end, and again at the next hall's near end (the same arch in grey)
  if (!marks.sixDoors && (area.name === '5_1' || area.name === '5_2')) {
    marks.sixDoors = true;
    const outline = [[0, 0], [84, 0], [84, 189], [79, 192], [65, 192], [31, 224], [0, 224]], foot = [[0, 224], [32, 223], [65, 192], [81, 192], [85, 187]];
    const near = w => [[0, 223], [31, 224], [65, 192], [80, 192], [105, w]].map(([x, y]) => [9984 + x, y]);
    const far = w => [[0, 223], [31, 224], [65, 192], [80, 192], [105, w]].map(([x, y]) => [9840 - x, y]).reverse();
    const put = (x0, points, feet) => { const p = marks.planes.find(q => Math.min(...q.points.map(c => c[0])) === x0); if (p) { p.points = points; p.feet = feet; } };
    put(9984, outline.map(([x, y]) => [9984 + x, y]), foot.map(([x, y]) => [9984 + x, y]));
    const wall = marks.line[marks.line.length - 1][1];
    if (area.name === '5_1') {
      put(9756, outline.map(([x, y]) => [9840 - x, y]), foot.map(([x, y]) => [9840 - x, y]).reverse());
      marks.line = [...marks.line.filter(([x]) => x < 9735), ...far(168), ...near(168), [13312, wall]];
    } else marks.line = [...near(wall), [13312, wall]];
  }
  // Level 4's lift: the art is all the street behind; the floor is the lift's own, from its back railing forward
  if (area.name === '3_1') marks.line = marks.line.map(([x]) => [x, 179]);
  // Level 6's way in off the street is a doorway the other way round (flip): the column is its end post
  if (area.name === '5_0') {
    marks.doors = marks.doors.filter(d => !d.flip);
    marks.doors.push({x0: 1278, far: 168, mid: 1328, near: 224, x1: 1408, turn: 1328, reach: 64, flip: true, carpet: [1280, 189, 1362], floor: [878, 256, 1408, 64]});
    for (const p of marks.planes) if (p.points.every(c => c[0] >= 1278 && c[0] <= 1408)) p.off = true;
  }
  marks.back = Math.min(...marks.line.map(p => p[1]));
  // level 3's street walls: their near ends on the wall's line, or the wall behind shows a hole beside each
  if (!marks.met && (area.name === '2_0' || area.name === '2_2')) for (const p of marks.planes) for (const end of [p.feet[0], p.feet[p.feet.length - 1]]) {
    if (end[0] >= 3455 && end[0] <= 3466 || end[0] === 3840) { end[1] = Math.round(lineAt(marks.line, end[0])); marks.met = true; }
  }
  if (!marks.crowd && (area.name === '2_0' || area.name === '2_2')) marks.crowd = openStreet(area, marks);
  // level 3's street corner goes back to flat background, as painted: no walls into the distance, no floor set back, and
  // the crowd not cut out (the walls are only switched off; openStreet's line and pieces are taken back)
  if (!marks.flatStreet && (area.name === '2_0' || area.name === '2_2')) {
    for (const p of marks.planes) if (p.points.every(c => c[0] >= 3440 && c[0] <= 3840)) p.off = true;
    marks.line = [...marks.line.filter(c => c[0] < 3440), [3440, 176], [3840, 176], ...marks.line.filter(c => c[0] > 3840)];
    const w = area.width, inside = new Set(), outside = new Set();
    marks.mask.forEach((id, at) => { if (!id) return; const x = at % w + area.origin, y = Math.floor(at / w);
      (x >= 3536 && x < 3792 && y >= 101 && y < 176 ? inside : outside).add(id); });
    const crowd = new Set([...inside].filter(id => !outside.has(id)));
    marks.mask.forEach((id, at) => { if (crowd.has(id)) marks.mask[at] = 0; });
    marks.pieces = marks.pieces.filter(p => !crowd.has(p.id));
    marks.flatStreet = true;
  }
  marks.back = Math.min(...marks.line.map(p => p[1]));
  if (!marks.stairwells && STAIRWELLS[area.name]) openStairwell(area, marks);
  return marks;
}
// A section's art. Section 3 of level 1 sees the basement from outside it, the game putting the room's far end on the far
// layer: here it is section 2's back wall, which stands on the same columns, put in where section 3's art has nothing.
// Level 3's ring (section 2) likewise has its floor, crowd and roof on the far layer, one screen wide at column 3840.
// The basement's back fence has a few see-through dashes in its art: filled with the commonest colour round them.
function fillGaps(g, area) {
  const box = g.getImageData(1726 - area.origin, 60, 388, 80), d = box.data, count = new Map();
  for (let i = 0; i < d.length; i += 4) if (d[i + 3] > 127) { const c = d[i] << 16 | d[i + 1] << 8 | d[i + 2]; count.set(c, (count.get(c) || 0) + 1); }
  const c = [...count].sort((a, b) => b[1] - a[1])[0][0];
  for (let i = 0; i < d.length; i += 4) if (d[i + 3] < 128) d.set([c >> 16, c >> 8 & 255, c & 255, 255], i);
  g.putImageData(box, 1726 - area.origin, 60);
}
async function artOf(area) {
  if (area.image) return area.image;
  const own = await imageOf(area.raw);
  if (area.name !== '0_1' && area.name !== '0_2' && area.name !== '2_1') return area.image = own;
  const c = document.createElement('canvas'); c.width = own.width; c.height = H;
  const g = c.getContext('2d');
  if (area.name === '2_1') g.drawImage(await imageOf(area.sky), 3840 - area.origin, 0);
  else if (area.name === '0_2') { const room = AREAS.find(a => a.name === '0_1'); g.drawImage(await imageOf(room.raw), 1696 - room.origin, 0, 448, 176, 1696 - area.origin, 0, 448, 176); }
  g.drawImage(own, 0, 0);
  if (area.name !== '2_1') fillGaps(g, area);
  return area.image = c;
}
async function loadMarks(area) {
  await artOf(area);
  const kept = localStorage.getItem('marks:' + area.name);
  if (kept) { const m = JSON.parse(kept); if (m.width === area.width) return surfaces(area, {pieces: m.pieces, mask: unpackRuns(m.runs, area.width * H), planes: m.planes, fence: m.fence, back: m.back, added: m.added, span: m.span, more: m.more, fences: m.fences, measured: m.measured, line: m.line, mirrored: m.mirrored, ring: m.ring, shared: m.shared, walls: m.walls, met: m.met, crowd: m.crowd, doors: m.doors, doorsAll: m.doorsAll, sixDoors: m.sixDoors, flatStreet: m.flatStreet, ropes: m.ropes, stairs: m.stairs, stairwells: m.stairwells}); }
  return surfaces(area, await marksFromCuts(area));
}
const packed = (area, marks) => ({width: area.width, origin: area.origin, pieces: marks.pieces, planes: marks.planes, fence: marks.fence, back: marks.back, added: marks.added, span: marks.span, more: marks.more, fences: marks.fences, measured: marks.measured, line: marks.line, mirrored: marks.mirrored, ring: marks.ring, shared: marks.shared, walls: marks.walls, met: marks.met, crowd: marks.crowd, doors: marks.doors, doorsAll: marks.doorsAll, sixDoors: marks.sixDoors, flatStreet: marks.flatStreet, ropes: marks.ropes, stairs: marks.stairs, stairwells: marks.stairwells, runs: packRuns(marks.mask)});
const saveMarks = (area, marks) => localStorage.setItem('marks:' + area.name, JSON.stringify(packed(area, marks)));

// Level 1's opening fence as the 3D view has it (its shader's sums, on the art's pixels), for the editor to show: the
// painted fence let down to the sidewalk, the stretch repeated past it, and the junk going away with them.
function fenceArt(area, marks) {
  const w = area.width, src = pixels(area.image), out = new ImageData(new Uint8ClampedArray(src.data), w, H);
  const {end: [vx, ground], near} = marks.fence, vy = 110, from = 96, u = x => 1 / (x - vx);
  const mod = (a, n) => a - n * Math.floor(a / n);
  const read = (x, y) => { const c = Math.floor(x) - area.origin, l = Math.floor(y);
    if (c < 0 || c >= w || l < 0 || l >= H) return null;
    const i = (l * w + c) * 4; return src.data[i + 3] < 128 ? null : src.data.subarray(i, i + 4); };
  for (let X = 0; X < w && X + area.origin < near; X++) {
    const x = X + area.origin + 0.5, down = (ground - vy) * Math.min(1, Math.max(0, (near - x) / (near - vx)));
    for (let y = 0.5; y < marks.back; y++) {
      const at = ((y | 0) * w + X) * 4;
      if (marks.mask[at / 4]) continue;
      if (y >= 154) { if (x < from) out.data.set(read(from + mod(x - from, 80), y) || [0, 0, 0, 0], at); continue; }
      const yu = y - down;
      let t = null;
      if (x >= from && yu >= -24 && yu < 112) {
        t = yu < 0 ? read(x - 0.5 * yu, 0) : read(x, yu);
        if (yu < 0 && t && t[0] - t[1] < 38) t = null;
      }
      const reach = x - vx;
      if (reach >= 1) {
        const size = reach / (near - vx), jy = vy + (yu - vy) / size;              // the junk
        if (jy >= 110 && jy < 154) {
          const jx = from + mod(near - from - (near - vx) * (1 / size - 1), 80), c = read(jx, jy);
          if (c) t = jx >= 167 && jy >= 112 && jy < 137 && c[0] - c[1] > 20 ? [16, 16, 16, 255] : c;
        }
        if (x < from) {                                                              // the repeated stretch of fence
          const fx = vx + 1 / (u(146.4) + mod(1 / reach - u(97.4), u(129.9) - u(146.4))), fy = vy + (yu - vy) * (fx - vx) / reach;
          const c = fy >= 0 && fy < 112 && read(fx, fy);
          if (c && !(fy >= 92 && Math.max(c[0], c[1], c[2]) > 38 && !(c[0] - c[1] > 38 && (Math.abs(fx - 129.9) < 4 || Math.abs(fx - 146.4) < 6)))) t = c;
        }
      }
      out.data.set(t || [0, 0, 0, 0], at);
    }
  }
  const canvas = document.createElement('canvas'); canvas.width = w; canvas.height = H;
  canvas.getContext('2d').putImageData(out, 0, 0);
  return canvas;
}
