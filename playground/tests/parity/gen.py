# Random nested layouts, so parity doesn't rest on the examples alone.
import random,json
random.seed(7)
def styles(kind,depth):
    s=[]
    r=random.random
    if kind in('row','col','grid'):
        if r()<.5: s.append(f'sw_s.gap({random.choice([0,1,1.5,3])})')
        if r()<.5: s.append(f'sw_s.{random.choice(["p","px","py"])}({random.choice([1,2.5,4])})')
        if r()<.3: s.append(random.choice(['sw_s.items.center','sw_s.items.end']))
        if r()<.4: s.append('sw_s.justify.'+random.choice(['center','end','between']))
    if r()<.25: s.append(random.choice(['sw_s.grow(1)','sw_s.grow(2.5)','sw_s.flex_1']))
    if r()<.2: s.append('sw_s.w(%s)'%random.choice([10,23.5,60]))
    if r()<.15: s.append('sw_s.h(%s)'%random.choice([5,12,30]))
    if r()<.15: s.append('sw_s.w_full')
    if kind in('col','grid') and r()<.3: s+=['sw_s.overflow_y_auto']+random.choice([['sw_s.h(14)'],[],['sw_s.flex_1']])
    if kind=='label':
        if r()<.4: s.append(f'sw_s.text.px({random.choice([11,12,17,24])})')
        if r()<.3: s.append('sw_s.font.bold')
        if r()<.2: s.append('sw_s.p(1)')
        if r()<.4: s.append('sw_s.truncate')
    if kind=='btn' and r()<.4: s.append(random.choice(['sw_s.sm','sw_s.lg']))
    return ''.join(', '+x for x in s)
def node(d):
    k=random.choice(['row','col','row','col','grid','label','btn','spacer','space'] if d<4 else ['label','btn','spacer','space'])
    pad='    '*d
    way={'row':', sw_s.flex_row','col':'','grid':f', sw_s.grid_cols({random.randint(1,4)})'}
    if k in way: return f'{pad}sw_div(ui{way[k]}{styles(k,d)}) {{\n'+''.join(node(d+1) for _ in range(random.randint(0,4)))+pad+'}\n'
    if k=='spacer': return pad+'sw_spacer(ui);\n'
    if k=='space': return f'{pad}sw_space(ui, {random.randint(0,90)}, {random.randint(0,50)});\n'
    t=random.choice(['a','Hello','A longer line','héllo → ok',''])
    return f'{pad}sw_{k}(ui, "{t}"{styles(k,d)});\n'
out=[]
for i in range(40):
    body=''.join(node(1) for _ in range(4))
    size='' if i%2 else f'.width={random.randint(150,700)},.height={random.randint(100,500)},'
    out.append({'name':f'random {i}','code':f'static void draw(sw_ui *ui, void *data)\n{{\n{body}}}\nint main(void)\n{{\n    sw_app app = {{ .name = "r", {size} .draw = draw }};\n    return sw_run(&app);\n}}\n'})
import os; json.dump(out,open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'../../../.build/playground/parity/extra.json'),'w'))
