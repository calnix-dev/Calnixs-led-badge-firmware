"""Several badges running the real, compiled code for radio sync, each with its own clock, in an imitation of the radio.

    python tests/emu_sync.py build/b1144c/badgemagic-ch582 [test...]
"""
import sys, heapq, random, struct
WANT=sys.argv[2:]
from emu_store import *
HZ=60_000_000; TICK=625e-6; AIR=33*8e-6-24e-6; ANI=1
class Badge(Chip):
    def __init__(s,air,name,on_at=0.,ppm=0.,slow=0.,frames=(1320,),cnt0=0):
        super().__init__(); s.air,s.name,s.on_at,s.ppm,s.slow,s.cnt0=air,name,on_at,ppm,slow,cnt0; u=s.u
        s.timers={}; s.sets=[]; s.nr=0; s.rx_since=None; s.busy=0; s.radio=[]; s.alive=True; s.txp=None; s.log=[]; s.txerr=0; s.handlers={}; s.power=[]
        h,_=payload(frames,mask=(1<<len(frames))-1); s.u.mem_write(START,h)
        for f in ('tmos_start_task','tmos_set_event','tmos_stop_task','TMOS_ProcessEventRegister','RF_RoleInit','RF_Config','RF_Rx','RF_Tx','RF_Shut','LL_SetTxPowerLevel','RTC_GetCycle32k'):
            u.hook_add(UC_HOOK_CODE,s.stub,f,begin=sym[f],end=sym[f]+1)
    def flash(s,u,a,n,_):
        if s.a(0)!=6: return super().flash(u,a,n,_)
        u.mem_write(s.a(2),bytes([s.name,2,3,4,5,6])); u.reg_write(UC_RISCV_REG_A0,0); u.reg_write(UC_RISCV_REG_PC,u.reg_read(UC_RISCV_REG_RA))  # its address
    def a(s,k): return s.u.reg_read((UC_RISCV_REG_A0,UC_RISCV_REG_A1,UC_RISCV_REG_A2,UC_RISCV_REG_A3)[k])
    def stub(s,u,at,n,f):
        r=0; a=[s.a(k) for k in range(4)]
        if f=='tmos_start_task': s.arm(a[0]&255,a[1]&0xffff,a[2])
        elif f=='tmos_set_event': s.arm(a[0]&255,a[1]&0xffff,0)
        elif f=='tmos_stop_task': s.timers.pop((a[0]&255,a[1]&0xffff),None)
        elif f=='TMOS_ProcessEventRegister': s.nr+=1; r=s.nr; s.handlers[r]=a[0]
        elif f=='RF_Config': c=bytes(u.mem_read(a[0],32)); s.cfg=c; s.cb=struct.unpack('<I',c[16:20])[0]
        elif f=='RF_Rx':
            if s.rx_since is not None: s.err='RF_Rx while receiving'
            s.rx_since=s.air.t
        elif f=='RF_Shut': s.rx_since=None
        elif f=='RF_Tx':
            if s.rx_since is not None: s.err='RF_Tx while receiving'
            d=bytes(u.mem_read(a[0],a[1]&255)); s.air.send(s,d)
        elif f=='LL_SetTxPowerLevel': s.power.append(a[0]&255)
        if s.err: u.emu_stop(); return
        u.reg_write(UC_RISCV_REG_A0,r); u.reg_write(UC_RISCV_REG_PC,u.reg_read(UC_RISCV_REG_RA))
    def arm(s,task,ev,ticks):  # the real one fires somewhere within its last tick, and its oscillator is a bit off
        s.seq=getattr(s,'seq',0)+1; s.timers[task,ev]=s.seq; dt=0 if ticks==0 else max(0,(ticks-s.air.rng.random())*TICK*(1+s.slow)); s.air.at(s.air.t+dt,('task',s,task,ev,s.seq))
    def cnt(s,t): return s.cnt0+int((t-s.on_at)*HZ*(1+s.ppm*1e-6))
    def run(s,f,*x): s.u.mem_write(0xE000F008,struct.pack('<Q',s.cnt(s.air.t))); return s.call(f,*x)
    def addr(s,a,*x):
        sym['_tmp']=a; return s.run('_tmp',*x)
    def boot(s): s.call('bmlist_init',176); s.call('load_bmlist'); s.run('sync_init'); s.u.mem_write(sym['common_taskid'],b'\x63'); s.arm(99,ANI,1)
    def frame(s):
        b=s.call('bmlist_current')&0xffffffff; w,=struct.unpack('<i',s.u.mem_read(b+12,4)); n,=struct.unpack('<I',s.u.mem_read(b+44,4)); f=w//144; return (n-1)%f
    def report(s): s.run('sync_report',0x2000af00); v=struct.unpack('<14I',s.u.mem_read(0x2000af00,56)); return dict(zip('flags sent heard same broken jumps last most rssi round lo hi show size'.split(),v))|{'age':(v[10]|v[11]<<32)/HZ}
