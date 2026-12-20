# Musica PSP

*[Leer en español](README.md)*

A homebrew music player for the PSP: MP3, OGG Vorbis and FLAC, with a library
browsable by artist, album and folder, a 5-band equalizer, a VU meter and four
screen styles (Hi-Fi, clear cassette, vinyl and dark glass). The interface is in Spanish.

## Features

- **Formats:** MP3 decoded by the PSP's hardware (Media Engine), with software
  decoding (mpg123) when the hardware rejects a file; OGG Vorbis; 16- and 24-bit
  FLAC up to 96 kHz.
- **Library:** Songs, Artists, Albums and Folders, built from the folders in
  `ms0:/MUSIC` (`Artist/Album/song`; ID3 tags are not read yet). The list is saved
  in `biblioteca.txt` so the app opens quickly; to see new music, choose
  **Actualizar** (refresh) in the library menu, or hold R while the app starts.
- **Playback:** shuffle without repeats and resume where you
  left off when the app is opened again or the console wakes up.
- **Sound:** 5-band equalizer (60 Hz, 250 Hz, 1 kHz, 4 kHz and 12 kHz) with
  presets plus a custom one, a volume boost of up to +12 dB and a limiter to
  avoid distortion.
- **Styles:** ▲ ▼ on the "Ahora suena" (now playing) screen switches between
  Hi-Fi, cassette, vinyl and dark glass (a full-screen panel with VU meter,
  waveform and spectrum).
- **Battery:** with the HOLD switch on, the screen turns off while the music
  keeps playing; with MP3 the CPU clock is also lowered.

## Controls

| Button | Library | Now playing |
|---|---|---|
| X | Open / play | Play the list if nothing is playing |
| O | Back | Pause / resume |
| ◄ ► | Switch between menu and list | |
| ▲ ▼ | Move | Change style |
| L / R | Previous / next page | Previous / next track |
| △ | Shuffle | Shuffle |
| □ | Stop | Stop |
| SELECT | Pause | Equalizer |
| START | Go to "Now playing" | Go to the library |

Volume is controlled with the PSP's own volume buttons.

In the equalizer: ◄ ► selects the band, ▲ ▼ changes its level and L / R
changes the preset. Changing a level saves the setting as "Personal". The last
column, **Volumen**, raises the whole sound (handy with headphones); if it still
sounds quiet, check that AVLS is off in Settings → Sound Settings.

## Compatible models

- **Tested** only on a PSP Street (E1004) running the ARK-4 custom firmware.
- **Should work**, untested, on PSP 1000, 2000 and 3000 with modified firmware
  (ARK-4, PRO or ME).
- Also runs in the [PPSSPP](https://www.ppsspp.org/) emulator.

## Installing on the PSP

1. Download the `MusicaPSP-vX.Y.zip` file of the latest version from this
   repository's **Releases** section. The compiled `EBOOT.PBP` is not part of
   the source code: it is only published there (or you can build it yourself,
   see below).
2. Connect the PSP to your computer in USB mode.
3. Unzip it at the root of the Memory Stick. It creates the folder
   `PSP/GAME/MusicaPSP` with:
   - `EBOOT.PBP`
   - `luz.prx` (turns the screen off with HOLD; without it the app works the
     same but the screen stays on)
   - the whole `fonts/` folder
4. Copy your music into the `MUSIC` folder at the root of the Memory Stick. You
   can organize it in subfolders, for example `MUSIC/Artist/Album/`.
5. Disconnect the PSP and open **Musica PSP** from the Game menu.

```
ms0:/
├── MUSIC/
│   └── Artist/Album/01 - Song.mp3
└── PSP/GAME/MusicaPSP/
    ├── EBOOT.PBP
    ├── luz.prx
    └── fonts/
```

The app saves its settings (style, equalizer and last track) to
`PSP/GAME/MusicaPSP/ajustes.txt`. In the same folder it writes `log.txt` with
what happens in each session (tracks, audio and drawing load, memory) and keeps
the previous session in `log_anterior.txt`: if the app closes by itself, the last
things it managed to record are there.

## Building

You need the [pspdev](https://github.com/pspdev/pspdev) toolchain, which already
includes SDL2, SDL2_ttf, libvorbis, libFLAC and mpg123. The easiest way is its
container image:

```sh
podman run --rm -v "$PWD":/src:Z -w /src docker.io/pspdev/pspdev:latest make
```

With Docker it is the same, replacing `podman` with `docker` (and dropping `:Z`
if you don't use SELinux). If pspdev is installed on your system, just run
`make`.

The result is `EBOOT.PBP` and `luz/luz.prx` (a tiny kernel module that only
changes the screen brightness; ARK-4 allows loading it). To measure decoding and drawing times (written to
`ms0:/perf.txt`):

```sh
make clean && make EXTRA_CFLAGS=-DPERF
```

The `ICON0.PNG` icon is regenerated with:

```sh
python3 make_icon.py fonts ICON0.PNG
```

`tools/ppsspp_ctl.py` is a small client for the PPSSPP debugger that presses
buttons and takes screenshots for automated testing.

## License

The code is free software under the [MIT](LICENSE) license. The bundled
libraries and fonts have their own licenses, all compatible: see
[TERCEROS.md](TERCEROS.md) (in Spanish).
