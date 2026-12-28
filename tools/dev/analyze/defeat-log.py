import zipfile,glob,json,sys,os
Z,D=sys.argv[1:3]; os.makedirs(D,exist_ok=True)
z=zipfile.ZipFile(Z)
for i in z.infolist():
    i.filename=i.filename.replace('\\','/'); assert '..' not in i.filename and not i.filename.startswith('/'); z.extract(i,D)
for st in('host','fixed'):
    for g in glob.glob(f'{D}/{st}/e33coop-*.jsonl'):
        L=[]
        for l in open(g,encoding='utf-8',errors='replace'):
            try: L.append(json.loads(l))
            except: pass
        t0=L[0]['ts']; print('#####',D[-2:],st,'len',round(L[-1]['ts']-t0))
        for e in L:
            v=e['ev']; d=e['data']
            if v.startswith(('tr_defeat','coop_defeat','tr_step','tr_battle','tr_result','tr_phase','tr_death','tr_error','session','coop_battle_','coop_session','coop_peer','peer','link','net_','map','coop_map','coop_end','tr_explore','tr_kick','coop_repair_party','coop_retry','save_')) or v in('coop_turn_begin','back_to_title','desync','coop_bye'):
                if v in('net_send','net_recv') and not any(k in json.dumps(d) for k in('DefeatChoice','BattleEnd','BattleStart','MapChange','Bye','SaveOffer','ResyncRequest','JoinWait')): continue
                if v=='coop_defeat_trace' and d.get('fn') in('x',): continue
                print(f"{e['ts']-t0:6.1f} t{e['turn']} {v} {json.dumps(d,ensure_ascii=False)[:260]}")
    for g in glob.glob(f'{D}/{st}/result.json'):
        r=json.load(open(g)); print('RESULT',r['status'],r['reason'],[ (c['name'],c['expected'],c['actual']) for c in r['checks'] if not c['ok']],r['errors'])
    for g in glob.glob(f'{D}/{st}/fakepeer.jsonl'):
        T=open(g,encoding='utf-8',errors='replace').read().splitlines(); print('FAKE last',*[t[:300] for t in T[-4:]],sep='\n   ')
