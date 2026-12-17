DownscaleEffectApp
==================

DownscaleEffectApp is a sample application that demonstrates the Downscale feature of the NVIDIA
Video Effects SDK. It reads a video or image, produces the downscaled rungs with the AI downscaler,
and writes or displays the result. Command-line arguments are enumerated by executing
`DownscaleEffectApp.exe --help` (on Windows) or `./DownscaleEffectApp --help` (on Linux).

Downscale produces a ladder of five rungs from one input, at 1/1.5, 1/2, 1/3, 1/4 and 1/6 of the
input size. With `--scale=0` (the default) all five rungs come from a single `NvVFX_Run`, written to
`NVVFX_OUTPUT_IMAGE_0` to `NVVFX_OUTPUT_IMAGE_4`. With `--scale` set to one ratio only that rung
is produced, into `NVVFX_OUTPUT_IMAGE_0`.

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

Run the generated launcher from the directory containing `DownscaleEffectApp`.

Windows:

```powershell
.\run_downscaleeffectapp.bat
```

Linux:

```bash
./run_downscaleeffectapp.sh
```

The launcher processes the bundled `input_downscale.mp4` and writes the full ladder as
`output_1.5x.mp4`, `output_2x.mp4`, `output_3x.mp4`, `output_4x.mp4` and `output_6x.mp4`.

### Webcam mode

From a graphical desktop session, run the webcam launcher in the application directory:

Windows (x64 or ARM64):

```powershell
.\run_downscaleeffectapp_webcam.bat
```

Linux:

```bash
./run_downscaleeffectapp_webcam.sh
```

Both launchers capture a 1280x720 webcam feed with `--webcam --show` and do not save video unless
`--out_prefix` is supplied. Append `--cam_res=<res>` or `--scale=<ratio>` to override the defaults.
To display a file instead, run `DownscaleEffectApp --in_file=<path> --show`.

| Key         | Action                                                       |
|-------------|--------------------------------------------------------------|
| 1 - 5       | Show the 1.5x, 2x, 3x, 4x or 6x rung.                        |
| E / e       | Toggle between the AI rung and an OpenCV Lanczos4 resize.    |
| Q / q / Esc | Quit.                                                        |

The toggle changes only the view; processing and any saved output are unchanged.

Required Features
-----------------
This app requires the following features to be installed. Make sure to install them using
*install_feature.ps1* (Windows) or *install_feature.sh* (Linux) in your VFX SDK features directory
before building it.

- nvVFXDownscale

Downscale Application Command-Line Reference
--------------------------------------------

| Argument                       | Description                                                       |
|--------------------------------|-------------------------------------------------------------------|
| `--in_file=<path>`             | Input video or image, 640x360 to 7680x4320 (alias `--in`).        |
| `--webcam`                     | Use a webcam as the input; implies `--show`.                      |
| `--cam_res=[WWWx]HHH`          | Webcam resolution as height or width x height; default 1280x720.  |
| `--out_prefix=<path>`          | Writes `<prefix>_<rung>.<ext>`, or `.png` for an image input.     |
| `--scale=<0\|1.5\|2\|3\|4\|6>` | `0` = all five rungs (default); otherwise only that rung.         |
| `--lanczos`                    | Also write `<prefix>_<rung>_lanczos.*` (OpenCV Lanczos4) for A/B. |
| `--show`                       | Display a rung while processing; saving a file is optional.       |
| `--max_frames=<n>`             | Stop after `n` frames; default `0` processes the whole clip.      |
| `--model_dir=<path>`           | Directory containing the downscale `.trtpkg` engines.             |
| `--codec=<fourcc>`             | Output FourCC; default `H264` on Linux, `avc1` on Windows.        |
| `--ext=<extension>`            | Output video container extension; default `mp4`.                  |
| `--use_pinned_memory`          | Use `NVCV_CPU_PINNED` (page-locked) memory for input and output images. Recommended on WoA (iGPU systems; shared CPU/GPU memory) to avoid extra host↔device copies. Default is false.  |
| `--progress`                   | Show percent-complete progress.                                   |
| `--debug`                      | Print extra debugging information.                                |
| `--verbose`                    | Show verbose output (alias `-v`).                                 |
| `--log=<file>`                 | Log to a file, "stderr" (default), or "".                         |
| `--log_level=<n>`              | `0` fatal, `1` error (default), `2` warning, `3` info.            |
| `--cache_dir=<path>`           | TRT-RTX cache directory; default `model_dir/cache`.               |
| `--cache_mode=(0\|1\|2)`       | TRT-RTX cache mode: `0` auto (default), `1` disabled, `2` force.  |
| `--help`                       | Display command-line help (alias `-?`).                           |

For lossless output, use `--codec=FFV1 --ext=avi`.

Notes
-----

- The default input is `input_downscale.mp4`, copied beside the application during the build. It is
  an 852x480, 60 FPS clip, so the rungs are 568x320 down to 142x80. The feature is aimed at 4K
  sources; pass your own clip with `--in_file` to see the full-size ladder.
- Input sizes from 640x360 to 7680x4320 are accepted. Each rung is the input size divided by the
  ratio, rounded up (for example 1280x720 at 1.5x gives 854x480).
- The app prints the `NvVFX_Run` time per frame (average and best, excluding the first frame).
- Output is written through OpenCV's `VideoWriter`, which selects the pixel format from the chosen
  codec and build. With its FFmpeg backend (the Linux samples), a rung with an odd width or height is
  written rounded down to even, as H.264 4:2:0 requires (for example 427x240 is written as 426x240).
  The rung produced by the SDK, and image output, keep the exact size.
- The effect operates on RGBA U8 on the GPU; the app converts the decoded frames automatically.
- Prefer `--use_pinned_memory` on WoA (iGPU systems; shared CPU/GPU memory) to avoid extra
  host↔device copies.
