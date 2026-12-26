// Compare the playground's layout with native Swan's, box by box. See ../README.md.
const fs=require('fs'),cp=require('child_process'),path=require('path');
const R=path.resolve(__dirname,'../../..'), W=R+'/.build/playground/parity', src=f=>fs.readFileSync(R+'/playground/src/'+f,'utf8');
const mod=new Function(['themes.js','engine.js','api.js','interp.js','examples.js'].map(src).join('\n')+';return {UI,Program,EXAMPLES,THEMES,SwanError};')();
module.exports=mod;
if(require.main!==module) return;
const extra=JSON.parse(fs.readFileSync(W+'/extra.json'));
let bad=0,total=0;
// Swan uses 32-bit floats, so allow a hundredth of a pixel.
const NUM=/-?\d+(\.\d+)?(e-?\d+)?/g;
const same=(a,b)=>a===b||(a!==undefined&&b!==undefined&&a.replace(NUM,'#')===b.replace(NUM,'#')&&
  a.match(NUM).every((n,i)=>Math.abs(n-b.match(NUM)[i])<=0.01));
const built=new Set();
const part=+(process.argv[2]||0), parts=+(process.argv[3]||1); let idx=0;
for(const {name,code} of [...mod.EXAMPLES,...extra]) for(const scale of [1,2]){
  if((idx++>>1)%parts!==part) continue;
  const file=W+'/p'+part+'-'+name.replace(/\W+/g,'-');
  const full=/\bdraw\(/.test(code)?code:'static void draw(sw_ui *ui, void *data){\n'+code+'}\n';
  const main=/\bmain\(/.test(full)?'':'\nint main(void){ sw_app app={.name="x",.draw=draw}; return sw_run(&app); }\n';
  fs.writeFileSync(file+'.c','#define _GNU_SOURCE\n#include "swan.h"\n#include <stdio.h>\n#include <string.h>\nstatic inline void cancel(void){} static inline void save_settings(void){}\n'+full+main);
  if(!built.has(file)) cp.execSync(`cc -std=gnu11 -w -I${R}/include ${file}.c ${W}/../native/libswan.a $(pkg-config --libs wayland-client xkbcommon) -lm -o ${file}`);
  built.add(file);
  const r=cp.spawnSync(file,{env:{...process.env,SWAN_SHOT:`${file}-${scale}.png`,SWAN_SHOT_SCALE:scale,SWAN_DEBUG:'layout',SWAN_THEME:''},encoding:'utf8'});
  const native=r.stderr.split('\n').filter(l=>l.startsWith('  ')).map(l=>l.slice(2));
  const ui=new mod.UI(), p=new mod.Program(code,()=>{});
  ui.width=p.app.width; ui.height=p.app.height;
  if(p.app.theme) ui.theme=mod.THEMES.find(t=>t.name===p.app.theme);
  ui.fit(p.app.draw); ui.scale=scale; ui.frame(p.app.draw,null);
  const js=ui.dump().map(d=>d.text);
  let diff=0; for(let i=0;i<Math.max(js.length,native.length);i++) if(!same(js[i],native[i])){ if(diff++<4) console.log(`  native: ${native[i]}\n  js:     ${js[i]}`);} 
  bad+=diff; total+=native.length; console.log(`${scale}x ${name}: ${native.length} nodes, ${diff} differ ${r.status?('exit '+r.status+r.stderr):''}`);
}
console.log(`${total} nodes compared, ${bad} differ`);
if(!total) process.exit(1);
