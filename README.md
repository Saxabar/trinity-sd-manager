# Trinity SD Manager

A small Windows program that copies SAM Coupé disk images to the records of a Trinity SD card (B-DOS format), designed to make it very hard to write to the wrong drive.

![Trinity SD Manager](docs/screenshot.png)

It is a single native executable. The card is read and written by [SAMdisk](https://simonowen.com/samdisk/) by Simon Owen, which is not included and has to be downloaded separately.

## Features

- Lists the records of the card with their names and contents
- Writes a disk image to a record: `.dsk`, `.mgt`, `.sad`, `.img`, also inside a `.zip`; drag and drop supported
- Finds a free record, renames a record, clears a record
- Saves a single record to the PC (`.mgt`) or copies the whole card (`.hdf`) with a progress bar

## Safety

- Only USB/SD cards in BDOS format up to 128 GB are listed. System disks, internal disks and anything with a volume Windows can read are excluded
- The card is checked again right before every write: if it was removed or swapped, nothing is written
- Only one record at a time is written, never the whole card and never the boot sector
- Records whose name starts with "Trinity" are locked
- The previous contents of a record are saved to the `backup` folder before being replaced
- After every write the record is read back and compared

No program can rule out every problem: use **Copy the whole card to the PC** to make a backup before you start.

## Installation

1. Download `TrinityGUI.exe` from the [Releases](https://github.com/Saxabar/trinity-sd-manager/releases) page and put it in a folder of its own.
2. Download [SAMdisk](https://simonowen.com/samdisk/) and put `SAMdisk.exe` in the same folder. Tested with version 3.8.12.
3. Run `TrinityGUI.exe`. It asks for administrator rights, which Windows requires to access the card directly.

The program is not digitally signed, so Windows may show a warning about an unknown publisher.

It was developed and tested on 64-bit Windows 10.

## Usage

1. Insert the card. It must already be in BDOS format: the program does not format cards. If Windows offers to format it, **cancel**.
2. Click a record to see what it contains, or press **Find a free record**.
3. Drop a disk image on the window, or press **Browse...**, and check the name.
4. Press **Write to record N** and confirm.

On the SAM, type `RECORD N` and then `BOOT`.

### Disks that cannot be written

A record holds a standard 800K disk (80 tracks, 2 sides, 10 sectors of 512 bytes). Copy-protected disks with non-standard tracks are refused. Some games fit in a record but still read the floppy drive directly, so they need a version adapted for hard disk or SD.

## Building

With [w64devkit](https://github.com/skeeto/w64devkit) in the `PATH`:

```
make
```

The program is written in C with standard Windows controls and has no other dependencies.

The tests use simulated cards and never touch real disks. They need Python 3 and SAMdisk:

```
make test SAMDISK=C:/path/to/SAMdisk.exe
```

## Credits

- [SAMdisk](https://simonowen.com/samdisk/) by Simon Owen

This project is not affiliated with the authors of SAMdisk, B-DOS or the Trinity interface.

## License

[MIT](LICENSE) - Copyright (c) 2026 Giuseppe Papa
