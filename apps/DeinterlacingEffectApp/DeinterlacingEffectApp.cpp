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

#include <iostream>
#include <string>
#include <vector>

#include "nvCVOpenCV.h"
#include "nvVFXVideoDeinterlacing.h"
#include "nvVideoEffects.h"
#include "opencv2/opencv.hpp"
#include "unicodeUtf8Utils.h"

#ifdef _MSC_VER
#define strcasecmp _stricmp
#include <Windows.h>
#else  // !_MSC_VER
#include <sys/stat.h>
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
#define BAIL_IF_NULL(x, err, code)          \
  do {                                      \
    if (static_cast<void*>(x) == nullptr) { \
      err = code;                           \
      goto bail;                            \
    }                                       \
  } while (0)
#define NVCV_ERR_HELP 411

#ifdef _WIN32
#define DEFAULT_CODEC "avc1"
#else  // !_WIN32
#define DEFAULT_CODEC "H264"
#endif  // _WIN32

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// Types                                                                                                            ///
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

struct VideoInfo {
  int codec;
  int width;
  int height;
  double frame_rate;
  long long frame_count;
};

class FXApp {
 public:
  enum Err {
    errQuit = +1,
    errFlag = +2,
    errRead = +3,
    errWrite = +4,
    errNone = NVCV_SUCCESS,
    errGeneral = NVCV_ERR_GENERAL,
    errParameter = NVCV_ERR_PARAMETER,
    errMissingInput = NVCV_ERR_MISSINGINPUT,
  };

  FXApp() = default;
  ~FXApp() {
    NvVFX_DestroyEffect(m_effect);
    if (m_stream) NvVFX_CudaStreamDestroy(m_stream);
    NvCVImage_Dealloc(&m_previous);
    NvCVImage_Dealloc(&m_current);
    NvCVImage_Dealloc(&m_next);
    NvCVImage_Dealloc(&m_destinationBuffer);
    NvCVImage_Dealloc(&m_destinationBuffer1);
    NvCVImage_Dealloc(&m_temporaryVfx);
  }

  //! Return whether the sample is configured to emit one frame per field.
  static bool isFieldMode();  // NOLINT(readability-identifier-naming): SDK query-method naming exception.

  //! Create and configure the VideoFX effect.
  //! \param[in] effect_selector Selector passed to NvVFX_CreateEffect.
  //! \param[in] model_dir Directory containing the encrypted models.
  //! \return Application status.
  Err CreateEffect(const char* effect_selector, const char* model_dir);

  //! Process an interlaced input clip and write progressive output.
  //! \param[in] input_file Input video path.
  //! \param[in] output_file Output video path.
  //! \return Application status.
  Err ProcessMovie(const char* input_file, const char* output_file);

  //! Return the text associated with an application status.
  //! \param[in] code Application status.
  //! \return Static error text.
  const char* ErrorStringFromCode(Err code);

 private:
  //! Allocate staging and temporal buffers for the input geometry.
  NvCV_Status AllocBuffers(unsigned width, unsigned height);
  //! Convert the decoded BGR U8 staging image to normalized RGB F32 planar.
  NvCV_Status UploadTo(NvCVImage* destination);
  //! Copy an image on the configured CUDA stream.
  NvCV_Status CopyImage(const NvCVImage* source, NvCVImage* destination);
  //! Map an SDK status to the application's error type.
  Err AppErrFromVfxStatus(NvCV_Status status) { return static_cast<Err>(status); }
  NvVFX_Handle m_effect = nullptr;
  CUstream m_stream = nullptr;
  cv::Mat m_sourceImage;        //!< BGR U8 staging for the just-read frame.
  cv::Mat m_destinationImage;   //!< BGR U8 progressive result for writing.
  cv::Mat m_destinationImage1;  //!< BGR U8 second progressive result; FIELD mode only.
  NvCVImage m_sourceVfx{};
  NvCVImage m_destinationVfx{};
  NvCVImage m_destinationVfx1{};
  NvCVImage m_previous{};            //!< RGB F32 planar previous temporal input.
  NvCVImage m_current{};             //!< RGB F32 planar current temporal input.
  NvCVImage m_next{};                //!< RGB F32 planar next temporal input.
  NvCVImage m_destinationBuffer{};   //!< First output field instant.
  NvCVImage m_destinationBuffer1{};  //!< Second output field instant; FIELD mode only.
  NvCVImage m_temporaryVfx{};
  bool m_inited = false;
};

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// Static declarations                                                                                              ///
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

