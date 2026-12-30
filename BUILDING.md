# Build the firmware

You must have these tools:

- `git`
- `make`
- The RISC-V compiler
  [xPack GNU RISC-V Embedded GCC **15.2.0-1**](https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases/tag/v15.2.0-1)

With this compiler version, the result is the same as the released files. With other versions, the result can be
different.

| Board | Option | Result |
|---|---|---|
| B1144C (USB-C) | `BOARD=b1144c` | `build/b1144c/badgemagic-ch582.bin` |
| B1144 (Micro USB) | `BOARD=b1144-microusb` | `build/b1144-microusb/badgemagic-ch582.bin` |

> [!CAUTION]
> Always set `BOARD`. If you do not set it, the build uses the FOSSASIA settings for a badge with four buttons. We did no tests
> with these settings.

## Linux

We did a test of this procedure on Ubuntu 22.04.

1. Install the tools:

   ```sh
   sudo apt install git make curl
   curl -LO https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases/download/v15.2.0-1/xpack-riscv-none-elf-gcc-15.2.0-1-linux-x64.tar.gz
   tar xzf xpack-riscv-none-elf-gcc-15.2.0-1-linux-x64.tar.gz -C ~
   ```

2. Go to the folder of this project.
3. Build the firmware:

   ```sh
   make -j8 BOARD=b1144c PREFIX=~/xpack-riscv-none-elf-gcc-15.2.0-1/bin/riscv-none-elf-
   ```

## Windows

We did a test of this procedure on Windows 11.

1. Install [Git for Windows](https://gitforwindows.org/). It includes Git Bash.
2. Download the compiler from the link above. Use the file with a name that ends with `win32-x64.zip`.
3. Download [xPack Windows Build Tools](https://github.com/xpack-dev-tools/windows-build-tools-xpack/releases). They contain
   `make`. We used version 4.4.1-3.
4. Extract the two files.
5. Open **Git Bash** in the folder of this project.
6. In the first line below, change the two paths to the folders from step 4. Then run the commands:

   ```sh
   export PATH="/c/tools/xpack-riscv-none-elf-gcc-15.2.0-1/bin:/c/tools/xpack-windows-build-tools-4.4.1-3/bin:$PATH"
   make -j8 SHELL="C:/Program Files/Git/bin/sh.exe" BOARD=b1144c PREFIX=riscv-none-elf-
   ```

## Compare the result with the released files

A Windows build of v2.4 is identical to the released files. In a Linux build, 4 bytes are different. These bytes are part of a
folder name in the C library of the compiler. They have no effect on the operation of the firmware.

## Do the tests before you install the firmware

> [!WARNING]
> Always do these tests after you change `data.c`, `unpack.c`, `button.c` or `power.c`. An error in these files can erase the
> firmware. If this occurs, start flash mode with C3 and install the firmware again.

The tests run the compiled code in an emulator. They make sure that:

- New data goes only into the memory for messages.
- The flash button operates correctly.
- The start of flash mode does not erase data.

Run these commands:

```sh
python3 -m venv .venv                                      # Windows: python -m venv .venv
.venv/bin/pip install -r tests/requirements.txt            # Windows: .venv/Scripts/pip
for test in store boot btn sync unpack; do
    .venv/bin/python tests/emu_$test.py build/b1144c/badgemagic-ch582
done
```

The tests `sync` and `unpack` continue for some minutes.

## Make your own version

- `VERSION` in the `Makefile` is part of the USB serial number. An example is `BM1144-C fw: calnix-v2.4 id:...`.
- The LED badge program reads this number to find the functions of the badge. If you use a different name, change
  `calnix_version()` in the program.
- The start text is `CHARGING_TEXT` in `src/main.c`.
- To install your version, start at step 3 of [FLASHING.md](FLASHING.md).
