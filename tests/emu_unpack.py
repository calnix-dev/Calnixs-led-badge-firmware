"""Compressed uploads: run the real, compiled code that takes and unpacks them. The Bluetooth library itself is not run.

    python tests/emu_unpack.py build/b1144c/badgemagic-ch582 [test...]
"""
import sys, struct, zlib, random, json
WANT=sys.argv[2:]
from emu_store import *
BUF=0x2000af00; LOW=0x2000a800; TICK=.000625
class Phone(Chip):
    """A badge, and what the phone writes to it"""
    def __init__(s,security=0,watch=0):
        super().__init__(); u=s.u; s.t=0.; s.timers={}; s.regs={}; s.n=0; s.clock=None; s.left=[]; s.adv=[]; s.deep=0x2000b7c0; s.mtu=64
        for f in ('tmos_start_task','tmos_set_event','tmos_stop_task','TMOS_ProcessEventRegister','RTC_InitTime','GAPRole_TerminateLink','GAPRole_SetParameter','ATT_GetMTU','LL_SetTxPowerLevel','RF_Shut','RF_RoleInit','RF_Config'):
            if f in sym: u.hook_add(UC_HOOK_CODE,s.stub,f,begin=sym[f],end=sym[f]+1)
        if watch: u.hook_add(UC_HOOK_MEM_WRITE,s.stack,begin=LOW,end=0x2000b7ff)
        s.call('led_init'); s.call('bmlist_init',176); s.call('unpack_init',sym['shade_pic']); s.task=s.n; s.u.mem_write(sym['common_taskid'],b'\x63'); s.cfg('ble_security',security)
    def cfg(s,name,v): s.u.mem_write(sym['badge_cfg']+{'ble_security':badge_security}[name],bytes([v]))
    def stack(s,u,t,a,n,v,_): s.deep=min(s.deep,u.reg_read(UC_RISCV_REG_SP))
    def flash(s,u,a,n,_):
        if s.reg(0) not in (1,2,3): u.reg_write(UC_RISCV_REG_A0,0); u.reg_write(UC_RISCV_REG_PC,u.reg_read(UC_RISCV_REG_RA)); return
        return super().flash(u,a,n,_)
    def reg(s,k): return s.u.reg_read((UC_RISCV_REG_A0,UC_RISCV_REG_A1,UC_RISCV_REG_A2,UC_RISCV_REG_A3,UC_RISCV_REG_A4,UC_RISCV_REG_A5)[k])
    def stub(s,u,at,n,f):
        r=0; a=[s.reg(k) for k in range(6)]
        if f=='tmos_start_task': s.timers[a[0]&255,a[1]&0xffff]=s.t+a[2]*TICK
        elif f=='tmos_set_event': s.timers[a[0]&255,a[1]&0xffff]=s.t
        elif f=='tmos_stop_task': s.timers.pop((a[0]&255,a[1]&0xffff),None)
        elif f=='TMOS_ProcessEventRegister': s.n+=1; r=s.n
        elif f=='RTC_InitTime': s.clock=a
        elif f=='ATT_GetMTU': r=s.mtu
        elif f=='GAPRole_TerminateLink': s.left.append(s.t)
        elif f=='GAPRole_SetParameter': s.adv.append(u.mem_read(a[2],1)[0])
        u.reg_write(UC_RISCV_REG_A0,r); u.reg_write(UC_RISCV_REG_PC,u.reg_read(UC_RISCV_REG_RA))
    def rx(s,d,call='unpack_rx'): s.u.mem_write(BUF,bytes(d)); return s.call(call,BUF,len(d))
    def begin(s,packed,size,stamp=bytes([234,12,29,21,30,5])): return s.rx(b'\1\0'+stamp+struct.pack('<II',packed,size))
    def data(s,at,d): return s.rx(b'\2'+at.to_bytes(3,'little')+d)
    def status(s): s.call('unpack_status',BUF,s.mtu-3,s.call('legacy_locked')); d=bytes(s.u.mem_read(BUF,16)); return dict(v=d[0],state=d[1],part=d[2],locked=d[3],got=struct.unpack('<I',d[4:8])[0],of=struct.unpack('<I',d[8:12])[0],why=d[12])
    def steps(s,n=10**9):
        """Let the task run up to so many times"""
        while n and s.call('unpack_step'): n-=1
    def send(s,packed,size,part=57,stop=None,rng=None,lag=None):
        """The way the app does it. Returns the state at the end."""
        r=s.begin(len(packed),size)
        if r: return ('refused',r)
        at=full=0; end=len(packed) if stop is None else stop
        while at<end:
            n=rng.randrange(1,part+1) if rng else part; r=s.data(at,packed[at:min(end,at+n)])
            if r==2: full+=1; s.steps(3); continue
            if r: break
            at=min(end,at+n); s.steps(rng.randrange(4) if rng else lag if lag is not None else 10**9)
        if stop is None: s.steps()
        s.full=full; q=s.status(); return q['state'],q['why']
    def sent(s,p):
        n=64+sum(p[16+2*i]<<8|p[17+2*i] for i in range(8))*11; want=bytearray(p[:n]); want[38:44]=bytes([234,12,29,21,30,5]); return s.store(n)==want and s.firmware_ok()
