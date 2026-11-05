# e1l1 - VOOM's level data

These seven files are lumps from episode 1, map 1 (E1M1) of *Doom* (1993) by
id Software, from the shareware `DOOM1.WAD`. The level data is id Software's
and is not covered by this repository's GPL or LGPL licences.

They come from Sprite_tm's (Jeroen Domburg's) 2015 VOOM code, the Doom-level
renderer he wrote for his Vectrex multicart
(<http://spritesmods.com/?art=veccart>), which shipped the same E1M1 lumps.
One change for this port: SIDEDEFS is cut down to the 2-byte sector index VOOM
uses (1,296 bytes instead of 19,440). The other six are the same size as in
his code. A SIDEDEFS lump taken straight from a WAD will not work.

`code/stm32/game/voom_level_data.S` links them into the VOOM payload's flash.
Nothing else in the build uses them.

Sprite_tm's write-up points to the Doom Wiki's page on the Doom rendering
engine (<https://doomwiki.org/wiki/Doom_rendering_engine>) for how Doom stores
and draws its levels.
