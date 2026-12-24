UZETRACKER SDL FOR DOS
======================

A ProTracker style music tracker for the Uzebox.

Copy everything to a folder on the hard disk and type

    UZETRACK                 or    UZETRACK SONGS\ORBIT.UZT

CWSDPMI.EXE must stay in the same folder (or be on the PATH).

You need
  - a 486DX or better (a Pentium is recommended) and 8 MB of memory
  - graphics with VESA 1.2: 640x480 with 256 colours
  - for sound, a Sound Blaster (2.0, Pro or 16) and the BLASTER variable,
    for example  SET BLASTER=A220 I5 D1 H5
  - for the mouse, a mouse driver such as CTMOUSE

Keys
  Space              stop / edit mode
  Right Alt          play the song
  Right Ctrl         play the pattern
  Right Shift        record
  Alt+D  Alt+S       Disk Op / patch editor
  Alt+M              setup
  Ctrl+S             save the song
  Alt+Q              QUIT

In Disk Op, W exports the song as a WAV file. This takes a while on an old
machine. File names have up to 8 characters.

If playback stutters on a slow machine, start it with  UZETRACK --raw
UZETRACK --help lists all options.

MIDI in and out
---------------
UzeTracker uses an MPU-401 port in UART mode. The BLASTER variable must name
it with P, for example

    SET BLASTER=A220 I5 D1 H5 P330 T6

On a Sound Blaster 16 or AWE (T6 or higher) that is all. For any other card,
also give the port's IRQ once:

    UZETRACK --mpu 330,9

This is remembered. UZETRACK --mpu off switches MIDI off. Without an IRQ (--mpu 330)
output works, but fast input can lose notes on some cards.
MIDI IN is on from the start. Switch MIDI OUT on in Setup (Alt+M): channels
1-3 are the wave channels, 4 is noise with the patch number as the note.
UzeTracker never searches for the port, because some SCSI cards also use 330.

UzeTracker SDL is free software under the GNU GPL version 3, see LICENSE.TXT.

CWSDPMI is Copyright (C) 1995-2010 Charles W Sandmann. You have the right to
receive its source code and binary updates: see CWSDPMI.DOC, and
https://sandmann.dotster.com/cwsdpmi/
