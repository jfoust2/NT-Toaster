# Remote control: the Switcher's ARexx verbs over a socket or a serial port

NT-Toaster can be driven the way the Toaster was driven from ARexx in 1990: one short command at a
time, with the Switcher's own vocabulary. The same port also speaks the 1991 **ToastMaster** serial
protocol, so John Foust's "Video Toaster Switcher for Windows" (Visual Basic 1.0 on Windows 3.0,
written for NewTek in October 1991) and anything else built for a ToastMaster link can switch
NT-Toaster unchanged.

## Turning it on

```
nt-toaster --remote 2323                       a TCP listener on 127.0.0.1:2323
nt-toaster --remote 2323 --remote-bind 0.0.0.0 ... reachable from the LAN (anyone on it can switch your show)
nt-toaster --remote-com COM3                   a serial port, 9600 8N1 XON/XOFF (the 1991 settings)
nt-toaster --remote-com COM3,115200            the same, faster
```

or, to have it every time, in `nt-toaster.ini`:

```
remote_port=2323
remote_bind=127.0.0.1
remote_com=
```

The port is off unless one of these says otherwise. The status line names it at start. Up to eight
clients may be connected at once; their commands are executed one at a time on the panel's own thread,
so a remote command is exactly a mouse click.

## Talking to it

Anything that can open a TCP connection will do: `telnet 127.0.0.1 2323`, PowerShell, a batch file with
a small sender, and the helper `tools\remote\nttoaster.py`:

```
python nttoaster.py GRID A31                   select the crouton at grid A, row 3, column 1
python nttoaster.py AUTO                       run it
python nttoaster.py STAT MAIN                  -> 2 (input 2 is on Program; the Switcher's bit map, input 1 = 1)
python nttoaster.py get program.png now.png    a frame of Program
python nttoaster.py put logo.png framestores/017.png     a picture becomes framestore 017
python nttoaster.py --tm GRID,A31              the same command in the ToastMaster framing
```

From Python:

```python
from nttoaster import Toaster
t = Toaster()                                  # 127.0.0.1:2323; Toaster(serial='COM3') for a cable
t.grid('A31'); t.auto()
t.main(2); t.preview(3); t.take()
print(t.stat('MAIN'), t.stat('TEXT'))
t.fres(); t.wait(60)                           # 60 frames after the mark
t('IN', 3, r'C:\clips\intro.mp4')              # any verb, any arguments
t.put('logo.png', 'framestores/017.png'); t.fmld(17); t.main('DV1')
open('now.png', 'wb').write(t.get('program.png'))
```

### Plain lines

One command per line. Words are separated by blanks or commas; double quotes group a word that has
blanks in it. Case does not matter. The answer is one line:

```
OK                      done, nothing to say
OK 2                    done, with a result
ERR busy                not done, and why
OK 462457               a file or a listing follows: exactly that many bytes, then the next answer
```

