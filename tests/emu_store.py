"""Run the real, compiled upload and playback code of the firmware, with an imitation of the flash that behaves like the chip's.

    python tests/emu_store.py build/b1144c/badgemagic-ch582
"""
import sys, random, struct
from unicorn import *; from unicorn.riscv_const import *
from elftools.elf.elffile import ELFFile
path=sys.argv[1]; elf=ELFFile(open(path+'.elf','rb')); fw=open(path+'.bin','rb').read()
sym={s.name:s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
START,END=0x30000,0x70000
class Bad(Exception): pass
class Chip:
    def __init__(s):
        s.u=u=Uc(UC_ARCH_RISCV,UC_MODE_RISCV32); u.mem_map(0,0x80000); u.mem_map(0x20000000,0x10000); u.mem_map(0x40000000,0x10000); u.mem_map(0xE000E000,0x2000)
        s.junk=random.Random(1).randbytes(END-len(fw)); u.mem_write(0,fw+s.junk)
        for g in elf.iter_sections():
            if g['sh_flags']&2 and g['sh_type']=='SHT_PROGBITS' and g['sh_addr']>=0x20000000: u.mem_write(g['sh_addr'],g.data())
        s.erases=s.writes=0; s.fail=None; s.err=None
        a=sym['FLASH_EEPROM_CMD']; u.hook_add(UC_HOOK_CODE,s.flash,begin=a,end=a+1); u.hook_add(UC_HOOK_MEM_WRITE,s.w,begin=0,end=0x7ffff)
        u.reg_write(UC_RISCV_REG_GP,sym['__global_pointer$'])
    def w(s,u,t,a,n,v,_): s.err=f'direct write to flash at {a:#x}'; u.emu_stop()
    def flash(s,u,a,n,_):
        cmd,at,buf,ln=[u.reg_read(r) for r in (UC_RISCV_REG_A0,UC_RISCV_REG_A1,UC_RISCV_REG_A2,UC_RISCV_REG_A3)]; r=0
        if cmd in(1,2,3) and not (START<=at and at+ln<=END and at%4==0 and ln%4==0 and ln): s.err=f'command {cmd} outside the store: {at:#x}+{ln}'
        elif cmd==1:
            if at%4096 or ln%4096: s.err='erase not on a block'
            else: u.mem_write(at,b'\xff'*ln); s.erases+=1
        elif cmd==2:
            if buf%4: s.err='buffer not aligned'
            d=u.mem_read(buf,ln); o=u.mem_read(at,ln); new=bytes(x&y for x,y in zip(d,o))  # programming only clears bits
            if s.fail==s.writes: new=b'\0'*ln
            u.mem_write(at,new); s.writes+=1
        elif cmd==3: r=0 if u.mem_read(buf,ln)==u.mem_read(at,ln) else 1
        else: s.err=f'unexpected flash command {cmd}'
        if s.err: u.emu_stop(); return
        u.reg_write(UC_RISCV_REG_A0,r); u.reg_write(UC_RISCV_REG_PC,u.reg_read(UC_RISCV_REG_RA))
    def call(s,f,*args):
        u=s.u; u.reg_write(UC_RISCV_REG_SP,0x2000b800-64); u.reg_write(UC_RISCV_REG_RA,0x7fff0)
        for r,v in zip((UC_RISCV_REG_A0,UC_RISCV_REG_A1,UC_RISCV_REG_A2),args): u.reg_write(r,v&0xffffffff)
        u.emu_start(sym[f],0x7fff0)
        if s.err: raise Bad(s.err)
        r=u.reg_read(UC_RISCV_REG_A0); return r-(1<<32) if r>>31 else r
    def upload(s,p,size=64,stop=None):
        B=0x2000b000-0x100 if sym['end']<0x2000ae00 else 0; s.call('data_upload_start'); r=0
        for i in range(0,len(p),size):
            if stop is not None and i>=stop: return r
            c=p[i:i+size]; s.u.mem_write(B,c); r=s.call('data_upload_feed',B,len(c))
            if r: return r,i+size>=len(p)
        return r
    def store(s,n): return bytes(s.u.mem_read(START,n))
    def firmware_ok(s): return bytes(s.u.mem_read(0,len(fw)))==fw and bytes(s.u.mem_read(len(fw),START-len(fw)))==s.junk[:START-len(fw)]
def payload(frames,mask=1,seed=3,speed=9):
    """frames: pictures of each message"""
    h=bytearray(64); h[:5]=b'wang\0'; rng=random.Random(seed)
    for i,f in enumerate(frames): h[8+i]=speed<<4|5; h[16+2*i:18+2*i]=(f*18).to_bytes(2,'big')
    h[44:48]=b'TL\0'+bytes([mask]); body=rng.randbytes(sum(frames)*198); p=bytes(h)+body; return p,p+bytes(-len(p)%64)
def bm(c,n):
    a=c.call('flash2newbm',n)&0xffffffff
    return a and struct.unpack('<I',c.u.mem_read(a+8,4))[0:1]+(a,)
if __name__=='__main__':
    ok=True
    def check(name,good,info=''):
        global ok; ok&=bool(good); print('ok  ' if good else 'FAIL',name,info)
    c=Chip(); check('garbage in the store: no message found',c.call('flash2newbm',0)==0)
    for frames in ([1],[20],[21],[160],[1323],[480,480,360]):
        p,q=payload(frames,mask=(1<<len(frames))-1); c.erases=c.writes=0; r=c.upload(q)
        check(f'{frames} pictures, {len(p)} bytes',r==(1,True) and c.store(len(p))==p and c.firmware_ok(),f'{c.erases} erases, {c.writes} writes')
        # what the player reads back, column by column
        c.call('data_cache_clear'); rng=random.Random(9); good=True; off=64
        for n,f in enumerate(frames):
            a=c.call('flash2newbm',n)&0xffffffff
            for x in [0,f*144-1,(f//2)*144+3]+[rng.randrange(f*144) for _ in range(120)]:
                want=sum((p[off+x//8*11+y]>>(7-x%8)&1)<<y for y in range(11)); good&=c.call('bm_col',a,x)==want
            off+=f*198
        check('   read back right',good)
    p,q=payload([160]); check('over Bluetooth, 16 bytes a piece',c.upload(q,16)==(1,True) and c.store(len(p))==p)
    big,_=payload([1324]); check('too big is refused',c.upload(big)[0]<0 and c.firmware_ok()); check('   and leaves the old one',c.store(len(p))==p)
    h=bytearray(64); h[:5]=b'wang\0'; h[16:32]=b'\xff'*16; check('absurd sizes are refused',c.upload(bytes(h)+bytes(640))[0]<0 and c.firmware_ok())
    c.upload(q,stop=9000); check('broken off: no message left',c.call('flash2newbm',0)==0 and c.firmware_ok())
    check('works again afterwards',c.upload(q)==(1,True) and c.store(len(p))==p)
    c.writes=0; c.fail=5; check('a bad write is noticed',c.upload(q)[0]<0 and c.call('flash2newbm',0)==0); c.fail=None
    print('ALL OK' if ok else 'FAILED'); sys.exit(not ok)
