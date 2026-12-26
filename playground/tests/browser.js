// Drive the built page in headless Chromium. See README.md.
const path=require('path'), R=path.resolve(__dirname,'../..');
const {chromium}=require(R+'/.build/playground/node_modules/playwright-core');
const S=R+'/.build/playground/';
let fails=0; const EX='sw_div(ui, sw_s.p(4)) {\n    sw_label(ui, "Hello");\n}\n'; const ok=(n,c,x='')=>{ if(!c)fails++; console.log(c?'  ok  ':'FAIL  ',n,c?'':x); };
(async()=>{
 const b=await chromium.launch({executablePath:process.env.CHROMIUM});
 const p=await b.newPage({viewport:{width:1440,height:900}}); const errs=[];
 p.on('pageerror',e=>errs.push(e.message)); p.on('console',m=>m.type()==='error'&&errs.push(m.text()));
 await p.goto('file://'+R+'/playground/index.html'); await p.waitForTimeout(400);
 const pick=async n=>{await p.selectOption('#example',n);await p.waitForTimeout(120)};
 const err=()=>p.$eval('#error',x=>x.hidden?'':x.textContent);
 const tree=()=>p.evaluate(()=>ui.dump().map(d=>d.text.trim()));
 const at=async re=>{ const l=await p.evaluate(s=>{const r=new RegExp(s);const i=ui.nodes.findIndex(n=>n.label!==null&&n.kind!=='label'&&r.test(n.label));const l=ui.layout[i],b=canvas.getBoundingClientRect(),z=+document.getElementById('zoom').value;return {x:b.left+(l.x+l.width/2)*z,y:b.top+(l.y+l.height/2)*z}},re); return l; };
 const click=async re=>{const l=await at(re);await p.mouse.move(l.x,l.y);await p.mouse.down();await p.mouse.up();};
 const set=async c=>{await p.evaluate(c=>editor.setValue(c),c);await p.waitForTimeout(200)};
 const pixels=()=>p.evaluate(()=>canvas.toDataURL());
 await click('Save'); await click('Cancel');
 ok('guide example logs its stubs',/save_settings\(\)[\s\S]*cancel\(\)/.test(await p.$eval('#log',x=>[...x.children].map(c=>c.textContent).join('\n'))));
 await pick('Counter'); await click('Down'); await click('Up'); await click('Up'); await click('Up'); await click('Down');
 ok('counter counts; disabled ignored',(await tree()).some(t=>t.includes('Value: 2')),await tree());
 await p.selectOption('#zoom','2'); await click('Up'); ok('clicks at 2x zoom',(await tree()).some(t=>t.includes('Value: 3'))); await p.selectOption('#zoom','1');
 await set('sw_div(ui, sw_s.h(20), sw_s.overflow_y_auto) {\n    for (int i = 0; sw_theme_at(i); i++) {\n        bool on = !strcmp(sw_theme_at(i), sw_theme_name(ui));\n        sw_label(ui, sw_theme_at(i), sw_s.scroll_into_view(on));\n    }\n}\nif (sw_btn(ui, "Prev")) sw_prev_theme(ui);\n');
 const offset=()=>p.evaluate(()=>ui.layout.find(l=>l.scroll).scroll.offset);
 const start=await offset(); await click('Prev'); ok('prev wraps and scrolls into view',start===0&&await offset()>0,await offset()); await click('Prev'); 
 await p.evaluate(()=>{ui.moveView(ui.layout.find(l=>l.scroll).scroll,-9999)}); await p.mouse.move(5,5); await p.waitForTimeout(100); ok('scrolling away stays',await offset()===0,await offset());
 await pick('Theme studio'); await click('^nord$'); ok('set_theme',await p.evaluate(()=>ui.theme.name)==='nord'); ok('page follows',await p.inputValue('#theme')==='nord');
 await click('Next page'); ok('next page',(await tree()).some(t=>t.includes('gruvbox')));
 await pick('Task list'); await p.focus('#canvas'); await p.keyboard.type('Buy milk ');await p.evaluate(()=>canvas.dispatchEvent(new KeyboardEvent('keydown',{key:'é',bubbles:true}))); await p.keyboard.press('Enter');
 ok('typed task added',(await tree()).some(t=>t.includes('label "Buy milk é"')),await tree());
 await p.keyboard.type('hello world'); await p.keyboard.press('Shift+Home'); await p.keyboard.type('x'); ok('selection replaced',(await tree()).some(t=>t.startsWith('input "x"')));
 await click('Done'); ok('done toggles',(await tree()).some(t=>t.includes('"Undo"')));
 const l=await at('Undo'); await p.mouse.move(l.x-100,l.y+60); await p.mouse.wheel(0,500); await p.waitForTimeout(80);
 ok('wheel scrolls',await p.evaluate(()=>ui.layout.find(l=>l.scroll).scroll.offset>0));
 const box=await (await p.$('.grip.se')).boundingBox(); await p.mouse.move(box.x+9,box.y+9); await p.mouse.down(); await p.mouse.move(box.x+59,box.y+39); await p.mouse.up();
 ok('drag resizes, state kept',(await p.textContent('#dimensions')).split('  ')[0]==='440 × 320'&&(await tree()).some(t=>t.includes('Buy milk')),await p.textContent('#dimensions'));
 await p.click('#fit'); ok('undo resize',(await p.textContent('#dimensions')).split('  ')[0]==='340 × 260');
 await p.click('nav [data-tab=tree]'); await p.check('#inspect'); const h=await at('Add'); await p.mouse.move(h.x,h.y); await p.waitForTimeout(80);
 ok('inspect',/^button\s+64 × 32/.test(await p.textContent('#hint')),await p.textContent('#hint')); await p.screenshot({path:S+'pg-3.png'}); await p.uncheck('#inspect');
 // errors keep the last frame
 await pick('Notifications'); const before=await pixels();
 const bad={ 'sw_label(ui, "x", sw_s.bold);':/is now sw_s\.font\.bold/, 'sw_label(ui, "x", sw_s.text.bold);':/it's sw_s\.font\.bold/, 'sw_label(ui, "x", sw_s.secondary);':/sw_s\.bg\.secondary or sw_s\.text\.secondary/, 'sw_label(ui, "x", sw_s.text(sw_c.muted));':/text_color\(role\)/, 'sw_div(ui, sw_s.bg(sw_c.primary)) { }':/bg_color/, 'sw_label(ui, "x", sw_s.text.2xl);':/_2xl/, 'sw_label(ui, "x", sw_s.text_2xl);':/text\._2xl/, 'sw_label(ui, "x", sw_s.bg.primry);':/sw_s\.bg\.primary/, 'sw_label(ui, "x", sw_s.size(24));':/sw_s\.text\.xl/, 'sw_div(ui, sw_s.flex_row, sw_s.center) { }':/items\.center/, 'sw_label(ui, "x", sw_s.color(sw_c.muted));':/text\.muted/, 'sw_label(ui, "x", sw_s.align.center);':/sw_s\.text\.left/, 'sw_label(ui, "x", sw_s.text);':/needs one of/, 'sw_label("x");':/needs ui/, 'sw_label(ui, "x", sw_s.blod);':/did you mean sw_s\.font\.bold/, 'sw_label(ui, "x")':/expected ;/, 'sw_div(ui, sw_s.flex_row) {\n sw_label(ui, "x");':/never closed/, 'sw_row(ui) { }':/sw_div\(ui, sw_s\.flex_row/, 'sw_col(ui) { }':/stacks by default/, 'sw_div(ui, sw_s.flex_row, sw_s.overflow_y_auto) { }':/stack/, 'sw_label(ui, "x", sw_s.flex_row);':/needs a sw_div/, 'sw_div(ui, sw_s.grid_cols(0)) { }':/whole number/, 'swan_button(ui, "x");':/sw_btn/,
  'sw_div(ui, sw_c.base_200) { }':/isn't a style/, 'sw_div(ui, sw_s.rounded) { }':/needs one of/, 'sw_div(ui, sw_s.p) { }':/takes a value/, 'sw_buton(ui, "x");':/did you mean/, 'sw_div(ui, sw_s.flex_row) { return; }':/sw_div_end first/, 'for (;;) { }':/too long/,
  'sw_input(ui, "x", 3);':/char array/, 'sw_cmp_progress(ui, 4);':/component/, 'int x = 1 / 0;':/zero/, 'sw_label(ui, "abc);':/closing quote/, 'sw_div(ui, sw_s.p(-1)) { }':/0 or more/, 'sw_label(ui, nme);':/isn't declared/, 'char b[4]; sw_label(ui, "" + 1 * b);':/number/ ,'sw_div(ui, SWAN_P(2)) { }':/old style/,'int a[2]; a[5] = 1;':/outside/};
 for(const [c,re] of Object.entries(bad)){ await set(c); const e=await err(); ok('error: '+c.replace(/\n/g,' '),re.test(e)&&/^Line \d/.test(e),e); }
 ok('last good frame stays',await pixels()===before);
 await set('static int n;\nif (sw_btn(ui, "hit")) n++;\nfor (int i = 0; i < n; i++) sw_label(ui, "row");\nsw_div(ui, sw_s.flex_row) { sw_div_end(ui); break; }'); ok('bare statics, early end',await err()==='',await err()); await click('hit'); await click('hit'); ok('bare state persists',(await tree()).filter(t=>t.includes('row"')).length===2);
 await set('float f = 7 / 2; int i = 7.9; char t[64]; int a[] = { 1, [3] = 9 };\nstruct p { int x, y; } p = { .y = 4 }; struct p q = p; q.y++;\nint *z = &a[3]; (*z)++; unsigned k = 0; do k += 2; while (k < 5);\nswitch (i) { case 7: k++; break; default: k = 0; }\nsnprintf(t, sizeof t, "%.1f %d %d %zu %d %d %d %u %05.1f|%-4s|", f, i, a[3], sizeof a / sizeof *a, p.y, q.y, -7 / 2, k, 2.25, "ab");\nsw_label(ui, t);');
 ok('C semantics',(await tree()).some(t=>t.includes('"3.0 7 10 4 4 5 -3 7 002.3|ab  |"')||t.includes('"3.0 7 10 4 4 5 -3 7 002.2|ab  |"')),[await err(),await tree()]);
 await set('sw_color c = sw_c.accent; bool done = true;\nsw_label(ui, "x", sw_s.bg_color(c), done ? sw_s.text.muted : sw_s.text.success);\nsw_btn(ui, "b", sw_s.primary, sw_s.outline);'); ok('variable colours',await err()==='',await err());
 await pick('Responsive'); const size=()=>p.evaluate(()=>[ui.width,ui.height]), pane=()=>p.evaluate(()=>[$('stage').clientWidth-48,$('stage').clientHeight-48]), scrolls=()=>p.evaluate(()=>{const s=$('stage');return s.scrollWidth>s.clientWidth||s.scrollHeight>s.clientHeight});
 const filled=async(n)=>{await p.waitForTimeout(80);const a=await size(),b=await pane();ok(n,String(a)===String(b)&&!await scrolls(),{a,b})};
 const drag=async(sel,dx,dy)=>{const r=await (await p.$(sel)).boundingBox(),x=r.x+r.width/2,y=r.y+r.height/2;await p.mouse.move(x,y);await p.mouse.down();await p.mouse.move(x+dx,y+dy,{steps:4});await p.mouse.up()};
 await filled('fills the pane'); const w0=(await size())[0], h0=(await size())[1];
 await drag('.split.x',200,0); await filled('divider narrows it'); ok('narrower',Math.abs(w0-200-(await size())[0])<=2,await size());
 await drag('.split.y',0,60); await filled('lower divider'); ok('taller',Math.abs(h0+60-(await size())[1])<=2,[h0,await size()]);
 await p.setViewportSize({width:1200,height:800}); await filled('browser resize');
 await p.selectOption('#zoom','2'); await p.waitForTimeout(80); ok('fill at 2x',(await size())[0]===Math.floor((await pane())[0]/2),await size()); await p.selectOption('#zoom','1');
 await p.reload(); await p.waitForTimeout(300); await filled('fill and dividers kept'); 
 await p.uncheck('#fill'); ok('own size back',String(await size())==='660,430',await size()); await p.check('#fill'); await filled('fill again');
 await p.dblclick('.split.x'); await p.dblclick('.split.y'); await p.setViewportSize({width:1440,height:900}); await filled('dividers reset');
 const shut=()=>p.evaluate(()=>$('panel').hidden), h1=(await size())[1], ph=await p.evaluate(()=>$('panel').offsetHeight);
 await p.click('#collapse'); await filled('collapsed'); ok('panel height goes to the window',await shut()&&Math.abs((await size())[1]-h1-ph)<=1,[h1,ph,await size()]); await p.screenshot({path:S+'fill.png'});
 await p.reload(); await p.waitForTimeout(300); ok('collapse kept',await shut()); await filled('collapsed after reload');
 await p.click('nav [data-tab=tree]'); ok('a tab opens it',!await shut()); await filled('open again'); await p.click('nav [data-tab=reference]');
 await drag('.split.y',0,2000); ok('drag down collapses',await shut()); await drag('.split.y',0,-200); ok('drag up opens',!await shut()); await filled('dragged open');
 await drag('.split.y',0,-2000); await filled('panel at its tallest'); await p.dblclick('.split.y');
 await drag('.split.x',2000,0); await filled('narrowest'); const n=(await size())[0]; await drag('.split.x',-3000,0); await filled('widest'); const x=(await size())[0]; ok('reaches every cut-off',n<200&&x>=1024,[n,x]); await p.dblclick('.split.x'); await filled('reset');
 await drag('.grip.e',-60,0); ok('dragging the window leaves fill',!await p.isChecked('#fill')); await p.click('#fit');
 const cols=()=>p.evaluate(()=>{const g=ui.layout.find(l=>l.grid);return [g.grid,ui.layout.filter(l=>l.container&&l.parent===0)[1].dir]});
 ok('wide',JSON.stringify(await cols())==='[4,1]',await cols()); await p.screenshot({path:S+'resp-1.png'});
 for(const [w,want] of [[560,'[2,1]'],[400,'[2,0]']]){await p.evaluate(w=>{ui.width=w;custom={width:w,height:ui.height};frame()},w);ok('at '+w,JSON.stringify(await cols())===want,await cols());await p.screenshot({path:S+'resp-'+w+'.png'});}
 // sw_tiny, at its edges and at sizes a tiling compositor might give.
 await pick('Tiny window'); await p.uncheck('#fill');
 const sized=async(w,h)=>{await p.evaluate(([w,h])=>{ui.width=w;ui.height=h;custom={width:w,height:h};frame()},[w,h]);return p.evaluate(()=>({tiny:!ui.layout.some(l=>l.grid),said:$('dimensions').textContent.endsWith('tiny'),cut:ui.layout.slice(1).some(l=>l.x<0||l.y<0||l.x+l.width>ui.width+.01||l.y+l.height>ui.height+.01)}))};
 for(const [w,h,t] of [[256,180,false],[255,180,true],[256,179,true],[1200,100,true],[200,900,true],[60,56,true],[1200,900,false]]){const r=await sized(w,h);ok(`tiny at ${w}x${h}`,r.tiny===t&&r.said===t&&!r.cut,r)}
 await p.evaluate(()=>{ui.width=200;ui.height=100;custom={width:200,height:100};frame()}); await p.screenshot({path:S+'tiny.png'});
 await p.check('#fill'); await pick('Blank'); await set('sw_label(ui, sw_tiny(ui) ? "t" : "a normal popup");'); const popup=()=>p.evaluate(()=>ui.nodes[1].label);
 ok('a content-sized popup is not tiny',await popup()==='a normal popup',await popup()); await p.evaluate(()=>{ui.width=100;frame()}); ok('until it is resized',await popup()==='t',await popup()); await p.click('#reset');
 // One name for two things is an error, as in C.
 for(const [n,code,want] of [['style and function','const sw_style card = SW_STYLE(sw_s.p(4));\nstatic void card(sw_ui *ui) {\n    sw_label(ui, "x");\n}\nstatic void draw(sw_ui *ui, void *data) {\n    card(ui);\n}\n',/both a variable and a function/],['local style, then call','static void card(sw_ui *ui) {\n    sw_label(ui, "x");\n}\nstatic void draw(sw_ui *ui, void *data) {\n    const sw_style card = sw_s.font.bold;\n    card(ui);\n}\n',/can't be called/]]){
  await pick('Blank'); await set(code); const said=await p.textContent('#error'); ok(n+' clash',want.test(said),said)} await p.click('#reset');
 // The grid guide opens, and its example runs.
 await pick('Blank'); await p.click('#reference summary'); ok('grid guide opens',await p.isVisible('#reference details pre')); await p.screenshot({path:S+'guide.png'});
 for(const code of await p.evaluate(()=>GUIDES.map(g=>g.code))){await set(code); ok('guide example runs',await p.evaluate(()=>$('error').hidden&&ui.layout[1].grid===3&&ui.nodes.length===6))} await p.click('#reset');
 // The dashboard: nothing sticks out sideways, and what's too tall can be scrolled to.
 await pick('Dashboard'); await p.uncheck('#fill');
 for(const [w,h] of [[1080,720],[800,600],[640,400],[480,300],[300,500],[256,180],[1200,190],[255,180]]){await p.evaluate(([w,h])=>{ui.width=w;ui.height=h;custom={width:w,height:h};frame()},[w,h]);
  const r=await p.evaluate(()=>{const v=ui.layout.find(l=>l.scroll),kids=v?childrenOf(ui.layout,v):ui.layout.slice(1),end=Math.max(...kids.map(l=>l.y+l.height));return {side:ui.layout.some(l=>l.x<0||l.x+l.width>ui.width+.01),below:v&&v.y+v.height>ui.height,lost:end-(v?v.y+v.height+v.scroll.max-v.scroll.offset:ui.height)}});
  ok(`dashboard at ${w}x${h}`,!r.side&&!r.below&&r.lost<.01,r); if([1080,640,300,1200,255].includes(w))await (await p.$('#canvas')).screenshot({path:S+`dash-${w}.png`})}
 await p.check('#fill');
 // The grid against the browser's own CSS grid.
 const grid=await p.evaluate(()=>{let bad=0,n=0;const R=(a)=>a[Math.floor(Math.random()*a.length)];for(let t=0;t<200;t++){const cols=R([1,2,3,5]),gap=R([0,4,9]),pad=R([0,8]),W=R([200,333,500]),H=R([0,300,700]),al=R([START,CENTER,END,STRETCH]);const kids=Array.from({length:R([1,2,4,7])},()=>({w:R([10,40,90]),h:R([10,33,60]),fixed:R([true,false])}));
  const nodes=[layoutDefault()];Object.assign(nodes[0],{container:true,grid:cols,gap,pad:[pad,pad,pad,pad],items:al});kids.forEach((k,i)=>{nodes.push(Object.assign(layoutDefault(),{naturalW:k.w,naturalH:k.h},k.fixed?{wMode:FIXED,hMode:FIXED,w:k.w,h:k.h}:{}));layoutAppend(nodes,0,i+1)});layoutMeasure(nodes);const height=H||nodes[0].naturalH;layoutArrange(nodes,0,0,W,height);
  const d=document.createElement('div');d.style.cssText=`position:fixed;left:0;top:0;box-sizing:border-box;display:grid;grid-template-columns:repeat(${cols},minmax(0,1fr));gap:${gap}px;padding:${pad}px;width:${W}px;${H?`height:${H}px;`:''}align-items:${['start','center','end','','stretch'][al]}`;
  kids.forEach(k=>{const c=document.createElement('div');c.style.cssText=k.fixed?`width:${k.w}px;height:${k.h}px`:'';if(!k.fixed){const i=document.createElement('div');i.style.cssText=`width:${k.w}px;height:${k.h}px`;c.append(i)}d.append(c)});document.body.append(d);
  if(Math.abs(d.getBoundingClientRect().height-height)>.1)bad++;[...d.children].forEach((c,i)=>{const r=c.getBoundingClientRect(),l=nodes[i+1];n++;if([r.x-l.x,r.y-l.y,r.width-l.width,r.height-l.height].some(v=>Math.abs(v)>.1))bad++});d.remove()}return {bad,n}});
 ok('grid matches CSS grid ('+grid.n+' boxes)',grid.bad===0,grid); if(!grid.bad)console.log('      grid boxes checked against CSS:',grid.n);
 // flex_1 and grow against the browser's own flexbox: rows and columns, some too small, some nested, some scrolling.
 const flex=await p.evaluate(()=>{let bad=0,n=0;const R=(a)=>a[Math.floor(Math.random()*a.length)];for(let t=0;t<400;t++){const row=R([true,false]),gap=R([0,4,9]),M=R([60,150,300,600]);
  const nodes=[layoutDefault()],els=[],d=document.createElement('div');Object.assign(nodes[0],{container:true,dir:row?ROW:COL,gap,items:STRETCH});
  d.style.cssText=`position:fixed;left:0;top:0;display:flex;flex-direction:${row?'row':'column'};gap:${gap}px;width:${row?M:200}px;height:${row?200:M}px`;
  const add=(parent,el,props,css)=>{const e=document.createElement('div');e.style.cssText='box-sizing:border-box;'+css;el.append(e);nodes.push(Object.assign(layoutDefault(),props));layoutAppend(nodes,parent,nodes.length-1);els.push(e);return [nodes.length-1,e]};
  const leaf=(parent,el)=>{const w=R([10,40,90,140]),h=R([10,33,60,120]);add(parent,el,{naturalW:w,minW:w,naturalH:h,minH:h,wMode:FIXED,hMode:FIXED,w,h},`flex:none;width:${w}px;height:${h}px`)};
  for(let i=R([1,2,3,4]);i>0;i--){const kind=R(['flex_1','flex_1','flex_1','grow','plain','scroll']),inner=R([true,false]);const flex=kind==='flex_1'||kind==='scroll'?'1 1 0px':kind==='grow'?'2 0 auto':'0 0 auto';
   const [id,e]=add(0,d,{container:true,items:STRETCH,dir:inner?ROW:COL,grow:kind==='plain'?0:kind==='grow'?2:1,basisZero:kind==='flex_1'||kind==='scroll',scroll:kind==='scroll'?{offset:0,max:0}:null},`display:flex;flex-direction:${inner?'row':'column'};flex:${flex};${kind==='scroll'?'overflow:hidden;':''}`);
   for(let j=R([1,2]);j>0;j--)leaf(id,e)}
  for(let i=R([0,1,2]);i>0;i--){const w=R([40,90,300]),grow=R([true,false]);const [,e]=add(0,d,{naturalW:w,naturalH:20,shrinks:true,grow:grow?1:0,basisZero:grow},`flex:${grow?'1 1 0px':'0 1 auto'};overflow:hidden`);const t=document.createElement('div');t.style.cssText=`width:${w}px;height:20px`;e.append(t);if(!row)e.style.flexShrink=0,e.style.minHeight='min-content',nodes.at(-1).minH=20}
  document.body.append(d);layoutMeasure(nodes);layoutArrange(nodes,0,0,row?M:200,row?200:M);
  els.forEach((e,i)=>{const r=e.getBoundingClientRect(),l=nodes[i+1];n++;if([r.x-l.x,r.y-l.y,r.width-l.width,r.height-l.height].some(v=>Math.abs(v)>.1))bad++});d.remove()}return {bad,n}});
 ok('flex_1 and truncate match CSS flexbox ('+flex.n+' boxes)',flex.bad===0,flex);
 // editor: vim + completion
 await pick('Blank'); await p.click('#editor .CodeMirror-lines'); await p.keyboard.press('Escape'); await p.keyboard.type('gg'); await p.keyboard.type('o'); await p.keyboard.type('sw_label(ui, "Hi", sw_s.rou',{delay:5}); await p.waitForTimeout(150);
 ok('completion opens',!!(await p.$('.CodeMirror-hints'))); await p.keyboard.press('Enter'); await p.waitForTimeout(200); ok('completes into the group',await p.$$eval('.CodeMirror-hint',h=>h.map(x=>x.firstChild.textContent).includes('full')));
 await p.screenshot({path:S+'pg-4.png'});
 await p.keyboard.type('lg',{delay:30}); await p.keyboard.type(');'); await p.keyboard.press('Escape'); await p.waitForTimeout(100);
 ok('one Esc leaves insert',await p.evaluate(()=>!editor.state.vim.insertMode&&!document.querySelector('.CodeMirror-hints')));
 console.log('      line:',await p.evaluate(()=>editor.getLine(1)));
 await p.keyboard.type('u'); ok('vim undo',!(await p.evaluate(()=>editor.getValue())).includes('sw_s.rou'),await p.evaluate(()=>editor.getValue()));
 ok('undo is one step',(await p.evaluate(()=>editor.getValue()))===EX,await p.evaluate(()=>editor.getValue()));
 await p.keyboard.press('Control+r'); ok('vim redo',(await p.evaluate(()=>editor.getValue())).includes('sw_s.rounded.lg);')); await p.keyboard.type('jdd'); await p.keyboard.type('u'); ok('dd then u',(await p.evaluate(()=>editor.getValue())).includes('Hello')&&(await p.evaluate(()=>editor.getValue())).includes('rounded.lg);')); await p.waitForTimeout(200); await p.reload(); await p.waitForTimeout(400); ok('draft survives reload',(await p.evaluate(()=>editor.getValue())).includes('"Hi"')); await p.click('#reset'); ok('reset',!(await p.evaluate(()=>editor.getValue())).includes('"Hi"'));
 await p.uncheck('#vim'); await p.click('#editor .CodeMirror-lines'); await p.keyboard.press('Control+Home'); await p.keyboard.type('sw_labe',{delay:20}); await p.keyboard.press('Enter'); await p.keyboard.type('"Yo"',{delay:20}); ok('plain mode closes brackets',/^sw_label\(ui, "Yo"\)/.test(await p.evaluate(()=>editor.getLine(0))),await p.evaluate(()=>editor.getLine(0))); await p.click('#reset');
 for(const t of await p.$$eval('#theme option',o=>o.map(x=>x.value))) await p.selectOption('#theme',t);
 await p.selectOption('#theme','light'); await pick('Layout sampler'); await p.screenshot({path:S+'pg-5.png'});
 await p.setViewportSize({width:420,height:850}); await p.waitForTimeout(150); ok('no sideways scroll when narrow',await p.evaluate(()=>document.documentElement.scrollWidth<=innerWidth),await p.evaluate(()=>document.documentElement.scrollWidth));
 ok('no page errors',!errs.length,errs); console.log(fails,'failures'); await b.close(); process.exit(fails?1:0);
})().catch(e=>{console.error(e);process.exit(1)});