class Air:
    def __init__(s,loss=.2,seed=1,noise=0): s.t=0.; s.q=[]; s.n=0; s.loss=loss; s.rng=random.Random(seed); s.on=[]; s.busy_until=0; s.noise=noise; s.sent=0; s.collide=0; s.b=[]; s.last=None
    def at(s,t,what): s.n+=1; heapq.heappush(s.q,(t,s.n,what))
    def add(s,b): s.b.append(b); s.at(b.on_at,('boot',b)); return b
    def send(s,b,d):
        start=s.t+s.rng.uniform(80e-6,150e-6); end=start+AIR; s.sent+=1; p={'from':b,'d':d,'s':start,'e':end,'bad':False}
        for o in s.on:
            if o['e']>start and o['s']<end: o['bad']=p['bad']=True; s.collide+=1
        s.on=[o for o in s.on if o['e']>s.t]+[p]; b.busy=max(b.busy,end); s.at(end,('sent',b)); s.at(end,('land',p))
    def give(s,b,sta,bad,d,t): s.at(max(t,b.busy),('cb',b,sta,bad,d))
    def run(s,until,each=None,every=1/60):
        nxt=s.t
        while s.q and s.q[0][0]<=until:
            t,_,w=heapq.heappop(s.q); 
            while each and nxt<t: s.t=max(s.t,nxt); each(nxt); nxt+=every
            s.t=t; k,b=w[0],w[1]
            if k=='land':
                for r in s.b:
                    if r is b['from'] or not r.alive or r.rx_since is None or r.rx_since>b['s'] or s.rng.random()<s.loss: continue
                    r.rx_since=None  # one packet, then idle
                    s.give(r,3,int(b['bad']),b['d'],t)
                continue
            if not b.alive: continue
            if b.busy>t+1e-9: s.at(b.busy,w); continue
            if k=='boot': b.boot()
            elif k=='sent': b.addr(b.cb,1,0,0)
            elif k=='cb':
                b.u.mem_write(0x2000ae00,bytes([200,len(w[4])])+w[4]); b.addr(b.cb,w[2],w[3],0x2000ae00)
            elif k=='task':
                _,_,task,ev,seq=w
                if b.timers.get((task,ev))!=seq: continue
                del b.timers[task,ev]
                if task==99:
                    was=b.log[-1][1] if b.log else -1; b.run('common_tasks',99,ANI); f=b.frame()
                    if f!=was: b.busy=t+s.rng.uniform(.002,.004)
                    b.log.append((t,f))
                else: b.addr(b.handlers[task],task,ev)
            elif k=='tap': b.run('bm_transition')
        s.t=until
def spread(v,mod=1320): return max(min((a-b)%mod,(b-a)%mod) for a in v for b in v)
def shown(b,t):
    f=None
    for x,y in reversed(b.log):
        if x<=t: return y
