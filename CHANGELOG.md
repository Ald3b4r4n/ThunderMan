# Changelog

## 0.1.0 - 2026-12-06

First public pre-alpha: the runtime foundation.

- SH-2 interpreter for both CPUs with the full instruction set, delay slots,
  exceptions and interrupts. On-chip DIVU, FRT, DMAC, INTC, WDT and BSC.
- High-level BIOS: boots IP.BIN and the first-read program from the disc, sets up the
  vector table and dispatches SCU interrupts. Implements system services (SETUINT,
  SETSINT, CHGSCUIM, ...) and the backup-memory library, with saves stored in
  `saves/backup_internal.tmbk`.
- CD block emulation: the full command set used by GFS, buffer partitions and filters,
  the built-in ISO9660 file system, TOC and subcode, and CD-DA audio output.
- SCU (interrupts, direct and indirect DMA, timers), SMPC (INTBACK pad reading, RTC,
  slave/sound CPU control).
- Software VDP1 (all drawing commands, colour calculation, double buffering) and
  VDP2 (NBG0-3 cell and bitmap modes, scroll, zoom, line scroll, priorities,
  colour calculation and colour offset).
- SDL3 frontend: window, keyboard and gamepad input, CD-DA audio, frame pacing.
- Tools: CUE/BIN ISO extractor and SH-2 disassembler.

Known state: the game boots and reads its file system, then waits for the 68000
sound driver, which is not emulated yet.
