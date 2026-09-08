# Save data (the backup record SHANG_TH_01)

The original keeps one Saturn backup-RAM file, `SHANG_TH_01` (comment
"SHANGHAI ", 210 bytes), holding the options, the ranking tables, the
furthest stage of each mode and the free mode's choices. Traced from
the tracer listing (`sub_0602292C` .. `sub_06022E3C`, the Backup task
0x06022120 / 0x060223F8, `sub_06022B00`). Port: `src/save.c` (the CRC,
hardware-free, in the host selftest) and `platform/lp_game.c`
(`LP_GameSaveLoad` / `LP_GameSaveStore`) over `platform/lp_save.c` (the
Loopy cartridge SRAM). Verified under LoopyMSE: a name typed on the
ranking is in `LoopyShanghai.sav` with a good CRC after the title, and a
fresh boot shows it in the table.

## 1. The record: five areas (table 0x06065DDC, `sub_06022CDC` sums them)

`sub_06022DA8(buf)` copies the areas into the buffer back to back
(`sub_06052750` = memcpy), `sub_06022DEA(buf)` copies them back out:

| offset | size | area | what |
|---|---|---|---|
| 0 | 2 | 0x060A24B0 | the CRC of the bytes after it (`sub_06022CFA`); in RAM, the CRC of the record last loaded or stored |
| 2 | 13 | 0x060A0D95..A1 | the option bytes: 95 shuffle strength, 96 time limit (2 = three minutes, 5 = none), 97 special-tile animations, 98 the help/undo boxes exist, 99 BGM on, 9A SE on, 9B stereo, 9C/9D unused, 9E tile set 0..2, 9F unused, A0/A1 key configuration P1/P2 |
| 15 | 180 | 0x060A0DA4 | the ranking tables: 3 modes x 5 entries of 12 bytes {u32 score, char name[4], s16 stage + 1, u8 player, pad} (docs/rank.md 2) |
| 195 | 8 | 0x060A0E58 | u16 per mode: the furthest stage reached (docs/game.md) |
| 203 | 7 | 0x060A0E60..66 | s8 the BGM chosen in the settings box (-1 = none), the free mode's picture (0x060A0E61), the free mode's chosen stage per mode (0x060A0E62..65), the free mode's mode (0x060A0E66) |

Total 210 bytes (`SH_SAVE_SIZE`; the offsets are `SH_SAVE_OFF_*` in
`src/save.h`). All words big-endian, as the SH-2 stores them.

### The CRC `sub_06022CFA(buf)`

A 256-entry table built on a heap buffer each call: for each byte value
v, eight times `v = (v & 1) ? (v >> 1) ^ 0x8408 : v >> 1`. Then from
0xFFFF, over the size - 2 bytes from buf + 2: `crc = (crc >> 8) ^
table[(crc ^ byte) & 0xFF]`; the result is complemented. That is
CRC-16/X-25 (check value 0x906E for "123456789", the host selftest);
`sh_save_crc` in the port.

### The defaults `sub_0602292C`

The five areas zeroed; `sub_0602E794` copies the default tables
0x06072928 (`sh_rank_default`, 12-byte entries with the player byte 0)
into 0x060A0DA4; `sub_0602D45C` sets the options: shuffle 2, time 2,
animations 1, boxes 1, BGM 1, SE 1, stereo = 0x060A0ECC (bit 9 of the
BIOS's system word, read by `sub_06023028`: the Saturn's own stereo
setting, 0 under BizHawk and shown as STEREO by the options screen; the
port takes 0), the rest 0, and `sub_06021286(stereo)` tells the sound
driver. The CRC of the packed defaults goes to
0x060A24B0.

## 2. Loading `sub_0602299C` (the boot, after the device selection)

The defaults; then, unless the chosen device 0x060A0ECB is 2 (no backup
RAM): the SMPC reset sequence, `BUP_Init`, `BUP_Dir("SHANG_TH_01")`;
found: `BUP_Read` into a 210-byte buffer, `sub_06022CFA` over it
compared with its first word, equal: `sub_06022DEA` (the areas taken,
0x060A24B0 now the file's CRC). Not found: the defaults packed and
written as a new file (`sub_06022E3C` = the date from the SMPC RTC,
the directory entry {name, comment, language 1, date, 210 bytes}) --
the record exists from the first boot on.

The Backup task (0x06022120, work 0xB4; its body 0x060223F8 is the
"Select type of Backup RAM to save game" screen, docs/title.md) chooses
the device: +0xB1 = the cursor, 0 internal, 1 cartridge, 2 none;
0x060A0ECB = the choice. The Loopy has one save device, so the port
skips the screen and treats the cartridge SRAM as the chosen device.

## 3. Storing `sub_06022B00`

Unless the device is 2: the areas packed, the CRC taken; **equal to
0x060A24B0: nothing is written** (the buffers freed). Otherwise the SMPC
sequence, `BUP_Init`, `BUP_Stat`, `BUP_Dir` (the free blocks against
the record's need; short: the write is skipped without a message), the
CRC into the record's first word and 0x060A24B0, `BUP_Write` with the
directory entry (a fresh date).

Callers: **TitleMain_reg `sub_0602B22C`** (every entry to the title:
after the ranking's naming, the options, a game abandoned), the
in-game option boxes `sub_0603A0EA` (the player-count box), 0x0603AB88
(the settings column) and 0x0603DF10 (the mode box) (docs/hud_boxes.md
6). The ranking update `sub_0603360C` marks every entry's player byte
0xFF before its insertion (docs/rank.md 2), so the tables' player bytes
are 0 in the defaults and 0xFF after the first game over.

## 4. The port

- `lp_game` carries the saved state: `option[13]`, `rank[3][5]`
  (`lp_rank_t` with the player byte), `furthest[4]`, `bgm_choice`,
  `free_pic`, `free_stage[4]`, `free_sel`, `save_crc`; the classic
  scene reads the shuffle strength, the time limit, the tile set and
  the boxes option from it (the defaults until ConfMain is ported).
- `LP_GameSaveLoad` at boot (`platform/lp_main.c`): the defaults, the
  SRAM block read (`LP_SaveRead`: a "SHTT" magic, the length 210, then
  the record at SRAM offset 8), taken when its CRC matches; no block:
  the defaults written at once, as the original creates the file.
- `LP_GameSaveStore` at the title's entry (`LP_SceneTitle`): pack, CRC,
  nothing written when the CRC equals `save_crc`, else the record
  behind the header (`LP_SaveWrite` writes the header last, so a power
  cut mid-write leaves the previous block absent rather than torn --
  the reference backend's rule; the original would leave the old file).
- The record's bytes are the original's, so `bizhawk`'s backup dump of
  a Saturn save could be compared byte for byte (the CRC, the options,
  the tables); not done: the port's tables were checked against the
  ranking screen instead.

## Open

- `sub_060336F8`'s carried values (0x060A24B4..: the scores carried
  between stages, not saved).
- The in-game option boxes' saves happen in the port only through the
  title (the boxes that change options are not ported).