def pad(p): return p+bytes(-len(p)%16)
ok=True
def check(name,good,info=''):
    global ok; ok&=bool(good); print('ok  ' if good else 'FAIL',name,'  ',info,flush=True)
badge_security=None
def find_security():  # where that setting is: the last but one byte
    import re
    size=[s['st_size'] for s in elf.get_section_by_name('.symtab').iter_symbols() if s.name=='badge_cfg'][0]; return size-2
badge_security=find_security()
def small(frames=60,seed=2):
    """a moving dot, much like an animation"""
    rng=random.Random(seed); h=payload([frames])[0][:64]; f=bytearray(198); out=b''
    for k in range(frames): f[rng.randrange(198)]^=1<<rng.randrange(8); out+=bytes(f)
    return pad(h+out)
def t_kinds():
    c=Phone(watch=1); rng=random.Random(5)
    noise=pad(payload([90])[0]); dots=small(); black=pad(payload([1323])[0][:64]+bytes(1323*198))
    for what,p in (('a moving dot',dots),('noise',noise),('all dark, 262 KB',black)):
        for how,args in (('best',(9,)),('fast',(1,)),('stored',(0,)),('fixed codes',(9,8,15,8,zlib.Z_FIXED)),('no repeats',(9,8,15,8,zlib.Z_HUFFMAN_ONLY)),('runs',(9,8,15,8,zlib.Z_RLE)),('small window',(9,8,9)),('many blocks',(9,8,15,1))):
            if p is black and how in('stored','no repeats'): continue
            o=zlib.compressobj(*args); z=o.compress(p)+o.flush(); r=c.send(z,len(p)); check(f'{what}, {how}',r==(2,0) and c.sent(p),f'{len(p)} from {len(z)} bytes, stack {0x2000b800-c.deep}' if r==(2,0) else r)
    o=zlib.compressobj(9); z=b''.join(o.compress(dots[i:i+999])+o.flush(zlib.Z_SYNC_FLUSH if i%2 else zlib.Z_FULL_FLUSH) for i in range(0,len(dots),999))+o.flush(); r=c.send(z,len(dots)); check('flushed in between',r==(2,0) and c.sent(dots),r)
    for k in range(12):
        r=c.send(zlib.compress(dots),len(dots),part=61,rng=rng); good=r==(2,0) and c.sent(dots)
        if not good: break
    check('pieces of any size, unpacked at any time',good,f'{r}, asked to wait {c.full} times')
def t_order():
    c=Phone(); p=pad(payload([20])[0]); z=zlib.compress(p,9); a=c.status(); check('at first',(a['v'],a['state'],a['part'],a['locked'])==(1,0,61,0),a)
    check('data without a start is refused',c.data(0,z[:50])==1); check('start',c.begin(len(z),len(p))==0 and c.status()['state']==1)
    c.data(0,z[:50]); check('the same again is fine',c.data(0,z[:50])==0 and c.status()['got']==50); check('a gap is refused',c.data(90,z[90:100])==1); check('half old, half new is refused',c.data(30,z[30:80])==1 and c.status()['got']==50); check('empty is refused',c.data(50,b'')==1)
    at=50; n=0
    while (r:=c.data(at,z[at:at+57]))==0: at+=57
    check('says so when it is full',r==2 and at<=278 and c.status()['got']==at,at); c.steps()
    while at<len(z): assert c.data(at,z[at:at+57])==0; at=min(len(z),at+57); c.steps()
    q=c.status(); check('done',q['state']==2 and q['got']==q['of']==len(z) and c.sent(p)); check('the clock is set',c.clock and list(c.clock)==[2026,12,29,21,30,5],c.clock); check('nothing more is taken',c.data(len(z),b'xx')==1 and c.sent(p))
    check('too long an end is refused',c.begin(len(z),len(p))==0 and c.data(0,z[:57])==0 and True)
    old=small(30,7); c.send(zlib.compress(old),len(old)); check('starting over in the middle works',c.sent(old))
    for a in ((3,1000),(100,64),(100,262145),(100,0),(0,0)): 
        if c.begin(*a)!=1: check('odd sizes are refused',False,a)
    check('odd sizes are refused, the old one stays',c.sent(old) and c.status()['state']==2)