//! Match a command-line flag and expose its optional value.
//! \param[in] flag Flag name without leading dashes.
//! \param[in] arg Command-line argument to inspect.
//! \param[out] val Value after '=', or nullptr when the matched flag has no value.
//! \return True if the argument matches the flag.
static bool GetFlagArgVal(const char* flag, const char* arg, const char** val);

//! Read a matching flag's string value, using an empty string when no value is given.
static bool GetFlagArgVal(const char* flag, const char* arg, std::string* val);

//! Read a matching boolean flag; a flag without a value means true.
static bool GetFlagArgVal(const char* flag, const char* arg, bool* val);

//! Read a matching flag's long integer value, leaving val unchanged if no value is given.
static bool GetFlagArgVal(const char* flag, const char* arg, long* val);

//! Read a matching flag's integer value, leaving val unchanged if no value is given.
static bool GetFlagArgVal(const char* flag, const char* arg, int* val);

//! Read a matching flag's unsigned value, leaving val unchanged if no value is given.
static bool GetFlagArgVal(const char* flag, const char* arg, unsigned* val);

//! Print command-line usage and defaults.
static void Usage();

//! Populate command-line flags; return the error count or NVCV_ERR_HELP.
static int ParseMyArgs(int argc, char** argv);

//! Format seconds as hours:minutes:seconds in a static buffer overwritten by the next call.
static const char* DurationString(double seconds);

//! Read video properties and print them with file_name when verbose output is enabled.
static void GetVideoInfo(cv::VideoCapture& reader, const char* file_name, VideoInfo* info);

//! Pack up to four characters into a FourCC, padding missing characters with zero.
static int StringToFourcc(const std::string& str);

//! Parse arguments and process the input video; return zero on success or an application error.
static int SamplesMain(int argc, char** argv);

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// Global variables                                                                                                 ///
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

// FLAG_ is the SDK sample/test flag naming convention.
// NOLINTBEGIN(readability-identifier-naming)
bool FLAG_verbose = false;
bool FLAG_progress = false;
bool FLAG_use_pinned_memory = false;
bool FLAG_async = false;
bool FLAG_show = false;
int FLAG_log_level = NVCV_LOG_ERROR;
std::string FLAG_codec = DEFAULT_CODEC;
std::string FLAG_in_file;
std::string FLAG_out_file;
std::string FLAG_model_dir;
std::string FLAG_log = "stderr";
std::string FLAG_cache_dir;
std::string FLAG_field_order = "tff";
std::string FLAG_mode = "field";
unsigned int FLAG_cache_mode = 0;
// NOLINTEND(readability-identifier-naming)

// SDK override used by the OTA proxy.
char* g_nvVFXSDKPath = nullptr;  // NOLINT(readability-identifier-naming)

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// Static definitions                                                                                               ///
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

static bool GetFlagArgVal(const char* flag, const char* arg, long* val) {
  const char* val_str;
  bool success = GetFlagArgVal(flag, arg, &val_str);
  if (success && val_str) *val = strtol(val_str, nullptr, 10);
  return success;
}

static bool GetFlagArgVal(const char* flag, const char* arg, int* val) {
  const char* val_str;
  bool success = GetFlagArgVal(flag, arg, &val_str);
  if (success && val_str) *val = static_cast<int>(strtol(val_str, nullptr, 10));
  return success;
}

static bool GetFlagArgVal(const char* flag, const char* arg, unsigned* val) {
  const char* val_str;
  bool success = GetFlagArgVal(flag, arg, &val_str);
  if (success && val_str) *val = static_cast<unsigned>(strtoul(val_str, nullptr, 10));
  return success;
}

