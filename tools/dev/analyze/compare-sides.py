import json,glob,sys,collections
def load(f):
    o=[]
    for l in open(f,encoding='utf-8',errors='replace'):
        try:o.append(json.loads(l))
        except: pass
    return o
base=sys.argv[1]; full=len(sys.argv)>2; R={}
for st in('host','fixed'):
    L=load(glob.glob(f'{base}/{st}/e33coop-*.jsonl')[0]); t0=L[0]['ts']; E=collections.OrderedDict(); H=collections.OrderedDict(); A={}; R[st]=(E,H,A)
    print('=====',st,round(L[-1]['ts']-t0),'s',{k:v for k,v in collections.Counter(e['ev'] for e in L).items() if any(w in k for w in('wait_long','timeout','desync','resync','mismatch','repair','tr_death','stall','engine_seed','exception','hook_error','unsynced','middle'))})
    prev=None
    for e in L:
        d=e['data'] if isinstance(e.get('data'),dict) else {}; T=f"  {e['ts']-t0:6.1f} t{e['turn']}"
        if e['ev']=='coop_turn_begin':
            A[e['turn']]=(d['actor'][3:],d['actor_spot'],tuple(sorted(d['alive'])))
            if full: print(T,'TURN',d['actor'][3:45],d['actor_spot'],d['alive'],'' if prev is None else f"(+{e['ts']-prev:.1f})"); 
            prev=e['ts']
        elif e['ev']=='coop_enemy_hit':
            x=[q['n'] for q in d['frames'] if any(w in q['n'] for w in('Skill','Hit_','Effect_','Event')) and 'Uber' not in q['n']]
            E.setdefault(e['turn'],[]).append((x[-1] if x else '?',d['spot'],d['t_ms'],d['jumpable']))
        elif e['ev']=='coop_hero_hit': H.setdefault((e['turn'],d['hero']),[]).append(d['enemy'])
        elif full and e['ev']=='coop_enemy_state' and (d['fields']): print(T,'   state',d['enemy'][15:45],d['spot'],round(d['hp_pct'],1),'first' if d['first'] and st=='fixed' else {k:v for k,v in d['fields'].items() if '__' not in k and '~' not in k})
        elif e['ev']=='coop_resync': print(T,'   resync',[(y['u'][:30],y['f'],y['local'][:110],y['host'][:110]) for y in d['diff']],'fixed',d['fixed'],'left',d['remaining'][:3])
        elif e['ev'] in('coop_wait_long','coop_turn_dep_timeout','coop_turn_wait_timeout','desync','coop_skill_targets_mismatch','tr_death','coop_middle_hero','coop_unsynced_targeting','coop_repair_error','hook_exception','coop_actor_mismatch'): print(T,'  ',e['ev'],json.dumps(d)[:230])
h,c=R['host'],R['fixed']
for t in sorted(set(h[2])|set(c[2])):
    a=[x[:2] for x in h[0].get(t,[])]; b=[x[:2] for x in c[0].get(t,[])]
    print(t,'actor/alive',('same' if h[2].get(t)==c[2].get(t) else ('DIFF',h[2].get(t),c[2].get(t))),'| hits','same' if a==b else 'DIFF',a if a==b else (a,b), max([abs(x[2]-y[2]) for x,y in zip(h[0].get(t,[]),c[0].get(t,[]))] or [0]))
for k in sorted(set(h[1])|set(c[1])):
    if len(h[1].get(k,[]))>1 or h[1].get(k)!=c[1].get(k): print('hero hits',k,h[1].get(k),c[1].get(k))
