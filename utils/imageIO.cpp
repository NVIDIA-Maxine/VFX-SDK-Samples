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

#include "imageIO.h"

#include <stdio.h>

#include <exception>
#include <limits>
#include <memory>
#include <vector>

#include "unicodeUtf8Utils.h"

namespace {

struct FileCloser {
  void operator()(FILE* fp) const {
    if (fp) fclose(fp);
  }
};
typedef std::unique_ptr<FILE, FileCloser> FilePtr;

// Size of a regular file in bytes, or -1 if it cannot be determined.
long long FileSize(FILE* fp) {
#ifdef _WIN32
  if (_fseeki64(fp, 0, SEEK_END) != 0) return -1;
  const long long size = _ftelli64(fp);
  if (_fseeki64(fp, 0, SEEK_SET) != 0) return -1;
#else
  if (fseeko(fp, 0, SEEK_END) != 0) return -1;
  const long long size = ftello(fp);
  if (fseeko(fp, 0, SEEK_SET) != 0) return -1;
#endif
  return size;
}

// True if `path` has a file extension: a '.' after the last directory separator, e.g. not "images.png/out".
bool HasExtension(const std::string& path, size_t* dot) {
  const size_t slash = path.find_last_of("\\/");
  *dot = path.find_last_of('.');
  return *dot != std::string::npos && (slash == std::string::npos || *dot > slash);
}

}  // namespace

cv::Mat ReadImage(const std::string& path, int flags) {
  FilePtr fp(Utf8FileOpen(path.c_str(), "rb"));
  if (!fp) return cv::Mat();

  // Read the whole file with one allocation and one read, and refuse to decode a partial read.
  const long long size = FileSize(fp.get());
  if (size <= 0 || static_cast<unsigned long long>(size) > std::numeric_limits<size_t>::max()) return cv::Mat();
  std::vector<uchar> data;
  try {
    data.resize(static_cast<size_t>(size));
  } catch (const std::exception&) {
    return cv::Mat();
  }
  if (fread(data.data(), 1, data.size(), fp.get()) != data.size() || ferror(fp.get())) return cv::Mat();

  try {
    return cv::imdecode(data, flags);
  } catch (const cv::Exception&) {
    return cv::Mat();  // cv::imread also reports a decoder exception as an empty image
  }
}

bool WriteImage(const std::string& path, const cv::Mat& image) {
  size_t dot;
  if (!HasExtension(path, &dot)) return false;

  std::vector<uchar> data;
  try {
    if (!cv::imencode(path.substr(dot), image, data) || data.empty()) return false;
  } catch (const cv::Exception&) {
    return false;  // e.g. no encoder for the extension
  }

  FilePtr fp(Utf8FileOpen(path.c_str(), "wb"));
  if (!fp) return false;
  const bool ok = fwrite(data.data(), 1, data.size(), fp.get()) == data.size();
  return (0 == fclose(fp.release())) && ok;
}