static void Usage() {
  printf(
      "DeinterlacingEffectApp [args ...]\n"
      "  where args is:\n"
      "  --in_file=<path>           input interlaced video file (alias --in)\n"
      "  --out_file=<path>          output progressive video file (alias --out)\n"
      "  --show                     display input and output during inference; out_file is optional\n"
      "                             E toggles input/output in one window; Q/Esc quits.\n"
      "  --field_order=<tff|bff>    field dominance of the source (top/bottom-field-first; default tff)\n"
      "  --mode=<frame|field>       output rate: frame = one output per input frame at the dominant\n"
      "                             field's instant; field = one output per field, so the output has\n"
      "                             twice the frame count and twice the input FPS (default)\n"
      "  --model_dir=<path>         path to the directory that contains the deinterlace .trtpkg engine(s)\n"
      "  --codec=<fourcc>           the fourcc code for the output codec (default " DEFAULT_CODEC
      ")\n"
      "  --use_pinned_memory        use NVCV_CPU_PINNED host buffers for the model I/O\n"
      "  --progress                 show percent-complete progress\n"
      "  --verbose                  verbose output (alias -v)\n"
      "  --log=<file>               log SDK messages to a file, \"stderr\" or \"\" (default stderr)\n"
      "  --log_level=<N>            log level: {0,1,2,3} = {FATAL,ERROR,WARNING,INFO} (default 1)\n"
      "  --cache_dir=<path>         TRT-RTX cache directory (default: model_dir/cache) [TRT-RTX only]\n"
      "  --cache_mode=(0|1|2)       TRT-RTX cache mode: 0=Auto, 1=Disabled, 2=ForceRegenerate (default 0) [TRT-RTX "
      "only]\n"
      "  --async                    pass async=true to NvVFX_Run: enqueue and return instead of\n"
      "                             waiting inside NvVFX_Run. This single-buffer sample still\n"
      "                             synchronizes before consuming output or reusing buffers\n"
      "  --help                     print this message (alias -?)\n");
}

static int ParseMyArgs(int argc, char** argv) {
  int errs = 0;
  for (--argc, ++argv; argc--; ++argv) {
    bool help;
    const char* arg = *argv;
    if (arg[0] != '-') {
      continue;
    } else if ((arg[1] == '-') &&                                                    //
               (GetFlagArgVal("verbose", arg, &FLAG_verbose) ||                      //
                GetFlagArgVal("in", arg, &FLAG_in_file) ||                           //
                GetFlagArgVal("in_file", arg, &FLAG_in_file) ||                      //
                GetFlagArgVal("out", arg, &FLAG_out_file) ||                         //
                GetFlagArgVal("out_file", arg, &FLAG_out_file) ||                    //
                GetFlagArgVal("field_order", arg, &FLAG_field_order) ||              //
                GetFlagArgVal("mode", arg, &FLAG_mode) ||                            //
                GetFlagArgVal("model_dir", arg, &FLAG_model_dir) ||                  //
                GetFlagArgVal("codec", arg, &FLAG_codec) ||                          //
                GetFlagArgVal("use_pinned_memory", arg, &FLAG_use_pinned_memory) ||  //
                GetFlagArgVal("progress", arg, &FLAG_progress) ||                    //
                GetFlagArgVal("log", arg, &FLAG_log) ||                              //
                GetFlagArgVal("log_level", arg, &FLAG_log_level) ||                  //
                GetFlagArgVal("cache_dir", arg, &FLAG_cache_dir) ||                  //
                GetFlagArgVal("cache_mode", arg, &FLAG_cache_mode) ||                //
                GetFlagArgVal("async", arg, &FLAG_async) ||                          //
                GetFlagArgVal("show", arg, &FLAG_show))) {
      continue;
    } else if (GetFlagArgVal("help", arg, &help)) {
      return NVCV_ERR_HELP;
    } else if (strcmp(arg, "-?") == 0) {
      return NVCV_ERR_HELP;
    } else if (arg[1] != '-') {
      for (++arg; *arg; ++arg) {
        if (*arg == 'v') {
          FLAG_verbose = true;
        } else {
          printf("Unknown flag ignored: \"-%c\"\n", *arg);
        }
      }
      continue;
    } else {
      printf("Unknown flag ignored: \"%s\"\n", arg);
    }
  }
  return errs;
}

static const char* DurationString(double seconds) {
  static char buf[16];
  int hours = static_cast<int>(seconds / 3600.);
  seconds -= hours * 3600.;
  int minutes = static_cast<int>(seconds / 60.);
  seconds -= minutes * 60.;
  snprintf(buf, sizeof(buf), "%02d:%02d:%06.3f", hours, minutes, seconds);
  return buf;
}

