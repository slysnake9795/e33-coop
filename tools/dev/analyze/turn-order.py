# usage: party.py ZIP DEST : unpack safely, print kicks, corrections and turn-order values per side
import zipfile,glob,json,sys,os
Z,D=sys.argv[1:3]; os.makedirs(D,exist_ok=True)
z=zipfile.ZipFile(Z)
for i in z.infolist():
    i.filename=i.filename.replace('\\','/'); assert '..' not in i.filename and not i.filename.startswith('/'); z.extract(i,D)
T={}
for st in('host','fixed'):
    g=glob.glob(f'{D}/{st}/e33coop-*.jsonl')
    if not g: print('no log',st); continue
    L=[]
    for l in open(g[0],encoding='utf-8',errors='replace'):
        try: L.append(json.loads(l))
        except: pass
    t0=next(e['ts'] for e in L if e['ev']=='coop_turn_begin'); print('#####',st,'log ends at',round(L[-1]['ts']-t0,1)); T[st]={}
    for e in L:
        d=e['data']; t=f"{e['ts']-t0:6.1f} t{e['turn']}"
        if e['ev']=='tr_turn':
            s=d['state']; T[st][e['turn']]=(d['actor'],{(k[0],p['spot']):round(p['initiative'],2) for k in('players','enemies') for p in s[k]})
            print(t,d['actor'][:26],'|',' '.join(f"{p['name'][3:7]}{p['spot']}:{p['hp']:.0f}/ap{p['ap']}/i{p['initiative']:.0f}{'D' if p['dead'] else ''}" for p in s['players']),'|',' '.join(f"{p['hp']:.0f}/i{p['initiative']:.0f}" for p in s['enemies']))
        elif e['ev'] in('tr_kick','coop_repair_party','coop_resync','coop_actor_mismatch','coop_repair_error','desync','coop_turn_wait_timeout','coop_defense_timeout','coop_turn_redirect','hash_mismatch') or 'timeout' in e['ev']: print('    ',t,e['ev'],json.dumps(d)[:900])
if len(T)==2:
    for t in sorted(set(T['host'])&set(T['fixed'])):
        a,b=T['host'][t],T['fixed'][t]; diff={k:(a[1].get(k),b[1].get(k)) for k in set(a[1])|set(b[1]) if a[1].get(k)!=b[1].get(k)}
        print('t',t,'actor','same' if a[0]==b[0] else ('DIFF',a[0],b[0]),'order','same' if not diff else diff)
