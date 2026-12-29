import os,re,sys
S=os.environ['LAB']+'/'
for g in sys.argv[1:]:
    r=[]; x=''
    for l in open(S+f'recd/{g}/log.txt',errors='replace'):
        m=re.match(r'SAT (\d+): (\d+) ms.*?\), (\d+) drawn.*clock (\d+)',l)
        if m: r.append(tuple(map(int,m.groups())))
        if re.search('lost|xception|ASSERT',l): x+=l[:80]
    if not r: print(g,'nothing',x); continue
    r=r[1:]; f=1000 if min(a[1] for a in r)<1100 and sorted(a[1] for a in r)[len(r)//2]<1130 else 1200
    p=[100*f/a[1] for a in r]; q=sorted(p)
    print('%-6s %3d s, median %3d %%, >=97%%: %2d %% of time, worst tenth %3d %%, drawn %2d, clock %3d  %s'%(g,len(r),min(100,q[len(q)//2]),100*sum(v>=97 for v in p)/len(p),q[len(q)//10],sum(a[2] for a in r)/len(r),sum(a[3] for a in r)/len(r),x))
    print('   ',' '.join('%d'%a[1] for a in r))
