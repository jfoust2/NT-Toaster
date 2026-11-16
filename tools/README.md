# NT-Toaster tools

| Program | Build | What it does |
| --- | --- | --- |
| `fxrender.exe` | `build_fxrender.bat` | Renders an effect field script (`.fxs`) through libtoastercard to frames. |
| `fsfile_test.exe` | `build_fsfile_test.bat` | Exercises the framestore file reader/writer. |
| `toaster-ndi.exe` | `build_toaster_ndi.bat` | The NDI side of WinUAE's Toaster card: reads Program and Preview frames and the sound that follows Program on stdin (WinUAE's `toaster_ndi=Name` feeds it: TCF1 picture records, TCA1 sound records) and puts them on the network as the NDI sources "Name Program" (with the sound) and "Name Preview" through `shell/nt_ndi.c` and the NDI runtime (NDI Tools from ndi.video). Copy it beside winuae64.exe. `--list` names the NDI sources on the network, `--grab SOURCE out.ppm` saves one frame of a source and reports how much sound came with it: a loop test. |

| `remote/nttoaster.py` | (Python) | The client of NT-Toaster's remote port (`shell/REMOTE.md`): a library (`Toaster().grid('A31')`) and a command line (`nttoaster.py GRID A31`, `get program.png now.png`, `put logo.png framestores/017.png`, `--tm` for the 1991 ToastMaster framing, `--serial COM3` for a cable). |

`toaster-ndi` is a separate program on purpose: WinUAE is GPL and the NDI runtime is not, so WinUAE only writes frames to a pipe and knows nothing of NDI. Without the helper WinUAE still shows its Program and Preview windows, and `toaster_record=file.mp4` / `toaster_stream=url` (Program through ffmpeg) work regardless.