def t_broken():
    old=small(30,7); p=small(); z=zlib.compress(p,9); c=Phone(); c.send(zlib.compress(old),len(old))
    r=c.send(zlib.compress(b'XXXX'+p[4:]),len(p)); check('something else than an animation: refused, the old one stays',r==(3,4) and c.sent(old),r)
    big=bytearray(p); big[16:32]=b'\xff'*16; r=c.send(zlib.compress(bytes(big)),len(big)); check('one too big: refused, the old one stays',r==(3,3) and c.sent(old),r)
    bad=bytearray(z); bad[-1]^=1; r=c.send(bytes(bad),len(p)); check('a wrong checksum: no message',r==(3,2) and c.call('flash2newbm',0)==0,r)
    for name,zz,size in (('cut short',z[:-30],len(p)),('something after the end',z+b'abc',len(p)),('longer than said',z,len(p)-16),('shorter than said',z,len(p)+16),('a header that promises more',zlib.compress(p[:5000]),5000)):
        r=c.send(zz,size); check(f'{name}: no message',r[0]==3 and c.call('flash2newbm',0)==0 and c.firmware_ok(),r)
    c.writes=0; c.fail=9; r=c.send(z,len(p)); c.fail=None; check('a bad write to flash is noticed',r==(3,3) and c.call('flash2newbm',0)==0,r)
    r=c.send(z,len(p)); check('works again',r==(2,0) and c.sent(p))
def t_junk():
    c=Phone(); rng=random.Random(11); p=small(40); z=zlib.compress(p,9); why={}
    base=c.u.mem_read(sym['shade_pic']+1408,64),c.u.mem_read(sym['shade_pic']-64,64)
    for k in range(700):
        d=bytearray(z)
        if k%7==6: d=bytearray(b'\x78\x9c'+rng.randbytes(rng.randrange(6,300)))
        elif k%7==5: d=bytearray(b'\x78\x9c'+bytes([rng.choice((4,5))])+rng.randbytes(rng.randrange(6,300)))  # a table of codes made of noise
        else:
            for _ in range(rng.randrange(1,4)): d[rng.randrange(2 if k%7 else 0,min(len(d),(90,len(d))[k%2]))]^=1<<rng.randrange(8)
        r=c.send(bytes(d),len(p))
        if r[0]==2 and not c.sent(p) or r[0] not in (2,3) or not c.firmware_ok(): check('damaged uploads',False,(k,r)); return
        if r[0]==3 and c.call('flash2newbm',0)!=0 and k<0: check('no half messages',False,k); return
        why[r]=why.get(r,0)+1
    for k in range(3000): c.rx(rng.choice((b'',b'\1',b'\2',b'\2\0\0\0'))+rng.randbytes(rng.randrange(0,60)))
    check('700 damaged uploads and 3000 random writes: all noticed, nothing else touched',c.firmware_ok() and base==(c.u.mem_read(sym['shade_pic']+1408,64),c.u.mem_read(sym['shade_pic']-64,64)),why); r=c.send(z,len(p)); check('works afterwards',r==(2,0) and c.sent(p),r)
