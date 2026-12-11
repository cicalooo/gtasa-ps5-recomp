GTA San Andreas for PS5 - put your own game here.

Either your disc's files (default.xbe, data, models, audio, ...), at the top of
this folder or in one folder inside it, or your disc's image (.iso or .xiso):

  /data/homebrew/PPSA99540/dump/default.xbe          (and the rest of the disc)
  /data/homebrew/PPSA99540/dump/San Andreas.iso

It must be the USA (NTSC-U) Original Xbox release of Grand Theft Auto: San
Andreas (title ID 54540082, June 2005). PAL and Japanese Xbox discs, and the
PC, PS2 and later versions, are refused. To check your copy on a PC first,
run tools/check_dump.py from the port's GitHub page on it.

Then start San Andreas from the home screen. Files are moved into place at
once. An image is unpacked with its progress on screen: with a payload loader
running (etaHEN, elfldr or any other, port 9021) at the drive's full speed,
after which the title starts itself again; without one more slowly, after
which you start it again yourself. The image can be deleted afterwards.

No game files come with this port: you need your own copy of the game.
