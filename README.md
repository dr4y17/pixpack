<div align="center">

# PIXPACK

**Double-click an archive and it unpacks in place. Drop files in and they pack up.**

One `PixPack.exe`, **~2.5 MB**: no installer, no runtime, no archive window to dig through.

[Русский](README.ru.md) · English

<img src="docs/main_en.png" alt="PixPack main window" width="600">

</div>

## How it works

Double-click any archive. It unpacks right next to itself, a small pixel progress card shows up in the corner, and the result is selected in Explorer when it's done.

<img src="docs/done_en.png" alt="Unpacked notification" width="440">

Where the files go (**WHERE**):

- **SMART**: one folder or file inside → put next to the archive; many files → into a folder named after the archive.
- **TO FOLDER**: always into a folder named after the archive.
- **HERE**: everything straight next to the archive.

Nothing is ever overwritten: a taken name gets ` (2)`.

## Formats

zip, 7z, rar (incl. RAR5), tar, gz, tgz, bz2, tbz, tbz2, xz, txz, zst, tzst, lzma, tlz, cab, lzh, lha, cpio, z, taz, plus split archives `.7z.001` and `.partN.rar`, and password-protected zip (ZipCrypto and AES). Encrypted 7z and RAR are not supported yet; you get a clear message.

## File types and defaults

Click a type chip to turn it on or off, **+** adds your own (iso, jar, apk…). Green means Windows already opens it with PixPack.

**MAKE DEFAULT** asks for admin rights once and writes the standard Windows *Default associations configuration* policy (`C:\ProgramData\PixPack\DefaultAssociations.xml`). It's the official mechanism, so Windows applies it at the **next sign-in**, for every account on the PC. **REMOVE ASSOCIATIONS** takes both the registration and the policy away.

## Build an archive

**BUILD ARCHIVE** opens a drop zone: drop files and folders in batches or one by one, remove extras with ×, pick ZIP or 7Z and the target folder.

<img src="docs/pack_ru.png" alt="Build archive section" width="600">

- **Compression**: none / normal / maximum, with a live estimate of the output size.
- **Automatic name** if you leave it empty: one item → its name; shared words in the names (`Report March 2026`, `Report May 2026` → `Report 2026`); a shared non-system folder; otherwise type and date (`Photos 2026-07-14 - 07-16`, `Screenshots 2026-12-13`).

The Explorer context menu also gets **Compress to ZIP (PixPack)**.

## Command line

```
PixPack.exe archive                  unpack, same as a double-click
PixPack.exe --zip path...            compress to zip
PixPack.exe --register | --unregister | --check
PixPack.exe --x archive [0|1|2]      unpack with no window (password in PIXPACK_PASS)
PixPack.exe --z path...              compress with no window
```

Settings live in `PixPack.ini` next to the exe (or `%APPDATA%\PixPack` if that folder is read-only).

## Building

Cross-compiled on Linux with mingw-w64:

```
third_party/build_deps.sh    downloads (checksum-verified) and builds zlib, bzip2, xz, zstd, libarchive
./build.sh                   → out/PixPack.exe
```

Tests run on Windows: `python tests/make_fixtures.py`, then `tests/windows/pack_test.py` and `gui_test.py`.

## Credits

Built with libarchive, zlib, bzip2, xz, zstd (statically linked, licenses in `third_party/licenses`) and the Fusion Pixel font (OFL). Same retro style as [Pixflash](https://github.com/dr4y17/pixflasher), [PixSend](https://github.com/dr4y17/pixsend), [PixDrop](https://github.com/dr4y17/pixdrop) and [PixShot](https://github.com/dr4y17/pixshot).

License: GPL-3.0.
