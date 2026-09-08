# The disc: container formats

How `tools/saturn_disc.py` reads the bin/cue (MODE1/2352, user data at lba*2352+16; ISO9660 root at LBA 20; 45 flat files), the hash gate, and the layout of every file format on it (`CG_*.BIN`, `BGM.SND`, `SE.SND`). Filled in at M1.
