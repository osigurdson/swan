// Compare the playground's layout with native Swan's, box by box. See ../README.md.
const fs=require('fs'),cp=require('child_process'),path=require('path');
const R=path.resolve(__dirname,'../../..'), W=R+'/.build/playground/parity', src=f=>fs.readFileSync(R+'/playground/src/'+f,'utf8');
const mod=new Function(['themes.js','engine.js','api.js','interp.js','examples.js'].map(src).join('\n')+';return {UI,Program,EXAMPLES,THEMES,SwanError};')();
module.exports=mod;
if(require.main!==module) return;
const extra=JSON.parse(fs.readFileSync(W+'/extra.json'));
let bad=0,total=0;
const part=+(process.argv[2]||0), parts=+(process.argv[3]||1); let idx=0;
for(const scale of [1,2]) for(const {name,code} of [...mod.EXAMPLES,...extra]){
  if(code.includes('grid_cols')) continue; // no native grid yet
  if(idx++%parts!==part) continue;
  const file=W+'/p'+part+'-'+name.replace(/\W+/g,'-');
  const old=code.replace(/sw_s\.font\.bold/g,'sw_s.bold').replace(/sw_div\(ui, sw_s\.flex_row/g,'sw_row(ui').replace(/sw_div\(/g,'sw_col(').replace(/sw_s\.text\.px\(/g,'sw_s.text_px(').replace(/sw_s\.text\.(_2xl|xs|sm|base|lg|xl|center|right)\b/g,(m,n)=>'sw_s.text_'+n.replace('_','')).replace(/sw_s\.(bg|text)\.(\w+)/g,'sw_s.$1(sw_c.$2)');
  const full=/\bdraw\(/.test(old)?old:'static void draw(sw_ui *ui, void *data){\n'+old+'}\n';
  const main=/\bmain\(/.test(full)?'':'\nint main(void){ sw_app app={.name="x",.draw=draw}; return sw_run(&app); }\n';
  fs.writeFileSync(file+'.c','#define _GNU_SOURCE\n#include "shim.h"\n'+full+main);
  cp.execSync(`cc -std=gnu11 -w -I${__dirname} -I${R}/include ${file}.c ${W}/../native/libswan.a $(pkg-config --libs wayland-client xkbcommon) -lm -o ${file}`);
  const r=cp.spawnSync(file,{env:{...process.env,SWAN_SHOT:`${file}-${scale}.png`,SWAN_SHOT_SCALE:scale,SWAN_DEBUG:'layout',SWAN_THEME:''},encoding:'utf8'});
  const native=r.stderr.split('\n').filter(l=>l.startsWith('  ')).map(l=>l.slice(2));
  const ui=new mod.UI(), p=new mod.Program(code,()=>{});
  ui.width=p.app.width; ui.height=p.app.height;
  if(p.app.theme) ui.theme=mod.THEMES.find(t=>t.name===p.app.theme);
  ui.fit(p.app.draw); ui.scale=scale; ui.frame(p.app.draw,null);
  const js=ui.dump().map(d=>d.text);
  let diff=0; for(let i=0;i<Math.max(js.length,native.length);i++) if(js[i]!==native[i]){ if(diff++<4) console.log(`  native: ${native[i]}\n  js:     ${js[i]}`);} 
  bad+=diff; total+=native.length; console.log(`${scale}x ${name}: ${native.length} nodes, ${diff} differ ${r.status?('exit '+r.status+r.stderr):''}`);
}
console.log(`${total} nodes compared, ${bad} differ`);
if(!total) process.exit(1);
