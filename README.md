# Rubik for the Amiga

A Rubik's Cube that scrambles itself forever, one slice at a time, while the whole cube spins and
wanders. A C port of `rubik.py` for Kickstart 1.3 and later. (c) 2026 Desert Palms Software, freeware.

## Run it (WinUAE on this PC)
Double-click **`J:\amiga\Rubik (KS1.3).cmd`** (A500) or **`J:\amiga\Rubik (KS3.1).cmd`**. The
emulator boots `rubik.adf`, which starts the cube straight away in a window on Workbench.

Keys: **F** window / full screen, **Space** pause, **Esc** or **Q** quit (close gadget works too;
in full screen a mouse click quits). The title bar shows the frame rate.

## Rebuild
In WSL: `cd ~/amiga-sw/rubik && ./build.sh` (needs Docker `amigadev/crosstools:m68k-amigaos`).
It writes `build/rubik`, `rubik.info`, `rubik.adf` (clean), `rubik-test.adf` (self-test and benchmark)
and `rubik-full.adf`, and copies them to `J:\amiga\share` (the emulator's `Work:`).

## Command line
`rubik` window · `rubik FULL` full screen · `rubik REPORT` self-test dump · `rubik BENCH` renderer timing

See `docs/SPEC.md` and `docs/DEVELOPMENT.md`. No Kickstart ROMs or Commodore files are included.

## Credits and licence
Rubik is a port of `rubik.py`, itself a reimplementation of the xscreensaver "rubik" hack by Marcelo F. Vianna, which is
distributed under the permissive xscreensaver licence (see the xscreensaver sources for the original notice). The Amiga port
is (c) 2026 Desert Palms Software, written by Paul Seibert, and is freeware: see `LICENSE`. "Rubik's Cube" is a trademark of its
owner; this program is not affiliated with or endorsed by them. Release: `./release.sh` builds `dist/Rubik.lha`; the Aminet
upload is named `rubiksaver.lha` because `game/think/Rubik` is already taken.

Rubiksaver is the sibling of [Saddle](https://github.com/PaulSeibert/amiga-saddle), another 3D wireframe and polygon demonstration. Atlantissaver, a second screensaver, is coming soon.

### More from Desert Palms Software

- [Oasis](https://github.com/PaulSeibert/amiga-oasis) - two-pane file manager (Aminet `util/dir/oasisfm`)
- [SysMon](https://github.com/PaulSeibert/amiga-sysmon) - live system monitor (Aminet `util/moni/sysmon-dps`)
- [Dowser](https://github.com/PaulSeibert/amiga-dowser) - disk inspector and rescue tool (Aminet `disk/salv/dowser`)
- [Saddle](https://github.com/PaulSeibert/amiga-saddle) - rotating wireframe saddle demo (Aminet `demo/misc/saddle`)

Everything above is freeware for the classic Amiga, Kickstart 1.3 and up.
