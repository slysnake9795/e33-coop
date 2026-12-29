# usage: fights-match.py FOLDER (already unpacked): for each fight, are seeds, random draws and hits identical on both sides?
import json,glob,collections,sys
S={}
for st in('host','fixed'):
    L=[]
    for l in open(glob.glob(f'{sys.argv[1]}/{st}/e33coop-*.jsonl')[0],encoding='utf-8',errors='replace'):
        try:L.append(json.loads(l))
        except:pass
    t0=L[0]['ts']; b=0; S[st]=collections.defaultdict(list); n=collections.Counter(e['ev'] for e in L)
    c=collections.Counter(e['data'].get('path') for e in L if e['ev']=='hook_registered')
    print('==',st,{k:n[k] for k in n if k in('hook_moved','hook_kept','hook_exception','coop_enemy_hooks_silent','desync','coop_draw_mismatch','coop_draw_count_diff','coop_draw_offturn','coop_resync')},'hooked twice:',sum(v>1 for v in c.values()))
    for e in L:
        d=e['data']
        if e['ev']=='coop_turn_begin': b=d['battle']
        if e['ev'] in('coop_engine_seed','coop_draw','coop_enemy_hit'): S[st][b].append((e['turn'],e['ev'],d.get('why') or d.get('stream') or [f['n'] for f in d['frames']][-1],d.get('spot'),d.get('rank'),d.get('value')))
        if e['ev']=='save_trace' or e['ev'].startswith('coop_reload') or e['ev']=='coop_map_load_end': print(f"  {e['ts']-t0:7.2f} {e['ev']} {json.dumps({k:v for k,v in d.items() if k not in('state','request')})[:160]}")
for b in sorted(S['host']):
    h,f=S['host'][b],S['fixed'][b]; print('fight',b,'identical' if h==f else 'DIFFERENT',len(h),len(f))
    if h!=f:
        i=next((i for i,(x,y) in enumerate(zip(h,f)) if x!=y),min(len(h),len(f))); print('  first difference:',h[i:i+2],f[i:i+2])