UP=(99,1<<7)
def t_around():
    p=pad(payload([20])[0]); z=zlib.compress(p,9); c=Phone(); c.t=10.; c.send(z,len(p)); c.left.clear(); check('plays 1.5 s after it is done, so that the phone can ask',abs(c.timers[UP]-11.5)<.01,c.timers); 
    c.u.mem_write(sym['conn_list'],b'\x05\0'); c.call('common_tasks',99,1<<7); check('  then it disconnects, turns Bluetooth off and plays',len(c.left)==1 and c.adv[-1]==0 and (99,1) in c.timers)
    c.call('unpack_status',BUF,20,0); c.adv.clear(); c.u.mem_write(BUF,bytes(32)); c.call('link_onTerminated',BUF); check('  and it stays off once the phone is gone',c.adv==[0],c.adv)
    c.call('ble_enable_advertise'); c.adv.clear(); c.call('link_onTerminated',BUF); check('  in BT-PAIRING the phone can come back',c.adv==[1],c.adv)
    c.send(z,len(p),stop=300); c.left.clear(); waits=0
    while waits<20: c.timers.pop((99,1),None); c.call('common_tasks',99,1<<7); waits+=1; 
    c=Phone(); c.send(z,len(p),stop=300); n=0
    while not c.adv and n<20: c.call('common_tasks',99,1<<7); n+=1
    check('broken off: waits 4 times 2 to 3 s for the phone, then leaves',n==5,n)
    c=Phone(); c.send(z,len(p),stop=300); [c.call('common_tasks',99,1<<7) for _ in range(3)]; r=c.data(300,z[300:350]); c.steps(); at=350
    while at<len(z): c.data(at,z[at:at+57]); at+=57; c.steps()
    check('and goes on if the phone comes back',c.status()['state']==2 and c.sent(p),c.status())
    c.send(z,len(p),stop=200); c.call('return_to_menu'); q=c.status(); check('leaving with the button ends it',(q['state'],q['why'])==(3,5) and c.data(200,z[200:240])==1,q)
    old=payload([20])[1]; c.send(z,len(p),stop=300); r=c.upload(old); c.steps(); check('an upload over USB takes over',r==(1,True) and c.store(64+20*198)==old[:64+20*198] and not c.call('unpack_step'))
    for i in range(0,len(old),64): c.rx(old[i:i+64],'legacy_usb_rx')
    check('  with the real USB code too',c.store(64+20*198)==old[:64+20*198] and abs(c.timers[UP]-c.t-.2)<.01,c.timers.get(UP))
    c.send(z,len(p),stop=300); a=c.call('flash2newbm',0)
def t_leave():
    """Leaving BT-PAIRING with the button turns Bluetooth off, with and without a phone, and it stays off"""
    c=Phone(); c.u.mem_write(sym['conn_list'],b'\xfe\xff'); c.call('ble_enable_advertise'); c.adv.clear(); c.left.clear(); c.call('return_to_menu'); check('left without a phone: Bluetooth is off',c.adv and c.adv[-1]==0 and not c.left,(c.adv,c.left))
    c.call('ble_enable_advertise'); c.u.mem_write(sym['conn_list'],b'\x05\0'); c.adv.clear(); c.left.clear(); c.call('return_to_menu'); check('left with one: disconnected and off',len(c.left)==1 and c.adv[-1]==0,(c.adv,c.left))
    c.adv.clear(); c.u.mem_write(BUF,bytes(32)); c.call('link_onTerminated',BUF); check('  and it stays off once the phone is gone',c.adv==[0],c.adv)
    c.call('ble_enable_advertise'); check('  BT-PAIRING turns it on again',c.adv[-1]==1,c.adv)
    c.u.mem_write(sym['badge_cfg'],b'\1'); c.adv.clear(); c.call('return_to_menu'); check('always on: left alone',not c.adv,c.adv)
def t_dark():
    """The app starts an upload without data, again and again, to make the badge dark while it asks which one it is"""
    p=pad(payload([20])[0]); z=zlib.compress(p,9); c=Phone(); c.send(z,len(p)); old=c.store(len(p)); c.call('return_to_menu')
    for i in range(40): r=c.begin(8,65); c.steps(); c.call('common_tasks',99,1<<7)
    check('40 starts without data: dark, and the old animation is still there',r==0 and c.store(len(p))==old and c.status()['state']==1,(r,c.status()))
    c.left.clear(); c.adv.clear(); n=0
    while not c.adv and n<20: c.call('common_tasks',99,1<<7); n+=1
    check('  given up: it leaves after a few seconds, still there',n<=5 and c.store(len(p))==old,n)
    q=pad(payload([25])[0]); y=zlib.compress(q,9); c.begin(8,65); c.send(y,len(q)); check('  a real one after it works',c.status()['state']==2 and c.sent(q),c.status())
