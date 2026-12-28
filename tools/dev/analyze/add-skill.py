# Adds one skill to a hero's UnlockedSkills / EquippedSkills in a Clair Obscur save (GVAS). Everything else is kept byte for byte.
import struct,sys
src,dst,hero,skill=sys.argv[1:5]
b=open(src,'rb').read(); assert b[:4]==b'GVAS'
def fs(o):
    n=struct.unpack_from('<i',b,o)[0]; assert 0<n<4096,(o,n); s=b[o+4:o+4+n]; assert s[-1]==0; return s[:-1].decode('ascii'),o+4+n
def mk(s): e=s.encode()+b'\0'; return struct.pack('<i',len(e))+e
def one(p,a=0,z=None):
    i=b.find(p,a,z if z else len(b)); assert i>=0,p; return i
c=one(mk('CharactersCollection')); _,o=fs(c)
def typ(o):   # type name tree: name + count + that many children
    n,o=fs(o); k=struct.unpack_from('<i',b,o)[0]; assert 0<=k<8,(n,k); o+=4; kids=[]
    for _ in range(k): x,o=typ(o); kids.append(x)
    return (n,kids),o
tree,o=typ(o); assert tree[0]=='MapProperty',tree
mapsize_at=o; size=struct.unpack_from('<i',b,o)[0]; start=o+5; end=start+size
print('map',tree,'size',size,'next property after it:',fs(end)[0])
edits=[]; h=start
while True:
    h=one(b'CharacterHardcodedName_36_',h,end); q=one(b'NameProperty\0',h,end)+13; assert struct.unpack_from('<i',b,q)[0]==0
    nm,_=fs(q+4+4+1); print('hero',nm)
    if nm==hero: break
    h=q
stop=b.find(b'CharacterHardcodedName_36_',h+10,end); stop=stop if stop>0 else end
for arr in ('UnlockedSkills_','EquippedSkills_'):
    a=one(arr.encode(),h,stop); q=one(b'ArrayProperty\0',a,stop)+14; assert struct.unpack_from('<i',b,q)[0]==1
    it,q=fs(q+4); assert it=='NameProperty' and struct.unpack_from('<i',b,q)[0]==0; q+=4
    sz=struct.unpack_from('<i',b,q)[0]; p=q+5; n=struct.unpack_from('<i',b,p)[0]; o=p+4; names=[]
    for _ in range(n): s,o=fs(o); names.append(s)
    assert o==p+sz,(o,p+sz); print(arr,names)
    if skill in names: continue
    edits+=[(q,struct.pack('<i',sz+len(mk(skill))),4),(p,struct.pack('<i',n+1),4),(o,mk(skill),0)]
if not edits: print('nothing to do'); open(dst,'wb').write(b); sys.exit()
grow=sum(len(d)-r for _,d,r in edits); edits.append((mapsize_at,struct.pack('<i',size+grow),4))
out=bytearray(b)
for at,d,r in sorted(edits,reverse=True): out[at:at+r]=d
open(dst,'wb').write(out); print('added',grow,'bytes')
