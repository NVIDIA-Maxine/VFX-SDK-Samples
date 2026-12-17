/*
 * SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "nvCVOpenCV.h"
#include "nvVFXDownscale.h"
#include "nvVideoEffects.h"
#include "opencv2/opencv.hpp"
#include "unicodeUtf8Utils.h"
#include "imageIO.h"

#ifdef _MSC_VER
#define strcasecmp _stricmp
#endif  // _MSC_VER

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// Macros                                                                                                           ///
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

#define BAIL_IF_ERR(err) \
  do {                   \
    if (0 != (err)) {    \
      goto bail;         \
    }                    \
  } while (0)
#define NVCV_ERR_HELP 411

#ifdef _WIN32
#define DEFAULT_CODEC "avc1"
#else  // !_WIN32
#define DEFAULT_CODEC "H264"
#endif  // _WIN32

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// Constants                                                                                                        ///
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

static constexpr int kNumRungs = 5;
//! Downscale ratio of each rung, in output-selector order.
static constexpr float kRungScales[kNumRungs] = {1.5f, 2.f, 3.f, 4.f, 6.f};
static const char* const kRungNames[kNumRungs] = {"1.5x", "2x", "3x", "4x", "6x"};
static const char* const kRungSelectors[kNumRungs] = {NVVFX_OUTPUT_IMAGE_0, NVVFX_OUTPUT_IMAGE_1, NVVFX_OUTPUT_IMAGE_2,
                                                      NVVFX_OUTPUT_IMAGE_3, NVVFX_OUTPUT_IMAGE_4};

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// Global variables                                                                                                 ///
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

// NOLINTBEGIN(readability-identifier-naming)
bool FLAG_debug = false;
bool FLAG_verbose = false;
bool FLAG_progress = false;
bool FLAG_show = false;
bool FLAG_lanczos = false;
bool FLAG_webcam = false;
bool FLAG_use_pinned_memory = false;
int FLAG_log_level = NVCV_LOG_ERROR;
int FLAG_max_frames = 0;
float FLAG_scale = 0.f;
std::string FLAG_codec = DEFAULT_CODEC;
std::string FLAG_ext = "mp4";
std::string FLAG_in_file;
std::string FLAG_cam_res = "1280x720";
std::string FLAG_out_prefix;
std::string FLAG_model_dir;
std::string FLAG_cache_dir;
int FLAG_cache_mode = 0;
std::string FLAG_log = "stderr";
// NOLINTEND(readability-identifier-naming)

char* g_nvVFXSDKPath = nullptr;  // NOLINT(readability-identifier-naming)

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// Command line                                                                                                     ///
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

static bool GetFlagArgVal(const char* flag, const char* arg, const char** val) {
  if (*arg != '-') return false;
  while (*++arg == '-') continue;
  const char* s = strchr(arg, '=');
  if (s == NULL) {
    if (strcmp(flag, arg) != 0) return false;
    *val = nullptr;
    return true;
  }
  size_t n = s - arg;
  if ((strlen(flag) != n) || (strncmp(flag, arg, n) != 0)) return false;
  *val = s + 1;
  return true;
}

static bool GetFlagArgVal(const char* flag, const char* arg, std::string* val) {
  const char* val_str;
  if (!GetFlagArgVal(flag, arg, &val_str)) return false;
  val->assign(val_str ? val_str : "");
  return true;
}

static bool GetFlagArgVal(const char* flag, const char* arg, bool* val) {
  const char* val_str;
  bool success = GetFlagArgVal(flag, arg, &val_str);
  if (success) {
    *val = (val_str == nullptr || strcasecmp(val_str, "true") == 0 || strcasecmp(val_str, "on") == 0 ||
            strcasecmp(val_str, "yes") == 0 || strcasecmp(val_str, "1") == 0);
  }
  return success;
}

static bool GetFlagArgVal(const char* flag, const char* arg, int* val, bool* bad_val) {
  const char* val_str;
  if (!GetFlagArgVal(flag, arg, &val_str)) return false;
  char* end = nullptr;
  if (val_str) *val = static_cast<int>(strtol(val_str, &end, 10));
  if (!val_str || end == val_str || *end != '\0') {
    printf("Invalid value for --%s: \"%s\"\n", flag, val_str ? val_str : "");
    *bad_val = true;
  }
  return true;
}

static bool GetFlagArgVal(const char* flag, const char* arg, float* val, bool* bad_val) {
  const char* val_str;
  if (!GetFlagArgVal(flag, arg, &val_str)) return false;
  char* end = nullptr;
  if (val_str) *val = strtof(val_str, &end);
  if (!val_str || end == val_str || *end != '\0') {
    printf("Invalid value for --%s: \"%s\"\n", flag, val_str ? val_str : "");
    *bad_val = true;
  }
  return true;
}

static void Usage() {
  printf(
      "DownscaleEffectApp [args ...]\n"
      "  where args is:\n"
      "  --in_file=<path>           input video or image, 640x360 to 7680x4320 (alias --in)\n"
      "  --webcam                   use a webcam as the input (implies --show)\n"
      "  --cam_res=[WWWx]HHH        webcam resolution as height or width x height (default 1280x720)\n"
      "  --out_prefix=<path>        output prefix; writes <prefix>_<rung>.<ext> (or .png for an image input)\n"
      "  --scale=<0|1.5|2|3|4|6>    0 = full ladder, all five rungs in one run (default); otherwise one rung\n"
      "  --lanczos                  also write <prefix>_<rung>_lanczos.* made with OpenCV Lanczos4, for A/B\n"
      "  --show                     display a rung; keys 1-5 pick the rung, E toggles DL/Lanczos, Q/Esc quits\n"
      "  --max_frames=<N>           stop after N frames (default 0 = whole clip)\n"
      "  --model_dir=<path>         directory containing the downscale .trtpkg engines\n"
      "  --codec=<fourcc>           fourcc of the output codec (default " DEFAULT_CODEC
      "); use --codec=FFV1 --ext=avi for lossless\n"
      "  --ext=<extension>          output video container extension (default mp4)\n"
      "  --use_pinned_memory        use NVCV_CPU_PINNED memory for the input and output images\n"
      "  --progress                 show percent-complete progress\n"
      "  --debug                    print extra debugging information\n"
      "  --verbose                  verbose output (alias -v)\n"
      "  --log=<file>               log SDK errors to a file, \"stderr\" or \"\" (default stderr)\n"
      "  --log_level=<N>            log level: {0,1,2,3} = {FATAL,ERROR,WARNING,INFO} (default 1)\n"
      "  --cache_dir=<path>         TRT-RTX cache directory (default: model_dir/cache) [TRT-RTX only]\n"
      "  --cache_mode=(0|1|2)       TRT-RTX cache mode: 0=Auto, 1=Disabled, 2=ForceRegenerate (default 0) [TRT-RTX "
      "only]\n"
      "  --help                     print this message (alias -?)\n");
}

static int ParseMyArgs(int argc, char** argv) {
  bool bad_val = false;
  for (--argc, ++argv; argc--; ++argv) {
    bool help;
    const char* arg = *argv;
    if (arg[0] != '-') {
      continue;
    } else if ((arg[1] == '-') &&                                                    //
               (GetFlagArgVal("debug", arg, &FLAG_debug) ||                          //
                GetFlagArgVal("verbose", arg, &FLAG_verbose) ||                      //
                GetFlagArgVal("in", arg, &FLAG_in_file) ||                           //
                GetFlagArgVal("in_file", arg, &FLAG_in_file) ||                      //
                GetFlagArgVal("webcam", arg, &FLAG_webcam) ||                        //
                GetFlagArgVal("cam_res", arg, &FLAG_cam_res) ||                      //
                GetFlagArgVal("out_prefix", arg, &FLAG_out_prefix) ||                //
                GetFlagArgVal("scale", arg, &FLAG_scale, &bad_val) ||                //
                GetFlagArgVal("lanczos", arg, &FLAG_lanczos) ||                      //
                GetFlagArgVal("show", arg, &FLAG_show) ||                            //
                GetFlagArgVal("max_frames", arg, &FLAG_max_frames, &bad_val) ||      //
                GetFlagArgVal("model_dir", arg, &FLAG_model_dir) ||                  //
                GetFlagArgVal("codec", arg, &FLAG_codec) ||                          //
                GetFlagArgVal("ext", arg, &FLAG_ext) ||                              //
                GetFlagArgVal("use_pinned_memory", arg, &FLAG_use_pinned_memory) ||  //
                GetFlagArgVal("progress", arg, &FLAG_progress) ||                    //
                GetFlagArgVal("log", arg, &FLAG_log) ||                              //
                GetFlagArgVal("log_level", arg, &FLAG_log_level, &bad_val) ||        //
                GetFlagArgVal("cache_dir", arg, &FLAG_cache_dir) ||                  //
                GetFlagArgVal("cache_mode", arg, &FLAG_cache_mode, &bad_val))) {
      continue;
    } else if (GetFlagArgVal("help", arg, &help) || strcmp(arg, "-?") == 0) {
      return NVCV_ERR_HELP;
    } else if (strcmp(arg, "-v") == 0) {
      FLAG_verbose = true;
    } else {
      printf("Unknown flag ignored: \"%s\"\n", arg);
    }
  }
  return bad_val ? 1 : 0;
}

static int StringToFourcc(const std::string& str) {
  union Chint {
    int i;
    char c[4];
  };
  Chint x = {0};
  for (int n = (str.size() < 4) ? static_cast<int>(str.size()) : 4; n--;) x.c[n] = str[n];
  return x.i;
}

static bool IsImageFile(const std::string& path) {
  const size_t dot = path.find_last_of('.');
  if (dot == std::string::npos) return false;
  std::string ext = path.substr(dot + 1);
  for (char& c : ext) c = static_cast<char>(tolower(c));
  return ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "bmp" || ext == "tif" || ext == "tiff";
}

//! Input extent accepted by the Downscale effect.
static const int kMinInputWidth = 640;
static const int kMinInputHeight = 360;
static const int kMaxInputWidth = 7680;
static const int kMaxInputHeight = 4320;

//! Extent of a rung: the input extent divided by scale, rounded up.
static void RungSize(unsigned in_width, unsigned in_height, float scale, unsigned* out_width, unsigned* out_height) {
  const unsigned twice = static_cast<unsigned>(scale * 2.f + 0.5f);
  *out_width = (2 * in_width + twice - 1) / twice;
  *out_height = (2 * in_height + twice - 1) / twice;
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// Application                                                                                                      ///
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

class FXApp {
 public:
  ~FXApp() {
    CloseWriters();
    NvVFX_DestroyEffect(m_effect);
    if (m_stream) NvVFX_CudaStreamDestroy(m_stream);
    NvCVImage_Dealloc(&m_srcGpu);
    for (NvCVImage& img : m_dstGpu) NvCVImage_Dealloc(&img);
    NvCVImage_Dealloc(&m_temp);
  }

  NvCV_Status CreateEffect();
  int Process();

 private:
  NvCV_Status Setup(unsigned width, unsigned height);
  NvCV_Status RunFrame(const cv::Mat& frame, double* run_ms);
  bool OpenWriters(double fps);
  bool OpenWriter(cv::VideoWriter* writer, const std::string& file, double fps, const cv::Size& size);
  bool CloseWriters();
  bool WriteOutputs(const cv::Mat& frame, bool is_image);
  bool Show(const cv::Mat& frame);

  NvVFX_Handle m_effect = nullptr;
  CUstream m_stream = nullptr;
  std::vector<int> m_rungs;  //!< Rung indices produced by this run, in output order.
  NvCVImage m_srcGpu{};
  NvCVImage m_dstGpu[kNumRungs]{};
  NvCVImage m_temp{};
  cv::Mat m_dstMat[kNumRungs];
  cv::VideoWriter m_writer[kNumRungs];
  cv::VideoWriter m_lanczosWriter[kNumRungs];
  std::vector<std::pair<std::string, std::string>> m_renames;  //!< (temporary, final) names of written videos.
  int m_showRung = 1;
  bool m_showDl = true;
};

NvCV_Status FXApp::CreateEffect() {
  NvCV_Status err;
  BAIL_IF_ERR(err = NvVFX_CreateEffect(NVVFX_FX_DOWNSCALE, &m_effect));
  BAIL_IF_ERR(err = NvVFX_CudaStreamCreate(&m_stream));
  BAIL_IF_ERR(err = NvVFX_SetCudaStream(m_effect, NVVFX_CUDA_STREAM, m_stream));
  if (!FLAG_model_dir.empty()) BAIL_IF_ERR(err = NvVFX_SetString(m_effect, NVVFX_MODEL_DIRECTORY, FLAG_model_dir.c_str()));
  if (!FLAG_cache_dir.empty())
    BAIL_IF_ERR(err = NvVFX_SetString(m_effect, NVVFX_MODEL_CACHE_DIRECTORY, FLAG_cache_dir.c_str()));
  BAIL_IF_ERR(err = NvVFX_SetU32(m_effect, NVVFX_MODEL_CACHE_MODE, static_cast<unsigned>(FLAG_cache_mode)));
  BAIL_IF_ERR(err = NvVFX_SetF32(m_effect, NVVFX_SCALE, FLAG_scale));
bail:
  return err;
}

NvCV_Status FXApp::Setup(unsigned width, unsigned height) {
  NvCV_Status err;
  const unsigned io_mem_space = FLAG_use_pinned_memory ? NVCV_CPU_PINNED : NVCV_CUDA;
  m_rungs.clear();
  for (int rung = 0; rung < kNumRungs; ++rung)
    if (FLAG_scale == 0.f || FLAG_scale == kRungScales[rung]) m_rungs.push_back(rung);

  BAIL_IF_ERR(err = NvCVImage_Alloc(&m_srcGpu, width, height, NVCV_RGBA, NVCV_U8, NVCV_CHUNKY, io_mem_space, 1));
  BAIL_IF_ERR(err = NvVFX_SetImage(m_effect, NVVFX_INPUT_IMAGE, &m_srcGpu));
  for (size_t k = 0; k < m_rungs.size(); ++k) {
    const int rung = m_rungs[k];
    unsigned out_width, out_height;
    RungSize(width, height, kRungScales[rung], &out_width, &out_height);
    BAIL_IF_ERR(err = NvCVImage_Alloc(&m_dstGpu[rung], out_width, out_height, NVCV_RGBA, NVCV_U8, NVCV_CHUNKY,
                                      io_mem_space, 1));
    // In single-rung mode the selected rung is always written to NVVFX_OUTPUT_IMAGE_0.
    BAIL_IF_ERR(err = NvVFX_SetImage(m_effect, FLAG_scale == 0.f ? kRungSelectors[rung] : NVVFX_OUTPUT_IMAGE_0,
                                     &m_dstGpu[rung]));
    m_dstMat[rung].create(out_height, out_width, CV_8UC3);
  }
  if (FLAG_scale != 0.f) m_showRung = m_rungs[0];

  {
    const auto t0 = std::chrono::steady_clock::now();
    BAIL_IF_ERR(err = NvVFX_Load(m_effect));
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    printf("Loaded %zu engine(s) for %ux%u in %.0f ms\n", m_rungs.size(), width, height, ms);
  }
bail:
  return err;
}

NvCV_Status FXApp::RunFrame(const cv::Mat& frame, double* run_ms) {
  NvCV_Status err;
  NvCVImage src_wrap;
  NVWrapperForCVMat(&frame, &src_wrap);
  BAIL_IF_ERR(err = NvCVImage_Transfer(&src_wrap, &m_srcGpu, 1.f, m_stream, &m_temp));
  BAIL_IF_ERR(err = NvVFX_CudaStreamSynchronize(m_stream));
  {
    const auto t0 = std::chrono::steady_clock::now();
    BAIL_IF_ERR(err = NvVFX_Run(m_effect, 0));
    BAIL_IF_ERR(err = NvVFX_CudaStreamSynchronize(m_stream));
    *run_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  }
  for (int rung : m_rungs) {
    NvCVImage dst_wrap;
    NVWrapperForCVMat(&m_dstMat[rung], &dst_wrap);
    BAIL_IF_ERR(err = NvCVImage_Transfer(&m_dstGpu[rung], &dst_wrap, 1.f, m_stream, &m_temp));
  }
  err = NvVFX_CudaStreamSynchronize(m_stream);
bail:
  return err;
}

bool FXApp::OpenWriters(double fps) {
  for (int rung : m_rungs) {
    const cv::Size size(m_dstMat[rung].cols, m_dstMat[rung].rows);
    const std::string base = FLAG_out_prefix + "_" + kRungNames[rung];
    if (!OpenWriter(&m_writer[rung], base + "." + FLAG_ext, fps, size)) return false;
    if (FLAG_lanczos && !OpenWriter(&m_lanczosWriter[rung], base + "_lanczos." + FLAG_ext, fps, size)) return false;
  }
  return true;
}

bool FXApp::OpenWriter(cv::VideoWriter* writer, const std::string& file, double fps, const cv::Size& size) {
  bool needs_rename = false;
  const std::string native = Utf8ToAnsiWritePath(file.c_str(), &needs_rename);
  if (native.empty()) {
    printf("Error: could not write \"%s\": the path cannot be expressed in the system code page\n", file.c_str());
    return false;
  }
  if (!writer->open(native, StringToFourcc(FLAG_codec), fps, size)) {
    if (std::ifstream(native, std::ios::binary | std::ios::ate).tellg() == 0) std::remove(native.c_str());
    printf("Error: could not open \"%s\" (%dx%d, %.2f fps, %s); try --codec=FFV1 --ext=avi\n", file.c_str(),
           size.width, size.height, fps, FLAG_codec.c_str());
    return false;
  }
  if (needs_rename) m_renames.emplace_back(native, file);
  return true;
}

//! Close the video writers and give files written under a temporary name their requested name.
bool FXApp::CloseWriters() {
  for (cv::VideoWriter& writer : m_writer) writer.release();
  for (cv::VideoWriter& writer : m_lanczosWriter) writer.release();
  bool ok = true;
  for (const auto& names : m_renames) {
    if (!AnsiRenameToUtf8(names.first.c_str(), names.second.c_str())) {
      // Keep the written video under its temporary name rather than delete the only copy.
      printf("Error: could not rename \"%s\" to \"%s\"; the output is left in \"%s\"\n", names.first.c_str(),
             names.second.c_str(), names.first.c_str());
      ok = false;
    }
  }
  m_renames.clear();
  return ok;
}

bool FXApp::WriteOutputs(const cv::Mat& frame, bool is_image) {
  for (int rung : m_rungs) {
    const std::string base = FLAG_out_prefix + "_" + kRungNames[rung];
    cv::Mat lanczos;
    if (FLAG_lanczos) cv::resize(frame, lanczos, m_dstMat[rung].size(), 0, 0, cv::INTER_LANCZOS4);
    if (is_image) {
      if (!WriteImage(base + ".png", m_dstMat[rung])) {
        printf("Error: could not write \"%s.png\"\n", base.c_str());
        return false;
      }
      if (FLAG_lanczos && !WriteImage(base + "_lanczos.png", lanczos)) {
        printf("Error: could not write \"%s_lanczos.png\"\n", base.c_str());
        return false;
      }
      printf("  wrote %s.png (%dx%d)\n", base.c_str(), m_dstMat[rung].cols, m_dstMat[rung].rows);
    } else {
      m_writer[rung].write(m_dstMat[rung]);
      if (FLAG_lanczos) m_lanczosWriter[rung].write(lanczos);
    }
  }
  return true;
}

//! Show the selected rung; returns false when the user quits.
bool FXApp::Show(const cv::Mat& frame) {
  cv::Mat view;
  if (m_showDl) {
    view = m_dstMat[m_showRung];
  } else {
    cv::resize(frame, view, m_dstMat[m_showRung].size(), 0, 0, cv::INTER_LANCZOS4);
  }
  char title[160];
  snprintf(title, sizeof(title), "%s %s (%dx%d) | 1-5: rung  E: DL/Lanczos  Q: quit",
           m_showDl ? "NvVFX Downscale" : "Lanczos4", kRungNames[m_showRung], view.cols, view.rows);
  cv::imshow("Downscale", view);
  cv::setWindowTitle("Downscale", title);
  const int key = cv::waitKey(1);
  if (key == 'e' || key == 'E') m_showDl = !m_showDl;
  if (key >= '1' && key <= '5') {
    const int rung = key - '1';
    for (int r : m_rungs)
      if (r == rung) m_showRung = rung;
  }
  return !(key == 'q' || key == 'Q' || key == 27);
}

//! Open webcam 0 at --cam_res; returns false if the camera is missing or rejects the resolution.
static bool OpenCamera(cv::VideoCapture& cap) {
#ifdef _WIN32
  if (!cap.open(0, cv::CAP_DSHOW)) return false;
#else
  if (!cap.open(0)) return false;
#endif
  char* end = nullptr;
  int width = static_cast<int>(strtol(FLAG_cam_res.c_str(), &end, 10));
  int height = 0;
  if (width <= 0) return true;
  if (*end == 'x' || *end == 'X') {
    height = static_cast<int>(strtol(end + 1, nullptr, 10));
  } else {
    height = width;
    width = static_cast<int>(height * (16. / 9.) + .5);
  }
  cap.set(cv::CAP_PROP_FRAME_WIDTH, width);
  cap.set(cv::CAP_PROP_FRAME_HEIGHT, height);
  if (width != cap.get(cv::CAP_PROP_FRAME_WIDTH) || height != cap.get(cv::CAP_PROP_FRAME_HEIGHT)) {
    printf("Error: camera does not support %dx%d\n", width, height);
    return false;
  }
  return true;
}

int FXApp::Process() try {
  const bool is_image = !FLAG_webcam && IsImageFile(FLAG_in_file);
  const std::string in_name = FLAG_webcam ? "webcam" : FLAG_in_file;
  TempFileRemover in_link;
  cv::VideoCapture reader;
  cv::Mat frame;
  double fps = 30.;
  long long frame_count = 1;
  if (FLAG_webcam) {
    if (!OpenCamera(reader) || !reader.read(frame)) {
      printf("Error: could not open the webcam\n");
      return 1;
    }
    fps = reader.get(cv::CAP_PROP_FPS);
    if (fps <= 0.) fps = 30.;
    frame_count = FLAG_max_frames;
  } else if (is_image) {
    frame = ReadImage(FLAG_in_file);
    if (frame.empty()) {
      printf("Error: could not read image \"%s\"\n", FLAG_in_file.c_str());
      return 1;
    }
  } else {
    const std::string in_path = Utf8ToAnsiPath(FLAG_in_file.c_str(), &in_link.name);
    if (in_path.empty()) {
      printf("Error: could not read video \"%s\": the path cannot be expressed in the system code page\n",
             FLAG_in_file.c_str());
      return 1;
    }
    if (!reader.open(in_path) || !reader.read(frame)) {
      printf("Error: could not read video \"%s\"\n", FLAG_in_file.c_str());
      return 1;
    }
    fps = reader.get(cv::CAP_PROP_FPS);
    if (fps <= 0.) fps = 30.;
    frame_count = static_cast<long long>(reader.get(cv::CAP_PROP_FRAME_COUNT));
    if (FLAG_max_frames > 0 && frame_count > FLAG_max_frames) frame_count = FLAG_max_frames;
  }
  printf("Input  %s: %dx%d%s\n", in_name.c_str(), frame.cols, frame.rows,
         is_image || FLAG_webcam
             ? ""
             : (", " + std::to_string(frame_count) + " frames @ " + std::to_string(fps) + " fps").c_str());
  if (frame.cols < kMinInputWidth || frame.rows < kMinInputHeight || frame.cols > kMaxInputWidth ||
      frame.rows > kMaxInputHeight) {
    printf("Error: input %dx%d is outside the supported range %dx%d to %dx%d\n", frame.cols, frame.rows,
           kMinInputWidth, kMinInputHeight, kMaxInputWidth, kMaxInputHeight);
    return 1;
  }

  NvCV_Status err = Setup(frame.cols, frame.rows);
  if (err != NVCV_SUCCESS) {
    printf("Error: %s\n", NvCV_GetErrorStringFromCode(err));
    return 1;
  }
  for (int rung : m_rungs) printf("  rung %-4s -> %dx%d\n", kRungNames[rung], m_dstMat[rung].cols, m_dstMat[rung].rows);
  if (!FLAG_out_prefix.empty() && !is_image && !OpenWriters(fps)) return 1;

  double total_ms = 0., min_ms = 1e30;
  long long n = 0;
  bool quit = false;
  for (;;) {
    double run_ms = 0.;
    err = RunFrame(frame, &run_ms);
    if (err != NVCV_SUCCESS) {
      printf("Error: %s\n", NvCV_GetErrorStringFromCode(err));
      return 1;
    }
    if (n > 0 || is_image) {  // The first video frame includes one-time warm-up.
      total_ms += run_ms;
      if (run_ms < min_ms) min_ms = run_ms;
    }
    ++n;
    if (!FLAG_out_prefix.empty() && !WriteOutputs(frame, is_image)) return 1;
    if (FLAG_show && !Show(frame)) {
      quit = true;
      break;
    }
    if (FLAG_progress && frame_count > 0) fprintf(stderr, "\r%3.0f%%", 100. * n / frame_count);
    if (is_image || (FLAG_max_frames > 0 && n >= FLAG_max_frames) || !reader.read(frame)) break;
  }
  if (FLAG_progress) fprintf(stderr, "\n");
  if (is_image && FLAG_show && !quit) {
    while (Show(frame)) continue;
  }
  if (!CloseWriters()) return 1;

  const long long timed = is_image ? n : n - 1;
  if (timed > 0)
    printf("Processed %lld frame(s): NvVFX_Run average %.2f ms, best %.2f ms (%.0f fps)\n", n, total_ms / timed,
           min_ms, 1000. * timed / total_ms);
  return 0;
} catch (const cv::Exception& e) {
  std::cerr << "OpenCV: " << e.what() << std::endl;
  return 1;
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// Main                                                                                                             ///
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

static int SamplesMain(int argc, char** argv) {
  int num_errors = ParseMyArgs(argc, argv);
  if (num_errors == NVCV_ERR_HELP) {
    Usage();
    return 0;
  }
  if (FLAG_debug || FLAG_verbose) printf("Running DownscaleEffectApp\n");
  NvVFX_ConfigureLogger(FLAG_log_level, FLAG_log.c_str(), nullptr, nullptr);

  if (FLAG_webcam) FLAG_show = true;
  if (FLAG_in_file.empty() && !FLAG_webcam) {
    std::cerr << "Please specify --in_file=XXX or --webcam\n";
    ++num_errors;
  }
  if (FLAG_out_prefix.empty() && !FLAG_show) {
    std::cerr << "Please specify --out_prefix=XXX or --show\n";
    ++num_errors;
  }
  if (num_errors) {
    Usage();
    return 1;
  }

  FXApp app;
  NvCV_Status err = app.CreateEffect();
  if (err != NVCV_SUCCESS) {
    std::cerr << "Error creating effect: " << NvCV_GetErrorStringFromCode(err) << std::endl;
    return 1;
  }
  return app.Process();
}

#ifdef _WIN32
int wmain(int argc, wchar_t* wide_argv[]) {
  std::vector<std::string> utf8_args(argc);
  std::vector<char*> utf8_argv(argc);
  for (int i = 0; i < argc; ++i) {
    utf8_args[i] = WideToUtf8(wide_argv[i]);
    utf8_argv[i] = &utf8_args[i][0];
  }
  return SamplesMain(argc, utf8_argv.data());
}
#else
int main(int argc, char** argv) { return SamplesMain(argc, argv); }
#endif