static void GetVideoInfo(cv::VideoCapture& reader, const char* file_name, VideoInfo* info) {
  info->codec = static_cast<int>(reader.get(cv::CAP_PROP_FOURCC));
  info->width = static_cast<int>(reader.get(cv::CAP_PROP_FRAME_WIDTH));
  info->height = static_cast<int>(reader.get(cv::CAP_PROP_FRAME_HEIGHT));
  info->frame_rate = reader.get(cv::CAP_PROP_FPS);
  info->frame_count = static_cast<long long>(reader.get(cv::CAP_PROP_FRAME_COUNT));
  if (FLAG_verbose) {
    const char* duration = info->frame_rate > 0. ? DurationString(info->frame_count / info->frame_rate) : "unknown";
    printf(
        "       file \"%s\"\n"
        "      codec %.4s\n"
        "      width %4d\n"
        "     height %4d\n"
        " frame rate %.3f\n"
        "frame count %4lld\n"
        "   duration %s\n",
        file_name, reinterpret_cast<char*>(&info->codec), info->width, info->height, info->frame_rate,
        info->frame_count, duration);
  }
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

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// Member definitions                                                                                               ///
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

bool FXApp::isFieldMode() { return FLAG_mode == "field"; }

const char* FXApp::ErrorStringFromCode(Err code) {
  struct LutEntry {
    Err code;
    const char* str;
  };
  static const LutEntry kLut[] = {
      {errRead, "There was a problem reading a file"},
      {errWrite, "There was a problem writing a file"},
      {errQuit, "The user chose to quit the application"},
      {errFlag, "There was a problem with the command-line arguments"},
  };
  if (static_cast<int>(code) <= 0) return NvCV_GetErrorStringFromCode(static_cast<NvCV_Status>(code));
  for (const LutEntry* p = kLut; p != &kLut[sizeof(kLut) / sizeof(kLut[0])]; ++p)
    if (p->code == code) return p->str;
  return "UNKNOWN ERROR";
}

FXApp::Err FXApp::CreateEffect(const char* effect_selector, const char* model_dir) {
  NvCV_Status vfx_err;
  BAIL_IF_ERR(vfx_err = NvVFX_CreateEffect(effect_selector, &m_effect));
  BAIL_IF_ERR(vfx_err = NvVFX_CudaStreamCreate(&m_stream));
  BAIL_IF_ERR(vfx_err = NvVFX_SetCudaStream(m_effect, NVVFX_CUDA_STREAM, m_stream));
  if (model_dir[0] != '\0') {
    BAIL_IF_ERR(vfx_err = NvVFX_SetString(m_effect, NVVFX_MODEL_DIRECTORY, model_dir));
  }
  if (!FLAG_cache_dir.empty())
    BAIL_IF_ERR(vfx_err = NvVFX_SetString(m_effect, NVVFX_MODEL_CACHE_DIRECTORY, FLAG_cache_dir.c_str()));
  BAIL_IF_ERR(vfx_err = NvVFX_SetU32(m_effect, NVVFX_MODEL_CACHE_MODE, FLAG_cache_mode));

  BAIL_IF_ERR(vfx_err = NvVFX_SetU32(m_effect, NVVFX_DEINTERLACE_FIELD_ORDER,
                                     (FLAG_field_order == "bff") ? NVVFX_DEINTERLACE_BFF : NVVFX_DEINTERLACE_TFF));

  BAIL_IF_ERR(vfx_err = NvVFX_SetU32(m_effect, NVVFX_MODE,
                                     isFieldMode() ? NVVFX_DEINTERLACE_MODE_FIELD : NVVFX_DEINTERLACE_MODE_FRAME));
bail:
  return AppErrFromVfxStatus(vfx_err);
}

NvCV_Status FXApp::AllocBuffers(unsigned width, unsigned height) {
  NvCV_Status vfx_err = NVCV_SUCCESS;
  if (m_inited) return NVCV_SUCCESS;

  const unsigned mem_space = FLAG_use_pinned_memory ? NVCV_CPU_PINNED : NVCV_GPU;

  m_sourceImage.create(height, width, CV_8UC3);
  BAIL_IF_NULL(m_sourceImage.data, vfx_err, NVCV_ERR_MEMORY);
  m_destinationImage.create(height, width, CV_8UC3);
  BAIL_IF_NULL(m_destinationImage.data, vfx_err, NVCV_ERR_MEMORY);

  NVWrapperForCVMat(&m_sourceImage, &m_sourceVfx);            // BGR U8 chunky alias of the staging Mat.
  NVWrapperForCVMat(&m_destinationImage, &m_destinationVfx);  // BGR U8 chunky alias of the result Mat.

  BAIL_IF_ERR(vfx_err = NvCVImage_Alloc(&m_previous, width, height, NVCV_RGB, NVCV_F32, NVCV_PLANAR, mem_space, 1));
  BAIL_IF_ERR(vfx_err = NvCVImage_Alloc(&m_current, width, height, NVCV_RGB, NVCV_F32, NVCV_PLANAR, mem_space, 1));
  BAIL_IF_ERR(vfx_err = NvCVImage_Alloc(&m_next, width, height, NVCV_RGB, NVCV_F32, NVCV_PLANAR, mem_space, 1));
  BAIL_IF_ERR(vfx_err =
                  NvCVImage_Alloc(&m_destinationBuffer, width, height, NVCV_RGB, NVCV_F32, NVCV_PLANAR, mem_space, 1));
  if (isFieldMode()) {
    m_destinationImage1.create(height, width, CV_8UC3);
    BAIL_IF_NULL(m_destinationImage1.data, vfx_err, NVCV_ERR_MEMORY);
    NVWrapperForCVMat(&m_destinationImage1, &m_destinationVfx1);
    BAIL_IF_ERR(
        vfx_err = NvCVImage_Alloc(&m_destinationBuffer1, width, height, NVCV_RGB, NVCV_F32, NVCV_PLANAR, mem_space, 1));
  }

  BAIL_IF_ERR(vfx_err = NvCVImage_Alloc(&m_temporaryVfx, width, height, NVCV_RGB, NVCV_F32, NVCV_PLANAR, NVCV_GPU, 0));

  m_inited = true;
bail:
  return vfx_err;
}

NvCV_Status FXApp::UploadTo(NvCVImage* destination) {
  return NvCVImage_Transfer(&m_sourceVfx, destination, 1.f / 255.f, m_stream, &m_temporaryVfx);
}

NvCV_Status FXApp::CopyImage(const NvCVImage* source, NvCVImage* destination) {
  return NvCVImage_Transfer(source, destination, 1.f, m_stream, &m_temporaryVfx);
}

FXApp::Err FXApp::ProcessMovie(const char* input_file, const char* output_file) {
  bool ok;
  bool got_next = false;
  TempFileRemover input_link;
  cv::VideoCapture reader;
  cv::VideoWriter writer;
  NvCV_Status vfx_err = NVCV_SUCCESS;
  Err read_err = errNone;  // Set when the failure is an input error that has no NvCV_Status
  VideoInfo info;
  cv::Mat display_current, display_next;
  bool show_effect = true;
  std::string native_output;  // Name the writer uses; renamed to output_file at the end if they differ.
  bool rename_output = false;

  if (input_file && !input_file[0]) input_file = nullptr;
  if (!input_file) {
    printf("Error: no input file\n");
    return errRead;
  }
  const std::string native_input = Utf8ToAnsiPath(input_file, &input_link.name);
  if (native_input.empty()) {
    printf("Error: Could not open video: \"%s\": the path cannot be expressed in the system code page\n", input_file);
    return errRead;
  }
  reader.open(native_input);
  if (!reader.isOpened()) {
    printf("Error: Could not open video: \"%s\"\n", input_file);
    return errRead;
  }

  GetVideoInfo(reader, input_file, &info);
  if (info.width <= 0 || info.height <= 0 || info.frame_rate <= 0.) {
    printf("Error: invalid input geometry or frame rate\n");
    return errRead;
  }

  BAIL_IF_ERR(vfx_err = AllocBuffers(info.width, info.height));

  if (output_file && !output_file[0]) output_file = nullptr;
  if (output_file) {
    // Match FFmpeg deinterlacing cadence: one output per frame or one output per field.
    const double output_rate = info.frame_rate * (isFieldMode() ? 2.0 : 1.0);
    native_output = Utf8ToAnsiWritePath(output_file, &rename_output);
    ok = !native_output.empty() &&
         writer.open(native_output, StringToFourcc(FLAG_codec), output_rate, cv::Size(info.width, info.height));
    if (!ok) {
      if (rename_output) TempFileRemover{native_output};
      rename_output = false;
      printf("Cannot open \"%s\" for video writing\n", output_file);
      return errWrite;
    }
  }

  BAIL_IF_ERR(vfx_err = NvVFX_SetImage(m_effect, NVVFX_INPUT_IMAGE_0, &m_previous));
  BAIL_IF_ERR(vfx_err = NvVFX_SetImage(m_effect, NVVFX_INPUT_IMAGE_1, &m_current));
  BAIL_IF_ERR(vfx_err = NvVFX_SetImage(m_effect, NVVFX_INPUT_IMAGE_2, &m_next));
  BAIL_IF_ERR(vfx_err = NvVFX_SetImage(m_effect, NVVFX_OUTPUT_IMAGE, &m_destinationBuffer));
  if (isFieldMode()) BAIL_IF_ERR(vfx_err = NvVFX_SetImage(m_effect, NVVFX_OUTPUT_IMAGE_1, &m_destinationBuffer1));

  // Declare geometry before loading; image bindings do not select the engine.
  BAIL_IF_ERR(vfx_err = NvVFX_SetU32(m_effect, NVVFX_INPUT_WIDTH, static_cast<unsigned>(info.width)));
  BAIL_IF_ERR(vfx_err = NvVFX_SetU32(m_effect, NVVFX_INPUT_HEIGHT, static_cast<unsigned>(info.height)));
  BAIL_IF_ERR(vfx_err = NvVFX_Load(m_effect));

  // Clamp missing neighbors to the first/last available frame.
  if (!reader.read(m_sourceImage)) {
    printf("Error: input has no frames\n");
    read_err = errRead;
    goto bail;  // Not a direct return: the writer is open, and bail: closes it and renames a temporary output.
  }
  BAIL_IF_ERR(vfx_err = UploadTo(&m_current));
  if (FLAG_show) display_current = m_sourceImage.clone();
  BAIL_IF_ERR(vfx_err = CopyImage(&m_current, &m_previous));
  got_next = reader.read(m_sourceImage);
  BAIL_IF_ERR(vfx_err = got_next ? UploadTo(&m_next) : CopyImage(&m_current, &m_next));
  if (FLAG_show && got_next) display_next = m_sourceImage.clone();

  for (long long k = 0;; ++k) {
    BAIL_IF_ERR(vfx_err = NvVFX_Run(m_effect, FLAG_async));
    if (FLAG_async && FLAG_use_pinned_memory) BAIL_IF_ERR(vfx_err = NvVFX_CudaStreamSynchronize(m_stream));
    BAIL_IF_ERR(vfx_err =
                    NvCVImage_Transfer(&m_destinationBuffer, &m_destinationVfx, 255.f, m_stream, &m_temporaryVfx));
    if (isFieldMode()) {
      BAIL_IF_ERR(vfx_err =
                      NvCVImage_Transfer(&m_destinationBuffer1, &m_destinationVfx1, 255.f, m_stream, &m_temporaryVfx));
    }
    BAIL_IF_ERR(vfx_err = NvVFX_CudaStreamSynchronize(m_stream));
    if (output_file) {
      try {
        writer.write(m_destinationImage);
        if (isFieldMode()) writer.write(m_destinationImage1);
      } catch (const cv::Exception& e) {
        std::cerr << "OpenCV video write: " << e.what() << std::endl;
        vfx_err = NVCV_ERR_GENERAL;
        goto bail;
      }
    }
    if (FLAG_show) {
      try {
        bool quit = false;
        for (int field = 0; field < (isFieldMode() ? 2 : 1); ++field) {
          const cv::Mat& output = field ? m_destinationImage1 : m_destinationImage;
          cv::imshow("Output", show_effect ? output : display_current);
          cv::setWindowTitle("Output", show_effect ? "nvDeinterlace ON | E: toggle | Q/Esc: quit"
                                                   : "nvDeinterlace OFF (input) | E: toggle | Q/Esc: quit");
          const int key = cv::waitKey(1);
          if (key == 'e' || key == 'E') {
            show_effect = !show_effect;
            printf("Display: nvDeinterlace %s\n", show_effect ? "ON" : "OFF (input)");
          }
          if (key == 'q' || key == 'Q' || key == 27) {
            quit = true;
            break;
          }
        }
        if (quit) break;
      } catch (const cv::Exception& e) {
        std::cerr << "OpenCV: " << e.what() << std::endl;
        vfx_err = NVCV_ERR_GENERAL;
        goto bail;
      }
    }
    if (FLAG_progress && info.frame_count > 0)
      fprintf(stderr, "\r%3.0f%%", 100.f * static_cast<float>(k + 1) / static_cast<float>(info.frame_count));

    if (!got_next) break;  // Center k was the last frame; already emitted with next clamped to current.

    // Advance previous <- current <- next; repeat current when no next frame is available.
    BAIL_IF_ERR(vfx_err = CopyImage(&m_current, &m_previous));
    BAIL_IF_ERR(vfx_err = CopyImage(&m_next, &m_current));
    if (FLAG_show) display_current = display_next;
    got_next = reader.read(m_sourceImage);
    BAIL_IF_ERR(vfx_err = got_next ? UploadTo(&m_next) : CopyImage(&m_current, &m_next));
    if (FLAG_show && got_next) display_next = m_sourceImage.clone();
  }

  if (FLAG_progress) fprintf(stderr, "\n");
  reader.release();
  if (output_file) writer.release();
bail:
  if (rename_output) {
    writer.release();
    if (!AnsiRenameToUtf8(native_output.c_str(), output_file)) {
      // Keep the written video under its temporary name rather than delete the only copy.
      printf("Error: could not rename \"%s\" to \"%s\"; the output is left in \"%s\"\n", native_output.c_str(),
             output_file, native_output.c_str());
      if (NVCV_SUCCESS == vfx_err && errNone == read_err) return errWrite;
    }
  }
  if (errNone != read_err) return read_err;
  return AppErrFromVfxStatus(vfx_err);
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// Main                                                                                                             ///
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

static int SamplesMain(int argc, char** argv) {
  FXApp::Err fx_err = FXApp::errNone;
  int num_errors;
  FXApp app;

  num_errors = ParseMyArgs(argc, argv);
  if (num_errors == NVCV_ERR_HELP) {
    Usage();
    return 0;
  }
  if (num_errors) std::cerr << num_errors << " command line syntax problems\n";

  {
    NvCV_Status vfx_err = NvVFX_ConfigureLogger(FLAG_log_level, FLAG_log.c_str(), nullptr, nullptr);
    if (NVCV_SUCCESS != vfx_err)
      printf("%s: while configuring logger to \"%s\"\n", NvCV_GetErrorStringFromCode(vfx_err), FLAG_log.c_str());
  }

  if (FLAG_field_order != "tff" && FLAG_field_order != "bff") {
    std::cerr << "--field_order must be tff or bff\n";
    ++num_errors;
  }
  if (FLAG_mode != "frame" && FLAG_mode != "field") {
    std::cerr << "--mode must be frame or field\n";
    ++num_errors;
  }
  if (FLAG_log_level < NVCV_LOG_FATAL || FLAG_log_level > NVCV_LOG_INFO) {
    std::cerr << "--log_level must be in the range 0 to 3\n";
    ++num_errors;
  }
  if (FLAG_cache_mode > 2) {
    std::cerr << "--cache_mode must be in the range 0 to 2\n";
    ++num_errors;
  }
  if (FLAG_in_file.empty()) {
    std::cerr << "Please specify --in_file=XXX\n";
    ++num_errors;
  }
  if (FLAG_out_file.empty() && !FLAG_show) {
    std::cerr << "Please specify --out_file=XXX or --show\n";
    ++num_errors;
  }

  if (num_errors) {
    Usage();
    fx_err = FXApp::errFlag;
  } else {
    fx_err = app.CreateEffect(NVVFX_FX_VIDEO_DEINTERLACING, FLAG_model_dir.c_str());
    if (FXApp::errNone != fx_err) {
      std::cerr << "Error creating effect\n";
    } else {
      fx_err = app.ProcessMovie(FLAG_in_file.c_str(), FLAG_out_file.c_str());
    }
  }

  if (fx_err) std::cerr << "Error: " << app.ErrorStringFromCode(fx_err) << std::endl;
  return static_cast<int>(fx_err);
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
