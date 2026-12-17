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

#ifndef IMAGE_IO_H_
#define IMAGE_IO_H_

#include <string>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

/// Read an image file given a UTF-8 path.
/// cv::imread opens file names in the ANSI code page on Windows, so the file is read into memory with
/// Utf8FileOpen and decoded with cv::imdecode. On Linux the same code path reads the same image as cv::imread.
/// @param[in] path   UTF-8 file path.
/// @param[in] flags  cv::ImreadModes, as for cv::imread.
/// @return           the image, or an empty matrix if the file cannot be opened, read or decoded.
cv::Mat ReadImage(const std::string& path, int flags = cv::IMREAD_COLOR);

/// Write an image file given a UTF-8 path. The format is chosen from the file extension.
/// cv::imwrite opens file names in the ANSI code page on Windows, so the image is encoded with
/// cv::imencode and written with Utf8FileOpen. On Linux the same code path writes the same file as cv::imwrite.
/// @param[in] path   UTF-8 file path; it must have an extension that OpenCV can encode.
/// @param[in] image  the image to write.
/// @return           true on success; false if the extension is missing or unsupported, the image cannot be
///                   encoded, or the file cannot be written completely. Encoder exceptions (e.g. no encoder
///                   for the extension) are caught and reported as false.
bool WriteImage(const std::string& path, const cv::Mat& image);

#endif  // IMAGE_IO_H_