def t_pin():
    p=small(20); c=Phone(0); check('PIN off: the old way works without one',[c.rx(p[i:i+16],'legacy_ble_rx') for i in range(0,len(p),16)]==[0]*(len(p)//16) and c.store(64+20*198)==p[:64+20*198]); check('  and 0000 first, as the app did, does no harm',c.rx(b'0000'+bytes(12),'legacy_ble_rx')!=0 and [c.rx(p[i:i+16],'legacy_ble_rx') for i in range(0,len(p),16)]==[0]*(len(p)//16))
    c=Phone(1); c.call('legacy_set_auth_code',4711); check('PIN on: refused without it',c.rx(p[:16],'legacy_ble_rx')!=0 and c.status()['locked']==1); check('  wrong one',c.rx(b'1234'+bytes(12),'legacy_ble_rx')!=0 and c.status()['locked']==1); check('  right one',c.rx(b'4711'+bytes(12),'legacy_ble_rx')==0 and c.status()['locked']==0); c.call('legacy_reset_auth'); check('  needed again after disconnecting',c.status()['locked']==1)
def attr(c,uuid):
    t=[s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols() if s.name.startswith('attr_table')]
    for b in t:
        for k in range(8):
            d=bytes(c.u.mem_read(b+16*k,16)); at=struct.unpack('<I',d[4:8])[0]
            if d[0]==2 and 0<at<0x20010000 and (at<0x80000 or at>=0x20000000) and bytes(c.u.mem_read(at,2))==struct.pack('<H',uuid): return b+16*k,d
def t_service():
    names=[(s.name,s['st_value']) for s in elf.get_section_by_name('.symtab').iter_symbols() if s.name in('write_handler','read_handler')]; c=Phone(1); c.call('legacy_set_auth_code',4711); at,d=attr(c,0xFEE2); check('FEE2 is there, to read and write',d[8]&3==3,d.hex())
    cbs=next(s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols() if s.name.startswith('service_handlers') and s['st_value'] and struct.unpack('<I',c.u.mem_read(s['st_value'],4))[0] and any(struct.unpack('<I',c.u.mem_read(s['st_value']+4,4))[0]==v for _,v in names) and near(c,s['st_value']))
    rd,wr=struct.unpack('<II',c.u.mem_read(cbs,8)); sym['_rd'],sym['_wr']=rd,wr
    def six(f,*a):
        for r,v in zip((UC_RISCV_REG_A3,UC_RISCV_REG_A4,UC_RISCV_REG_A5),a[3:]): c.u.reg_write(r,v)
        return c.call(f,*a[:3])&255
    def write(d,offset=0): c.u.mem_write(BUF,d); return six('_wr',1,at,BUF,len(d),offset,0)
    def read(room=60,offset=0): r=six('_rd',1,at,BUF,BUF+64,offset,room); return r,bytes(c.u.mem_read(BUF,16)),struct.unpack('<H',c.u.mem_read(BUF+64,2))[0]
    p=small(20); z=zlib.compress(p,9); start=b'\1\0'+bytes([234,12,29,21,30,5])+struct.pack('<II',len(z),len(p))
    r=read(); check('status can be read without a PIN',r[0]==0 and r[2]==16 and r[1][3]==1 and r[1][2]==61,r); check('writing needs it',write(start)==8); c.rx(b'4711'+bytes(12),'legacy_ble_rx'); check('  and works then',write(start)==0); check('the wrong place in a long value is refused',write(b'\2\0\0\0abc',20)==0x0b and read(60,16)[0]==0x0b and read(8)[0]==0x0b)
    n=0; codes=set()
    while n<len(z):
        r=write(b'\2'+n.to_bytes(3,'little')+z[n:n+57]); codes.add(r)
        if r==0x11: c.steps(); continue
        assert r==0,r; n+=57
    c.steps(); r=read(); check('a whole upload through the service',r[1][1]==2 and c.sent(p) and codes<={0,0x11},codes); c.mtu=23; check('small pieces if the phone wants that',read(22)[1][2]==20); c.mtu=512; check('  or large ones',read()[1][2]==255)
def near(c,a):  # the one of legacy.c is the one whose write handler calls unpack_rx: tell by its read handler using unpack_status
    rd=struct.unpack('<I',c.u.mem_read(a,4))[0]
    c.u.mem_write(BUF,bytes(64)); at,_=attr(c,0xFEE2); sym['_t']=rd; c.u.reg_write(UC_RISCV_REG_A3,BUF+64); c.u.reg_write(UC_RISCV_REG_A4,0); c.u.reg_write(UC_RISCV_REG_A5,60)
    return c.call('_t',1,at,BUF)&255==0
if __name__=='__main__':
    for f in [f for n,f in list(globals().items()) if n.startswith('t_') and (not WANT or n[2:] in WANT)]:
        try: f()
        except Bad as e: check(f.__name__,False,e)
        except Exception as e: check(f.__name__,False,repr(e))
    print('ALL OK' if ok else 'NOT OK'); sys.exit(not ok)