def worst(bs,a,z,step=.0031): 
    """how many pictures apart at most, and for how much of the time apart at all"""
    ps=[[0,b.log] for b in bs]; w=0; off=n=0; t=a
    while t<z:
        v=[]
        for p in ps:
            while p[0]+1<len(p[1]) and p[1][p[0]+1][0]<=t: p[0]+=1
            v.append(p[1][p[0]][1])
        d=spread(v); w=max(w,d); off+=d>0; n+=1; t+=step
    return w,off/n
ok=True
def check(name,good,info=''):
    global ok; ok&=bool(good); print('ok  ' if good else 'FAIL',name,'  ',info,flush=True)
def five(loss,seed,**k):
    a=Air(loss,seed); return a,[a.add(Badge(a,i+1,on,ppm,slow,cnt0=c)) for i,(on,ppm,slow,c) in enumerate(((0,-20,.01,0),(1.3,15,-.01,2**32-HZ*9),(2.9,-5,.004,2**33-HZ*4),(4.1,20,0,12345),(7,0,-.006,2**32-HZ*30)))]
def t_five():
    for loss,seed in ((.1,1),(.5,2)):
        a,b=five(loss,seed); a.run(9); a.run(40); w,o=worst(b,8.5,40); ages=[x.report() for x in b]
        check(f'five badges, one after the other, {loss:.0%} lost',w<=1 and o<.35 and max(r['age'] for r in ages)-min(r['age'] for r in ages)<.004,f"at most {w} picture apart, {o:.0%} of the time; clocks within {1e3*(max(r['age'] for r in ages)-min(r['age'] for r in ages)):.2f} ms; collisions {a.collide} of {a.sent}")
        true=40-1*TICK; run=max(r['age'] for r in ages)
        check('  nobody runs ahead',run<true*(1+21e-6)+.001 and run>true-.01,f'{(run-true)*1e3:+.2f} ms after 40 s')
        gaps=[y2-y for x in b for (t1,y),(t2,y2) in zip(x.log,x.log[1:]) if t1>9 and y2!=y and y2>y]; check('  no picture shown backwards, few skipped',sum(g>1 for g in gaps)<len(gaps)*.01,f'{sum(g>1 for g in gaps)} of {len(gaps)} skipped')
def t_tap():
    a,b=five(.2,3); a.run(12)
    for who,when in ((3,12.),(0,17.),(4,23.)):
        a.at(when,('tap',b[who])); a.run(when+.02); a.run(when+4)
        first=[next(t for t,f in x.log if t>when and f<30) for x in b]; w,o=worst(b,max(first)+.02,when+4)
        check(f'badge {who+1} pressed: all start over',max(first)-when<.25 and w<=1,f'the last one after {(max(first)-when)*1e3:.0f} ms, then {w} apart at most, rounds {[x.report()["round"] for x in b]}')
def t_back():
    a,b=five(.2,4); a.run(10); a.at(10,('tap',b[1])); a.run(12); b[2].alive=False; a.run(15); n=Badge(a,9,15.,-20); a.b.remove(b[2]); a.add(n); a.run(20); l=[b[0],b[1],n,b[3],b[4]]
    j=next(t for t,f in n.log if abs(f-shown(b[0],t))<=1); w,o=worst(l,j+.05,20); check('a badge turned off and on again joins',j<16 and w<=1,f'{(j-15)*1e3:.0f} ms after it began, then {w} apart at most')
def t_other():
    a,b=five(.1,5); o=a.add(Badge(a,8,0.5,0,frames=(1260,))); m=a.add(Badge(a,7,0,0,frames=(120,90))); a.run(12); r=o.report(); check('another show is left alone',r['jumps']==0 and r['same']==0 and r['heard']>20 and abs(r['age']-(11.5))<.01,f"heard {r['heard']}, followed {r['jumps']}")
    f=[x[1] for x in m.log]; check('two animations in one file: no radio, plays as before',m.report()['flags']&5==0 and m.report()['sent']==0 and set(range(90))<=set(f) and 119 in f)
