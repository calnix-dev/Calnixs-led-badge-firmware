"""Hold a key for a while in the emulated firmware and see whether flash mode starts, with some bad readings of the pin.

    python tests/emu_btn.py build/b1144c/badgemagic-ch582 ...
"""
import sys, random
NAMES=sys.argv[1:]
from emu_store import *
MRET=b'\x73\x00\x20\x30'
def run(path_, key, wiring, bad, seconds=8):
    global elf,fw,sym
    import emu_store as e
    e.elf=ELFFile(open(path_+'.elf','rb')); e.fw=open(path_+'.bin','rb').read(); e.sym=sy={s.name:s['st_value'] for s in e.elf.get_section_by_name('.symtab').iter_symbols()}
    c=e.Chip(); u=c.u; rng=random.Random(5); hit=[0]
    def ret(u,a,n,_): u.reg_write(UC_RISCV_REG_PC,u.reg_read(UC_RISCV_REG_RA))
    for f in [f for f in ('cfg_writeflash_def','tmos_set_event','TMOS_GetSystemClock') if f in sy]: u.hook_add(UC_HOOK_CODE,ret,begin=sy[f],end=sy[f]+1)
    def boot(u,a,n,_): hit[0]=1; u.emu_stop()
    u.hook_add(UC_HOOK_CODE,boot,begin=sy['enter_bootloader'],end=sy['enter_bootloader']+1)
    end=[0]
    def stop(u,a,n,_):
        if bytes(u.mem_read(a,4))==MRET: end[0]=1; u.emu_stop()
    u.hook_add(UC_HOOK_CODE,stop,begin=sy['TMR3_IRQHandler'],end=sy['TMR3_IRQHandler']+0x400)
    W32=lambda a,v:u.mem_write(a,struct.pack('<I',v)); R32=lambda a:struct.unpack('<I',u.mem_read(a,4))[0]
    PU,PD=0x400010B0,0x400010B4  # port A pull-up and pull-down
    began=50
    for t in range(int((seconds+1)*50)):
        down=t>=began
        a1=down and key=='PA1'; 
        lvl=1 if R32(PU)&2 else 0
        if a1: lvl=wiring if rng.random()>=bad else 1-wiring
        W32(0x400010A4,lvl<<1); W32(0x400010C4,0 if down and key=='PB22' else 1<<22)
        u.mem_write(0x40002C06,b'\x01'); u.reg_write(UC_RISCV_REG_SP,0x2000b800-64); end[0]=0
        u.emu_start(sy['TMR3_IRQHandler'],0,count=5000)
        if c.err: raise Bad(c.err)
        if not end[0]: raise Bad('the key interrupt did not end')
        if t%10==9:
            c.call('common_tasks',1,8) if not hit[0] else None
            if hit[0]: return (t-began)/50
    return None
failed=False
for name in NAMES:
    for label,key,w in (('PB22, the flash button','PB22',1),('PA1, wired to ground (260404)','PA1',0),('PA1, wired to the supply (the others)','PA1',1)):
        times=[run(name,key,w,b) for b in (0,.02,.1)]  # with 0, 2 and 10 % bad readings. The firmware looks every 0.2 s
        good=all((t is not None and 4.8<=t<=5.4) if key=='PB22' else t is None for t in times); failed|=not good
        print('ok  ' if good else 'FAIL',f'{name}  {label:38}',*('no flash mode' if t is None else f'after {t:.1f} s' for t in times),sep='  ')
sys.exit(failed)