The connection greets with `ToastMaster> `, the 1991 banner; skip it. `BYE` closes the connection
(so does a plain `QUIT`; the Switcher's QUIT, which shut the Toaster down, is refused).

### The ToastMaster framing (1991)

ToastMaster (`tmx.c`, David Levine, 1991) was the Amiga end of a serial pair: a Mac or PC sent it
commands at 9600 8N1 and it passed them to the Switcher's ARexx port. NT-Toaster answers the same bytes
on the same connection as the plain lines; the first byte of a command tells them apart.

| bytes | meaning | answer |
|---|---|---|
| `ESC` *verb*`,`*arg*`,`*arg* `GS` | a Switcher command (an ARexx call; arguments after commas) | `ESC NAK` on failure, `ESC ACK` on success; a query (STAT, CKGD, RDGD, FMXI, FSCT, MEMC, CK*, KEYP/KEYN, `IN n`, VERSION...) answers `ESC` *result* `ACK`. Action verbs answer a bare ACK, as the real Switcher did; in the plain-line framing they say what they did |
| `SUB` *host line* `EM` | a ToastMaster command (below) | its output, then the prompt `ToastMaster> ` |

ESC = 0x1B, GS = 0x1D, SUB = 0x1A, EM = 0x19, FS = 0x1C, CAN = 0x18, ACK = 0x06, NAK = 0x15.

The host commands, as tmx.c parsed them (several per unit, separated by `;` or newlines; `/*` `*/` comment):

| host command | what it does here |
|---|---|
| `sw` *verb,arg* | a Switcher command, answered like the ESC form |
| `put` *name* | receive a text file: the bytes that follow, up to `FS`; ESC and SUB units in the middle are still executed |
| `put` *name size* | (new) receive exactly *size* bytes: binary files |
| `get` *name* | send the file, then `FS LF`; `CAN` from the far end stops it; `FS` + `can't open` if it is missing |
| `cd` *path*, `pwd`, `dir`, `delete` *name* | inside the sandbox (below) |
| `dos` *cmd* | nothing is executed. `dir`, `type`, `version`, `execute cc` are answered in kind, anything else as "Unknown command"; output ends `FS LF` as tmx.c's did |
| `cc`, `switcher`, `restart`, `beep` | compile (nothing to compile), start the Switcher (it is running), reset, BEL |
| `done` | closes the connection (it quit ToastMaster) |

**The 1991 Switcher for Windows in DOSBox-X** can drive NT-Toaster directly: let the guest's COM2 connect
to the port instead of being a server,

```
serial2 = nullmodem server:127.0.0.1 port:2323 transparent:1
```

(C:\DOSBox-X\vm\ToastMaster\ToastMaster-NT.conf; the Python emulator of the Amiga side is not needed then).
Verified 2026-11-15: the 1991 program's buttons (sources, effects, grid letters, S/M/F, TAKE, AUTO, FREEZE) drive
NT-Toaster; its T-bar sends AUTO, as its source does. `tmtap.py` in that folder logs the traffic between the two.
A real 1991 machine connects through a USB serial adapter and a null-modem cable with `--remote-com`.

## The Switcher's verbs (Toaster 2.0 ARexx, ARexxStuff / ARexx.doc 1991)

Return codes follow the Switcher: 0 = OK, 10 = failure (`ERR` / `NAK`). "busy" means a transition is
running; the panel ignores clicks then too.

| verb | does |
|---|---|
| `M001` `M002` `M003` `M004` `MDV1` `MDV2` `MBKG` | the source on Program (Main) |
| `P001` .. `PBKG` | the source on Preview |
| `O001` .. `OBKG` | the source on the Overlay bus: keyed over Program by its own brightness (2.0 screen; the key comes on in the last mode, white at first) |
| `TAKE` | cut |
| `AUTO` | run the selected effect at its speed; again on a holding effect takes it off |
| `TBAR` *0-512* | move the T-bar: 0 = top (back to Program), 512 = bottom (completes the transition) |
| `SLOW` `MEDM` `FAST` | the speed of the selected effect |
| `FREZ` | toggle FREEZE (grab Program into DV1 and show it) |
| `LVID` `FVID` | force live / frozen |
| `GRID` *A31* | select a crouton: grid letter, row 1-4, column 1-8 (3.1: grids A-I) |
| `CHGR` *A* | show a grid page |
| `CKGD` *A31* | 1 if the crouton exists and is captured, else 0 |
| `RDGD` *A31,S* | the crouton's field count at speed S, M or F |
| `WTGD` | refused: the counts live in the recordings |
| `STAT` *what* | `MAIN` `PREV` `OVLY` (bit maps: input 1 = 1, 2 = 2, 3 = 4, 4 = 8, DV1 = 16, DV2 = 32, BKG = 64), `FREZ` (-1 frozen, 0 live), `TEXT` (the keypad's text), `TBAR` (0-512), `KEYM` (`OFF` `BLACK` `WHITE`), `CLIP`, `SPED` (-1 0 1), `FCNT` (fields), `KNUM` |
| `GOFX` `GOLD` `GOSA` | the keypad's function: effect, framestore load, framestore save (`GOCG`: no CG) |
| `KEYP` `KEYN` `DOEN` | keypad + - and Enter |
| `FMLD` *n* [*bank*] | load framestore *n* (0-999) from `framestores\` into DV1 (or DV2) |
| `FMSV` *n* [*name*] [*bank*] | save DV1 (or DV2) as `framestores\NNN.FS.name` |
| `FMDL` *n*, `FMRN` *n,name*, `FMXI` *n*, `FSCT`, `FSNM` | delete, rename, exists (1/0), count, folder name |
| `NOPR`, `FRES`, `WAIT` *frames* | nothing; set the frame mark; wait until that many frames after the mark (`WAIT GPI` returns at once) |
| `KBLK` `KWHT` `KOFF` | key black (keep the overlay's parts brighter than the clip), key white (keep the darker), off |
| `KEYM` | cycle the key mode: off, black, white |
| `CLIP` *0-257* | the clip level (0 and 257 = off) |
| `MEMC` `MEMF` | free memory, in bytes |
| `CKTP` `CKCG` `CKLW` | 0: no ToasterPaint, CG or LightWave here |
| `PAGE` `BKLD` `LDCG` | fail: no CG |
| `PJLD` `PJSV` `PJDL` `PJRN` `PJDV` `FSDV` | fail: no projects, fixed framestore folder |
| `QUIT` | refused |
| `TOWB` `TOSW` `DISW` `ENSW` `DIIM` `ENIM` `NOMO` `BACK` `BORD` `SGPI` `OGPI` `PJBD` `FSBD` `LDTP` `LDLW` `DPTP` `DPCG` `DPLW` `STTP` | accepted, nothing to do |

## NT-Toaster's own verbs

| verb | does |
|---|---|
| `IN` *n* [*source*] | input 1-4: report its source, or set it (a path, URL, `dshow:Camera`, `desktop`, `window:Title`, `ndi:Name`, or a name inside the data folder such as `media\clip.mp4`) |
| `CARD` [`2000`\|`4000`] | the card and effect set |
| `REC` [`ON`\|`OFF`], `STREAM` [`ON`\|`OFF`\|*url*], `NDI` [`ON`\|`OFF`], `SOUND` [`ON`\|`OFF`] | the outputs |
| `STAT CARD` `PAGE` `CELL` `NAME` `SPEED` `IN1`..`IN4` `DV1` `DV2` `REC` `STREAM` `NDI` `SOUND` `BUSY` `FIELDS` `FRAMES` `CLIENTS` `STATUS` | more state |
| `STATUS`, `VERSION`, `HELP` | the status line; the version; the command list |

## Files

The file verbs live in a sandbox: the data folder (where `nt-toaster.exe` is in a release, the
repository root in the development tree), with `framestores\`, `media\` and `recordings\` beneath it.
Anything inside may be read; only those three folders may be written. Paths with a drive letter or a
device are refused, and `..` cannot climb out.

| verb | does |
|---|---|
| `DIR` [*path*], `CD` *path*, `PWD` | list (folders first, then files with their size), change folder, where am I |
| `TYPE` *file* | the file's bytes |
| `DELETE` *file* | in the writable folders |
| `PUT` *file size* | store the *size* bytes that follow the line. A picture (png, jpg, bmp, tga, gif, tif, ppm, webp) put into `framestores\` is converted to a Toaster 2.0 framestore file: `017.png` becomes `017.FS.Picture`, `017 Tiger.png` becomes `017.FS.Tiger`, `tiger.png` takes the next free number |
| `GET` *file* | the file's bytes. Virtual files are made on the spot: `program.png` `.bmp` `.ppm`, `preview.*`, `panel.bmp`/`.png` (the whole Switcher screen), `dv1.fs` `dv2.fs` (the banks as framestore files), `status.txt` |

So the 1991 workflow, a picture from the PC onto the air, is five lines:

```
PUT framestores/017.png 48213    (+ the bytes)
FMLD 17
PDV1
TAKE
```

## How it is built

`remote.c` owns the transports (a listener thread, one thread per client, a serial thread that reopens the
port when it drops), the two framings, and the sandbox. Everything that touches the Switcher goes through
`shell_remote()` in `nt-toaster.c` by `SendMessage(WM_REMOTE)`, so it runs on the UI thread between two
fields, with the panel's own functions (`select_cell`, `do_auto`, `set_bus`, `do_freeze`, `fs_load_file`...).
`WAIT` is the one verb that sleeps, and it sleeps on the client's thread. Pictures go out as BMP straight
from the display buffers; other formats and the picture import go through the bundled ffmpeg.
