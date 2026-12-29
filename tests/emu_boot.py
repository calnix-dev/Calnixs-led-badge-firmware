"""Does enter_bootloader() reach the reset in user mode, where the firmware runs, with the reset set up to count as a
power-on one, no crash, and nothing erased?

    python tests/emu_boot.py build/b1144c/badgemagic-ch582 ...
"""

import sys,struct; from unicorn import *; from unicorn.riscv_const import *; from elftools.elf.elffile import ELFFile
failed=False
for base in sys.argv[1:]:
    elf=ELFFile(open(base+'.elf','rb')); sy={s.name:s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
    u=Uc(UC_ARCH_RISCV,UC_MODE_RISCV32); u.mem_map(0,0x80000); u.mem_write(0,open(base+'.bin','rb').read()); u.mem_map(0x20000000,0x10000); u.mem_map(0x40000000,0x10000); u.mem_map(0xe000e000,0x2000); u.mem_map(0x30000000,0x1000)
    for s in elf.iter_sections():
        if s['sh_flags']&2 and s['sh_type']=='SHT_PROGBITS' and s['sh_addr']>=0x20000000: u.mem_write(s['sh_addr'],s.data())
    u.mem_write(0x30000000,struct.pack('<3I',0x3002a073,0x34131073,0x30200073)) # as in the startup file: csrs mstatus,t0; csrw mepc,t1; mret
    for r,v in ((UC_RISCV_REG_MSTATUS,0),(UC_RISCV_REG_T0,0x88),(UC_RISCV_REG_T1,sy['enter_bootloader']),(UC_RISCV_REG_SP,0x2000b000),(UC_RISCV_REG_GP,sy['__global_pointer$'])): u.reg_write(r,v)
    ev=[]; flash=[]
    def cmd(u,a,n,_): flash.append(u.reg_read(UC_RISCV_REG_A0)); u.reg_write(UC_RISCV_REG_A0,0); u.reg_write(UC_RISCV_REG_PC,u.reg_read(UC_RISCV_REG_RA))
    u.hook_add(UC_HOOK_CODE,cmd,begin=sy['FLASH_EEPROM_CMD'],end=sy['FLASH_EEPROM_CMD']+1)
    def wr(u,t,a,n,v,_):
        if a==0x4000102c: ev.append(f'tune={v&0xffff:#x}')
        if a==0x40001046: ev.append(f'reset={v&1}'); u.emu_stop()
    u.hook_add(UC_HOOK_MEM_WRITE,wr,begin=0x40001000,end=0x40001050); u.hook_add(UC_HOOK_INTR,lambda u,n,_:(ev.append(f'CRASH {n}'),u.emu_stop()))
    u.emu_start(0x30000000,0,count=5000); good=ev==['tune=0xffff','reset=1'] and flash==[4]
    print('ok  ' if good else 'FAIL',base,ev,'flash commands',flash); failed|=not good
sys.exit(failed)
