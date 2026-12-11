GTA San Andreas for PS5 - where your own game can go.

The usual place is /data/gtasa/ (or a gtasa folder at the top of a USB drive),
before you send gtasa-ps5.elf to your payload loader: it installs the game from
there. This folder works too, for the payload and for a title copied by hand.

Either your disc's files (default.xbe, data, models, audio, ...), at the top of
the folder or in one folder inside it, or your disc's image (.iso or .xiso):

  /data/gtasa/default.xbe                            (and the rest of the disc)
  /data/gtasa/San Andreas.iso
  /data/homebrew/PPSA99540/dump/San Andreas.iso

It must be the USA (NTSC-U) Original Xbox release of Grand Theft Auto: San
Andreas (title ID 54540082, June 2005). PAL and Japanese Xbox discs, and the
PC, PS2 and later versions, are refused. To check your copy on a PC first,
run tools/check_dump.py from the port's GitHub page on it.

Then send gtasa-ps5.elf again, or start San Andreas from the home screen. From
the home screen, an image here is unpacked with its progress on screen: with a
payload loader running (etaHEN, elfldr or any other, port 9021) at the drive's
full speed, after which the title starts itself again; without one more slowly,
after which you start it again yourself. The image can be deleted afterwards.

No game files come with this port: you need your own copy of the game.