def t_stop():
    a,b=five(.1,6); a.run(9); x=b[1]; 
    x.run('handle_before_rx'); a.run(9.1); s=a.sent; before=x.report()['sent']; x.timers.pop((99,ANI),None); a.run(11); r=x.report(); check('an upload turns the radio off',r['sent']==before and r['flags']&5==0 and x.rx_since is None and x.power[-1]==0x3d,f'power {x.power}')
    x.arm(99,ANI,1); a.run(13); w,o=worst(b,12,13); check('and back on afterwards',w<=1 and x.report()['flags']&5==5 and x.power[-1]==0x0d,f'{w} apart')
    x.run('sync_enable',0); a.run(13.2); n=x.report(); a.run(15); check('turned off for comparing, it plays on alone',x.report()['sent']==n['sent'] and x.rx_since is None and x.log[-1][0]>14.9); x.run('sync_enable',1); a.run(16); check('and turned on again',x.report()['sent']>n['sent'])
def t_junk():
    a,b=five(.1,7); a.run(9); x=b[0]; good=bytearray(struct.pack('<4sHBBHHII',b'CNX1',1320,9,0,0,0,0xffffffff,3)); j=x.report()['jumps']; r=random.Random(3)
    for k in range(400):
        d=bytearray(good); how=k%5
        if how==0: d=d[:r.randrange(20)]
        elif how==1: d+=bytes(r.randrange(1,200))
        elif how==2: d[r.randrange(4)]^=1<<r.randrange(8)
        elif how==3: d[18]=r.randrange(1,256)  # an age of centuries
        else: d=bytearray(r.randbytes(20))
        x.u.mem_write(0x2000ac00,bytes([200,len(d)])+bytes(d)); x.addr(x.cb,3,0,0x2000ac00)
    x.u.mem_write(0x2000ac00,bytes([200,20])+good); x.addr(x.cb,3,1,0x2000ac00); check('garbage and broken packets are ignored',x.report()['jumps']==j,f'broken {x.report()["broken"]}')
    before=x.report()['round']; p=struct.pack('<4sHBBHHII',b'CNX1',1320,9,0,0,40000,5,0); x.addr(x.cb,3,0,0); check('no data is ignored',x.report()['jumps']==j)
    check('radio settings',x.cfg[0]==0 and x.cfg[1]==36 and struct.unpack('<I',x.cfg[8:12])[0]==0x5B9A3C72 and struct.unpack('<I',x.cfg[12:16])[0]==0x555555 and x.report()['size']==20,x.cfg.hex())
def t_wrap():
    a,b=five(.1,8); a.run(9)
    for x in b: 
        d=struct.pack('<4sHBBHHII',b'CNX1',1320,9,0,0,32000,HZ,0); x.u.mem_write(0x2000ac00,bytes([200,20])+d); x.addr(x.cb,3,0,0x2000ac00)
        d=struct.pack('<4sHBBHHII',b'CNX1',1320,9,0,0,64000,HZ,0); x.u.mem_write(0x2000ac00,bytes([200,20])+d); x.addr(x.cb,3,0,0x2000ac00)
        d=struct.pack('<4sHBBHHII',b'CNX1',1320,9,0,0,65535,HZ,0); x.u.mem_write(0x2000ac00,bytes([200,20])+d); x.addr(x.cb,3,0,0x2000ac00)
    a.at(9.5,('tap',b[2])); a.run(12); check('the round number wraps around',{x.report()['round'] for x in b}=={0} and worst(b,10,12)[0]<=1,[x.report()['round'] for x in b])
if __name__=='__main__':
    for f in [f for n,f in list(globals().items()) if n.startswith('t_') and (not WANT or n[2:] in WANT)]:
        try: f()
        except Bad as e: check(f.__name__,False,e)
    print('ALL OK' if ok else 'NOT OK'); sys.exit(not ok)
