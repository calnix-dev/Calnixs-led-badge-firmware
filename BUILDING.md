# Building the firmware

You need `git`, `make` and the RISC-V compiler
[xPack GNU RISC-V Embedded GCC **15.2.0-1**](https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases/tag/v15.2.0-1).
Other versions may work. With this one, the result is the same as the released files.

| Board | Option | Result |
|---|---|---|
| B1144C (USB-C) | `BOARD=b1144c` | `build/b1144c/badgemagic-ch582.bin` |
| B1144 (Micro USB) | `BOARD=b1144-microusb` | `build/b1144-microusb/badgemagic-ch582.bin` |

Always give a `BOARD`. Without it you get FOSSASIA's settings for a badge with four buttons, which we haven't tested.

## Linux

Tested on Ubuntu 22.04.

```sh
sudo apt install git make curl
curl -LO https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases/download/v15.2.0-1/xpack-riscv-none-elf-gcc-15.2.0-1-linux-x64.tar.gz
tar xzf xpack-riscv-none-elf-gcc-15.2.0-1-linux-x64.tar.gz -C ~
```

Then, in the folder of this project:

```sh
make -j8 BOARD=b1144c PREFIX=~/xpack-riscv-none-elf-gcc-15.2.0-1/bin/riscv-none-elf-
```

## Windows

Tested on Windows 11.

1. Install [Git for Windows](https://gitforwindows.org/). It includes Git Bash.
2. Download and unpack the compiler from the link above, the file ending in `win32-x64.zip`.
3. Download and unpack [xPack Windows Build Tools](https://github.com/xpack-dev-tools/windows-build-tools-xpack/releases)
   (we used 4.4.1-3), which contain `make`.
4. Open **Git Bash** in the folder of this project. Change the first line to where you unpacked the two:

   ```sh
   export PATH="/c/tools/xpack-riscv-none-elf-gcc-15.2.0-1/bin:/c/tools/xpack-windows-build-tools-4.4.1-3/bin:$PATH"
   make -j8 SHELL="C:/Program Files/Git/bin/sh.exe" BOARD=b1144c PREFIX=riscv-none-elf-
   ```

## Compare it with the released files

The Windows build of v2.4 is identical to the released files. The Linux build differs in 4 bytes: a folder name that the
makers of the compiler left in its C library. It does the same.

## Test before flashing

The tests run the compiled code in an emulator. They check that an upload never writes outside the space for messages, that
the flash button works, and that starting flash mode erases nothing. Do this after changing `data.c`, `unpack.c`,
`button.c` or `power.c`: a mistake there can erase the firmware. `sync` and `unpack` take some minutes. Even then, C3 and flashing again repairs it.

```sh
python3 -m venv .venv                                      # Windows: python -m venv .venv
.venv/bin/pip install -r tests/requirements.txt            # Windows: .venv/Scripts/pip
for test in store boot btn sync unpack; do
    .venv/bin/python tests/emu_$test.py build/b1144c/badgemagic-ch582
done
```

## Making your own version

- `VERSION` in the `Makefile` becomes part of the USB serial number, such as `BM1144-C fw: calnix-v2.4 id:...`. The LED badge
  app reads it to know what the badge can do. If you give your version another name, change `calnix_version()` in the app.
- The startup text is `CHARGING_TEXT` in `src/main.c`.
- Flash with [FLASHING.md](FLASHING.md), from step 3.
