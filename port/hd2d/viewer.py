#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The stage viewer's page: viewer.py FOLDER writes FOLDER/index.html for the areas (area_*.js, Hd2d::Export) in it.
The page draws with hd2d.frag itself, turned to WebGL, so an area looks as it does in the game."""
import os, pathlib, re, shutil, sys

here = pathlib.Path(__file__).parent
folder = pathlib.Path(sys.argv[1])


def shader():
    s = (here / "hd2d.frag").read_text()

    def sub(a, b):
        nonlocal s
        assert a in s, a
        s = s.replace(a, b)

    sub("#version 450", "#version 300 es\nprecision highp float;\nprecision highp int;")
    sub("layout(location = 0) in vec2 at;", "in vec2 at;")
    sub("layout(location = 0) out vec4 colour;", "out vec4 colour;")
    s = re.sub(r"layout\(set = 2, binding = \d\) uniform", "uniform", s)
    block = re.search(r"layout\(set = 3, binding = 0\) uniform U \{\n(.*?)\n\};", s, re.S)
    members = "\n".join("uniform " + line.strip() for line in block.group(1).split("\n") if line.strip().startswith("vec4"))
    s = s[:block.start()] + members + """
uniform float origin, stripW, showFar, showGround, apart, mark, period;
uniform float shown[BANDS_N];""" + s[block.end():]
    s = re.sub(r"(?m)^([ \t]+)const ", r"\1", s)  # (locals: WebGL's const takes constants only)
    sub("BANDS = 10.0", "BANDS = float(BANDS_N)")
    sub("band[10];", "band[BANDS_N];")
    # the layers are the whole area's strips
    sub("    x += SIDE;\n", "    x += camera.x - origin;\n")
    sub("return texture(street, vec2(clamp(x,", "if (y >= view.x) { x += x < 0.0 ? period * ceil(-x / period) : x >= stripW ? -period * ceil((x - stripW + 1.0) / period) : 0.0; }\n"
        "    if (x < 0.0 || x >= stripW) { return vec4(0.0, 0.0, 0.0, 1.0); }\n    return texture(street, vec2(clamp(x,")
    sub("return texture(street, vec2(clamp(x, 0.5, W + 2.0 * SIDE - 0.5) / (W + 2.0 * SIDE), clamp(y, 0.5, H - 0.5) / H));",
        "return texture(street, vec2(x / stripW, clamp(y, 0.5, H - 0.5) / H));")
    sub("if (c < SIDE - EDGE ||", "if (shown[n] < 0.5 || c < SIDE - EDGE ||")
    sub("return texture(cuts, vec2(c / (W + 2.0 * SIDE),", "return texture(cuts, vec2((c - SIDE + camera.x - origin) / stripW,")
    sub("vec4 bg = streetAt(p);", "vec4 bg = streetAt(p);\n    bg.a *= showGround;")
    sub("vec3 far = skyAt(", "vec3 far = showFar * skyAt(")
    s = s.replace("atDepth(depthOf(max(band[next].x, view.x)))", "atDepth(depthOf(max(band[next].x, view.x)) * (1.0 - apart * 0.06 * float(next + 1)))")
    s = s.replace("atDepth(depthOf(max(band[n].x, view.x)))", "atDepth(depthOf(max(band[n].x, view.x)) * (1.0 - apart * 0.06 * float(n + 1)))")
    sub("colour = vec4(mix(clamp(lit, 0.0, 1.0), top.rgb, top.a), 1.0);",
        """if (mark > 0.5 && inside && inFront(bg.a)) { lit = mix(lit, vec3(0.0, 1.0, 0.0), 0.6); }
    colour = vec4(mix(clamp(lit, 0.0, 1.0), top.rgb, top.a), 1.0);""")
    return s


PAGE = r"""<!doctype html>
<meta charset="utf-8"><title>Stage viewer</title>
<style>
body{margin:0;background:#111;color:#ddd;font:13px sans-serif}
#bar{display:flex;gap:14px;align-items:center;flex-wrap:wrap;padding:6px 10px}
#view{display:block;margin:0 auto;width:min(100vw,115vh);cursor:grab;touch-action:none}
.strip{margin-top:6px}.strip label{display:block;padding:0 10px}
.strip canvas{display:block;width:100%;cursor:grab;image-rendering:pixelated;
 background:repeating-conic-gradient(#333 0 25%,#2a2a2a 0 50%) 0 0/16px 16px}
#notes{white-space:pre-wrap;padding:8px 10px}
</style>
<div id="bar">
 <select id="area"></select>
 <span id="where"></span>
 <label><input type="checkbox" id="far" checked> far</label>
 <label><input type="checkbox" id="ground" checked> ground and walls</label>
 <span id="bands"></span>
 <label><input type="checkbox" id="walls" checked> side walls stood up</label>
 <label>camera follows character <input type="range" id="follow" min="-192" max="192" step="1" value="0"></label>
 <label><input type="checkbox" id="held"> after the entrance</label>
 <label>straighten floor lines <input type="range" id="shear" min="0" max="2.5" step="0.05" value="0"></label>
 <label><input type="checkbox" id="rawmap"> before cut-outs</label>
 <label><input type="checkbox" id="mark"> green: drawn over fighters</label>
 <label>pull apart <input type="range" id="apart" min="0" max="1" step="0.05" value="0"></label>
 <button id="save">Save notes</button>
</div>
<canvas id="view" width="1536" height="896"></canvas>
<div style="padding:4px 10px;color:#999">Drag or wheel: move along. Right drag: swing the camera. Shift+wheel: distance. Middle click: reset. Double click: note.</div>
<div id="strips"></div>
<div id="notes"></div>
<script>const AREAS=[];</script>
__DATA__
<script id="frag" type="x">__SHADER__</script>
<script>
const $=id=>document.getElementById(id), W=384, H=224;
const view=$('view'), gl=view.getContext('webgl2');
let area, images, program, textures={}, x=0, yaw=0, pitch=0, back=1;
let notes=JSON.parse(localStorage.getItem('stageNotes')||'[]');
const load=src=>new Promise((ok,no)=>{const i=new Image();i.onload=()=>ok(i);i.onerror=no;i.src=src;});
const bitmap=async src=>createImageBitmap(await (await fetch(src)).blob(),{premultiplyAlpha:'none',colorSpaceConversion:'none'});
function compile(n){
  const p=gl.createProgram();
  const add=(type,src)=>{const s=gl.createShader(type);gl.shaderSource(s,src);gl.compileShader(s);
    if(!gl.getShaderParameter(s,gl.COMPILE_STATUS))throw alert(gl.getShaderInfoLog(s));gl.attachShader(p,s);};
  add(gl.VERTEX_SHADER,`#version 300 es
out vec2 at;void main(){vec2 p=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2));at=p;gl_Position=vec4(p.x*2.0-1.0,1.0-p.y*2.0,0,1);}`);
  add(gl.FRAGMENT_SHADER,$('frag').textContent.replace('precision highp int;','precision highp int;\n#define BANDS_N '+n));
  gl.linkProgram(p);return p;
}
function texture(unit,w,h,source){
  if(textures[unit])gl.deleteTexture(textures[unit]);
  const t=textures[unit]=gl.createTexture();
  gl.activeTexture(gl.TEXTURE0+unit);gl.bindTexture(gl.TEXTURE_2D,t);
  gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,w,h,0,gl.RGBA,gl.UNSIGNED_BYTE,null);
  for(const [image,y] of source)gl.texSubImage2D(gl.TEXTURE_2D,0,0,y,gl.RGBA,gl.UNSIGNED_BYTE,image);
  for(const k of [gl.TEXTURE_MIN_FILTER,gl.TEXTURE_MAG_FILTER])gl.texParameteri(gl.TEXTURE_2D,k,gl.NEAREST);
  for(const k of [gl.TEXTURE_WRAP_S,gl.TEXTURE_WRAP_T])gl.texParameteri(gl.TEXTURE_2D,k,gl.CLAMP_TO_EDGE);
}
async function choose(i){
  area=AREAS[i];
  images={sky:await bitmap(area.sky),raw:await bitmap(area.raw),street:await bitmap(area.street),
    cuts:await Promise.all(area.cuts.map(c=>bitmap(c.png)))};
  const n=Math.max(1,area.cuts.length);
  program=compile(n);gl.useProgram(program);
  gl.pixelStorei(gl.UNPACK_ALIGNMENT,1);
  texture(0,W,H,[[images.sky,0]]);
  texture(2,1,1,[]);texture(3,1,1,[]);
  texture(4,area.width,H*n,images.cuts.map((c,k)=>[c,k*H]));
  ['sky','street','actors','panel','cuts'].forEach((u,k)=>gl.uniform1i(gl.getUniformLocation(program,u),k));
  $('bands').innerHTML=area.cuts.map((c,k)=>`<label><input type="checkbox" class="band" checked data-k="${k}"> cards at line ${c.foot}</label>`).join(' ');
  for(const b of document.querySelectorAll('.band'))b.onchange=draw;
  x=range()[0];
  $('shear').value=(area.stage===0&&area.area!==1)||(area.stage===5&&area.area===0)?2:0;
  strips();ground();
}
function ground(){texture(1,area.width,H,[[$('rawmap').checked?images.raw:images.street,0]]);draw();}
function strips(){
  const list=[['Far layer (one screen, repeats)',images.sky,null],['Ground and walls, as the game maps them',images.raw,'walls'],
    ['Ground and walls with the standing things cut out',images.street,'walls'],
    ...area.cuts.map((c,k)=>[`Cut-out cards standing on line ${c.foot}`,images.cuts[k],null])];
  $('strips').innerHTML='';
  for(const [name,image,extra] of list){
    const d=document.createElement('div');d.className='strip';
    d.innerHTML=`<label>${name}</label><canvas width="${W*3}" height="${H}"></canvas>`;
    $('strips').appendChild(d);
    const c=d.querySelector('canvas');c.image=image;c.extra=extra;c.far=image===images.sky;drag(c,3);
  }
}
// where each section's camera starts, as the game has it (several sections share one map)
const STARTS={'0_0':96,'0_1':1616,'0_2':2304,'1_0':0,'1_1':1280,'1_2':3840,'1_3':4608,'2_0':0,'2_1':3840,'2_2':1792,'3_0':0,'3_1':3328,'4_0':0,'5_0':0,'5_1':5136,'5_2':9984};
// how far the view may go: the game's own range; at an end with a wall, to where the wall meets the screen's edge
function range(){
  const start=a=>Math.max(a.left,STARTS[a.name]??a.left);
  const left=start(area), right=Math.min(area.right,...AREAS.filter(a=>a.stage===area.stage&&start(a)>left).map(start));
  const half=W/2*area.orbit[3]*back, depth=line=>area.view[2]+(Math.min(Math.max(line,area.view[0]),H)-area.view[0])*area.view[3];
  const met=s=>half/depth(s[3]<0?area.view[0]:Math.abs(s[2])+s[3]);
  let lo=left, hi=right-W;
  const first=area.sides.filter(s=>s[2]<1000&&s[1]<s[0]&&s[1]>left-64&&s[1]<left+256).sort((a,b)=>a[1]-b[1])[0];
  const last=area.sides.filter(s=>s[2]<1000&&s[1]>s[0]&&s[1]<right+64&&s[1]>right-256).sort((a,b)=>b[1]-a[1])[0];
  if(first)lo=first[1]+met(first)-W/2;
  if(last)hi=last[1]-met(last)-W/2;
  if(area.stop&&($('held').checked||area.stop!==4608))lo=Math.max(lo,area.stop+half/depth(area.view[0])-W/2);
  if(area.end)hi=Math.min(hi,area.end-half/depth(area.view[0])-W/2);
  return [lo-area.origin,hi-area.origin];
}
function draw(){
  if(!program)return;
  {const [lo,hi]=range();x=hi<lo?(lo+hi)/2:Math.min(Math.max(x,lo),hi);}
  const camera=area.origin+x, u=name=>gl.getUniformLocation(program,name);
  const apart=+$('apart').value;
  gl.uniform4fv(u('view'),area.view);
  gl.uniform4f(u('orbit'),yaw+apart*0.45,pitch,area.orbit[2],area.orbit[3]*back);
  gl.uniform4f(u('sun'),area.sun[0],area.sun[1],area.sun[2],0);
  gl.uniform4fv(u('air'),area.air);
  const lamps=area.lamps.filter(l=>l[0]>camera-200&&l[0]<camera+580).slice(0,24);
  gl.uniform4f(u('camera'),camera,0,lamps.length,area.cuts.length);
  if(lamps.length){gl.uniform4fv(u('lamp[0]'),lamps.flatMap(l=>l.slice(0,4)));gl.uniform4fv(u('hue[0]'),lamps.flatMap(l=>l.slice(4,8)));}
  if(area.cuts.length)gl.uniform4fv(u('band[0]'),area.cuts.flatMap(c=>[c.foot,area.bare||0,0,0]));
  const near=$('walls').checked?area.sides.filter(s=>Math.max(s[0],s[1])>camera-400&&Math.min(s[0],s[1])<camera+784).slice(0,8):[];
  const sides=Array.from({length:8},(_,k)=>near[k]?[near[k][0]-camera,near[k][1]-camera,near[k][2],near[k][3]]:[0,0,0,0]).flat();
  gl.uniform4fv(u('side[0]'),sides);gl.uniform4f(u('lean'),+$('shear').value,+$('follow').value,0,0);gl.uniform1f(u('period'),area.period);
  gl.uniform1f(u('origin'),area.origin);gl.uniform1f(u('stripW'),area.width);
  gl.uniform1f(u('showFar'),+$('far').checked);gl.uniform1f(u('showGround'),+$('ground').checked);
  gl.uniform1f(u('apart'),apart);gl.uniform1f(u('mark'),+$('mark').checked);
  const shown=[...document.querySelectorAll('.band')].map(b=>+b.checked);
  gl.uniform1fv(u('shown[0]'),shown.length?shown:[0]);
  gl.viewport(0,0,view.width,view.height);gl.drawArrays(gl.TRIANGLES,0,3);
  for(const c of document.querySelectorAll('.strip canvas')){
    const g=c.getContext('2d');g.imageSmoothingEnabled=false;g.clearRect(0,0,c.width,c.height);
    if(c.far){g.drawImage(c.image,W,0);continue;}
    g.drawImage(c.image,W-x,0);
    g.strokeStyle='#ff0';g.strokeRect(W+.5,.5,W-1,H-1);
    g.strokeStyle='#f33';for(const e of [area.left,area.right]){const at=W+e-camera;g.beginPath();g.moveTo(at,0);g.lineTo(at,H);g.stroke();}
    if(c.extra){g.strokeStyle='#0ff';for(const s of area.sides){g.beginPath();g.moveTo(W+s[0]-camera,s[2]);g.lineTo(W+s[1]-camera,s[2]+s[3]);g.stroke();}}
  }
  $('where').textContent=`area ${area.name}  camera ${Math.round(camera)}`;
}
function drag(element,across){
  element.oncontextmenu=e=>e.preventDefault();
  element.onpointerdown=e=>{if(e.button===1){yaw=pitch=0;back=1;draw();return;}element.setPointerCapture(e.pointerId);element.last=[e.clientX,e.clientY,e.button];};
  element.onpointerup=()=>element.last=null;
  element.onpointermove=e=>{const l=element.last;if(!l)return;
    const dx=e.clientX-l[0], dy=e.clientY-l[1];element.last=[e.clientX,e.clientY,l[2]];
    if(l[2]===2){yaw=Math.max(-.8,Math.min(.8,yaw-dx*.004));pitch=Math.max(-.5,Math.min(.5,pitch-dy*.004));}
    else x-=dx*across*W/element.clientWidth;
    draw();};
  element.onwheel=e=>{e.preventDefault();const d=e.deltaY||e.deltaX;
    if(e.shiftKey&&element===view)back=Math.max(.5,Math.min(3,back*(d>0?1.1:1/1.1)));else x+=d*0.6;draw();};
}
drag(view,1);
view.ondblclick=e=>{const r=view.getBoundingClientRect();
  const px=Math.round((e.clientX-r.left)/r.width*W), py=Math.round((e.clientY-r.top)/r.height*H);
  const text=prompt('Note');if(!text)return;
  notes.push(`area ${area.name} | camera ${Math.round(area.origin+x)} | at ${px},${py} | ${text}`);
  localStorage.setItem('stageNotes',JSON.stringify(notes));show();};
const show=()=>$('notes').textContent=notes.join('\n');
$('save').onclick=()=>{const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([notes.join('\n')+'\n']));a.download='stage-notes.txt';a.click();};
for(const id of ['far','ground','walls','mark','apart','shear','follow','held'])$(id).oninput=draw;
$('rawmap').oninput=ground;
AREAS.sort((a,b)=>a.stage-b.stage||a.area-b.area);
$('area').innerHTML=AREAS.map((a,i)=>`<option value="${i}">level ${a.stage+1}, section ${a.area+1}</option>`).join('');
$('area').onchange=e=>choose(+e.target.value);
addEventListener('keydown',e=>{if(e.key==='ArrowLeft'){x-=32;draw();}if(e.key==='ArrowRight'){x+=32;draw();}});
show();{const [a,c,w,k]=location.hash.slice(1).split(",").map(Number);$("area").value=a||0;choose(a||0).then(()=>{if(w!==undefined)$("walls").checked=!!w;if(k)$("shear").value=k;{const f=location.hash.slice(1).split(",")[4];if(f)$("follow").value=f;}if(c){x=c-area.origin;}draw();});}
</script>
"""

data = "\n".join(f'<script src="{f.name}"></script>' for f in sorted(folder.glob("area_*.js")))
(folder / "index.html").write_text(PAGE.replace("__DATA__", data).replace("__SHADER__", shader()))
print("wrote", folder / "index.html")

# the 3D view and the pixel editor beside it, reading the same areas
for source, name in (("viewer3d.html", "3d.html"), ("editor.html", "editor.html"), ("marks.js", "marks.js")):
    shutil.copyfile(os.path.join(os.path.dirname(os.path.abspath(__file__)), source), os.path.join(sys.argv[1], name))
