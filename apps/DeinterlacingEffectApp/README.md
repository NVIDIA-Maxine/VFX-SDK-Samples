DeinterlacingEffectApp
=====================

DeinterlacingEffectApp is a sample application that demonstrates the Video Deinterlacing feature of
the NVIDIA Video Effects SDK. It reads an interlaced video file, reconstructs a progressive video,
and writes or displays the result. Command-line arguments are enumerated by executing
`DeinterlacingEffectApp.exe --help` (on Windows) or `./DeinterlacingEffectApp --help` (on Linux).

Video Deinterlacing is a temporal effect: each progressive output frame is reconstructed from three
consecutive woven interlaced frames (previous / current / next), supplied via `NVVFX_INPUT_IMAGE_0`,
`NVVFX_INPUT_IMAGE_1` and `NVVFX_INPUT_IMAGE_2`. The application owns the sliding window; at the
clip boundaries the missing neighbour is clamped to the current frame.

Quickstart
----------

This section provides an end-to-end overview of the setup required to build and run this sample
application. Complete each step in order for your target platform before proceeding to the detailed
sections below.

### Before you begin

Complete the following prerequisites in order. For platform-specific steps, use the link that
matches your target operating system. Use the online doc version corresponding to your SDK version
(default to "latest").

1. **Verify hardware and software requirements.**
   - Windows: [Get Started on Windows](https://docs.nvidia.com/maxine/vfx/latest/WindowsVFXSDK/GetStartedonWindows.html)
   - Linux: [Get Started on Linux](https://docs.nvidia.com/maxine/vfx/latest/LinuxVFXSDK/GetStartedonLinux.html)

   > **Note:** The Get Started pages linked above define the SDK-wide baseline. Individual features
   > may impose additional NVIDIA hardware and driver requirements beyond this baseline. Review the
   > feature-specific notes later in this README before deploying.

2. **Download and install the VFX SDK Core and the required feature.**
   - Windows: [Install the VFX SDK (Windows)](https://docs.nvidia.com/maxine/vfx/latest/WindowsVFXSDK/InstalltheVFXSDK.html)
   - Linux: [Install the VFX SDK (Linux)](https://docs.nvidia.com/maxine/vfx/latest/LinuxVFXSDK/InstalltheVFXSDK.html)
3. **Download the sample application source code and build the samples.**
   - Source: [NVIDIA-Maxine/VFX-SDK-Samples on GitHub](https://github.com/NVIDIA-Maxine/VFX-SDK-Samples)
4. **Run the sample application.**
   - Reference: see the remainder of this README for the supported command-line arguments and
     expected behavior.

### Running the sample application

Run the generated launcher from the directory containing `DeinterlacingEffectApp`.

Windows:

```powershell
.\run_deinterlacingeffectapp_video.bat
```

Linux:

```bash
./run_deinterlacingeffectapp_video.sh
```

The launcher processes the bundled `input_deinterlace.mp4` using TFF field order and writes
`output.mp4`. The default FIELD mode produces two progressive frames per input frame at twice the
input frame rate while preserving the input duration.

### Display while processing

From a graphical desktop session, run the live launcher in the application directory:

Windows (x64 or ARM64):

```powershell
.\run_deinterlacingeffectapp_live.bat
```

Linux:

```bash
./run_deinterlacingeffectapp_live.sh
```

Both launchers use `--show` and do not save video unless `--out_file` is supplied.
Append `--in_file=<path>`, `--field_order=tff|bff` or `--mode=frame|field` to override
the defaults. Display follows processing speed, not the source frame rate.

| Key         | Action                                                      |
|-------------|-------------------------------------------------------------|
| E / e       | Toggle between input and deinterlaced output in one window. |
| Q / q / Esc | Quit.                                                       |

The toggle changes only the view; processing and any saved output are unchanged.


Required Features
-----------------
This app requires the following features to be installed. Make sure to install them using
*install_feature.ps1* (Windows) or *install_feature.sh* (Linux) in your VFX SDK features directory
before building it.

- nvVFXVideoDeinterlacing

Additional Dependencies
-----------------------

The sample application supports Linux x86_64, Windows x64, and Windows on Arm (ARM64). The
platform-specific notes below describe video-backend dependencies; they do not limit the platforms
supported by the Video Deinterlacing feature.

### Linux x86_64

Install the FFmpeg command-line tools and libraries:

```bash
sudo apt install ffmpeg
```

### Windows x64

For OpenCV 3.4.6 builds, install the matching FFmpeg backend to read the bundled HEVC 4:4:4
`input_deinterlace.mp4` sample:

1. Download `opencv-3.4.6-vc14_vc15.exe` from https://sourceforge.net/projects/opencvlibrary/files/3.4.6/opencv-3.4.6-vc14_vc15.exe/download.
2. Run the downloaded executable to extract the OpenCV files.
3. Locate `opencv_ffmpeg346_64.dll` under `opencv\build\bin`.
4. Copy `opencv_ffmpeg346_64.dll` into the runtime directory containing `opencv_world346.dll`
   (`external\opencv\x64\bin` in the public samples).

These OpenCV instructions apply to Windows x64 builds using OpenCV 3.4.6. Other OpenCV versions require the matching backend library; for Windows on ARM, see the next section.

### Windows on Arm (ARM64)

There are no prebuilt OpenCV binaries with FFmpeg support for Windows on ARM, so OpenCV FFMPEG plugin has to be built from source on an ARM64 machine. 
[`external/README.md`](../../external/README.md) walks through the build step by step -- clone OpenCV, unpack the `winarm64` FFmpeg, configure with the native ARM64 toolchain, build, and deploy. `external/build-opencv-arm64.ps1` automates all of it.

Deinterlacing Application Command-Line Reference
-----------------------------------------------

| Argument                   | Description                                                |
|----------------------------|------------------------------------------------------------|
| `--in_file=<path>`         | Interlaced input video (alias `--in`).                     |
| `--out_file=<path>`        | Progressive output video (alias `--out`).                  |
| `--show`                   | Display input/output; saving a file is optional.           |
| `--field_order=<tff\|bff>` | Top-field-first or bottom-field-first; default `tff`.      |
| `--mode=<frame\|field>`    | Output mode; default `field`. See output timing below.     |
| `--model_dir=<path>`       | Directory containing the deinterlace `.trtpkg` engines.    |
| `--codec=<fourcc>`         | Output FourCC; default `H264` on Linux, `avc1` on Windows. |
| `--use_pinned_memory`      | Use `NVCV_CPU_PINNED` (page-locked) memory for input and output images. Recommended on WoA (iGPU systems; shared CPU/GPU memory) to avoid extra host↔device copies. Default is false. |
| `--progress`               | Show percent-complete progress.                            |
| `--verbose={true\|false}`  | Show verbose output (alias `-v`).                          |
| `--log=<file>`             | Log to a file, "stderr" (default), or "".                  |
| `--log_level=<n>`          | `0` fatal, `1` error (default), `2` warning, `3` info.     |
| `--cache_dir=<path>`       | TRT-RTX cache directory; default `model_dir/cache`.        |
| `--cache_mode=(0\|1\|2)`   | TRT-RTX cache policy; default `0`. See cache modes below.  |
| `--async`                  | Run asynchronously; see synchronization below.             |
| `--help`                   | Display command-line help (alias `-?`).                    |

Output timing: `frame` emits the dominant field instant at the input frame rate. `field`
emits both field instants at twice the input frame rate. Both modes retain the input duration.

Synchronization: `--async` calls `NvVFX_Run` asynchronously. This single-buffer sample
synchronizes before consuming output or reusing its buffers.

Cache modes (TRT-RTX only): `0` = Auto, `1` = Disabled, `2` = ForceRegenerate.

Notes
-----

- The default input is `input_deinterlace.mp4`, copied beside the application during the build.
  It contains 1346 woven TFF frames at 1704x960 and 30 FPS in an HEVC 4:4:4 file. Use
  `--field_order=tff`; the fields are woven into frame-coded pictures, not signalled as codec
  fields.
  FIELD mode produces 2692 progressive frames at 60 FPS with the same duration as the input.
  Edit the generated launcher to use another input.
- Output is written through OpenCV's `VideoWriter`, which selects the pixel format from the chosen
  codec and build. It is normally `yuv420p`, but this is not guaranteed; if you need a specific
  pixel format, transcode the result (for example `ffmpeg -i out.mp4 -pix_fmt yuv420p final.mp4`).
- Input and output dimensions match 1:1 (no scaling).
- Supported sizes run from 128x256 up to 1920x1080, with width a multiple of 4 and height a
  multiple of 8 (the frame is split into two fields, and the field height must be a multiple of 4).
  A size outside that is rejected at load time with a message naming the constraint.
- `--field_order=bff` uses the same trained model by mirroring the field-row phase before inference
  and mirroring the prediction back afterward; no separate BFF model is needed.
- The effect operates on RGB; the app converts the decoded frames to/from the model's RGB layout
  automatically.
- The app carries no 10-bit/P010 path, and does not preserve colour primaries, transfer, matrix,
  range or the source PTS/DTS. It is a demonstration of the effect, not a transcoder.
