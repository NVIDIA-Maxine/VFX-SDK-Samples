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

#include "unicodeUtf8Utils.h"

#include <chrono>
#include <thread>

#ifdef _WIN32
#include <Windows.h>

#include <cwchar>
#include <random>
#include <vector>

// A hard link shares the read-only attribute with the file it links to, so the attribute is cleared only for
// the time it takes to mark the link for deletion and is then restored for the remaining link.
static bool RemoveFileNative(const char* name) {
  HANDLE file = CreateFileA(name, DELETE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
  FILE_BASIC_INFO basic = {};
  const bool read_only = GetFileInformationByHandleEx(file, FileBasicInfo, &basic, sizeof(basic)) &&
                         (basic.FileAttributes & FILE_ATTRIBUTE_READONLY);
  if (read_only) {
    FILE_BASIC_INFO writable = basic;
    writable.FileAttributes &= ~FILE_ATTRIBUTE_READONLY;
    SetFileInformationByHandle(file, FileBasicInfo, &writable, sizeof(writable));
  }
  FILE_DISPOSITION_INFO disposition = {TRUE};
  const bool removed = SetFileInformationByHandle(file, FileDispositionInfo, &disposition, sizeof(disposition)) != 0;
  if (read_only) SetFileInformationByHandle(file, FileBasicInfo, &basic, sizeof(basic));
  CloseHandle(file);
  return removed;
}
#else
static bool RemoveFileNative(const char* name) { return 0 == remove(name); }
#endif  // _WIN32

TempFileRemover::~TempFileRemover() {
  if (name.empty()) return;
  for (int attempt = 0; attempt < 10 && !RemoveFileNative(name.c_str()); ++attempt)
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

#ifdef _WIN32

std::wstring Utf8ToWide(const char* utf8) {
  int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, nullptr, 0);
  if (len <= 0) return {};
  std::wstring wide(len - 1, L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, &wide[0], len);
  return wide;
}

std::string WideToUtf8(const wchar_t* wide) {
  int len = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
  if (len <= 0) return {};
  std::string utf8(len - 1, '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide, -1, &utf8[0], len, nullptr, nullptr);
  return utf8;
}

FILE* Utf8FileOpen(const char* path, const char* mode) {
  std::wstring wpath = Utf8ToWide(path);
  std::wstring wmode = Utf8ToWide(mode);
  if ((wpath.empty() && path && *path) || (wmode.empty() && mode && *mode)) {
    errno = EILSEQ;
    return nullptr;
  }
  return _wfopen(wpath.c_str(), wmode.c_str());
}

static bool IsAscii(const std::string& s) {
  for (unsigned char c : s)
    if (c >= 0x80) return false;
  return true;
}

// Converts to the ANSI code page only if every character round-trips; returns false otherwise.
static bool WideToAnsiExact(const std::wstring& wide, std::string* ansi) {
  if (GetACP() == CP_UTF8) {
    *ansi = WideToUtf8(wide.c_str());
    return !ansi->empty();
  }
  BOOL used_default = FALSE;
  int len = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, wide.c_str(), -1, nullptr, 0, nullptr, &used_default);
  if (len <= 0 || used_default) return false;
  std::string out(len - 1, '\0');
  WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, wide.c_str(), -1, &out[0], len, nullptr, &used_default);
  if (used_default) return false;
  *ansi = out;
  return true;
}

static std::string ShortAsciiPath(const std::wstring& wide) {
  DWORD len = GetShortPathNameW(wide.c_str(), nullptr, 0);
  if (len == 0) return {};
  std::wstring short_path(len, L'\0');
  len = GetShortPathNameW(wide.c_str(), &short_path[0], len);
  if (len == 0) return {};
  short_path.resize(len);
  const std::string short_utf8 = WideToUtf8(short_path.c_str());
  return IsAscii(short_utf8) ? short_utf8 : std::string();
}

// Directory (with trailing separator) and extension of a path; either may be empty.
static void SplitPath(const std::wstring& path, std::wstring* dir, std::wstring* ext) {
  const size_t slash = path.find_last_of(L"\\/");
  *dir = (slash == std::wstring::npos) ? std::wstring() : path.substr(0, slash + 1);
  const size_t dot = path.find_last_of(L'.');
  *ext = (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) ? std::wstring() : path.substr(dot);
}

struct TempDir {
  std::string ansi;  // ends in a separator unless empty (the current directory)
  std::wstring wide;
};

// Directories where an ASCII-named temporary file for a file in `dir` can go: `dir` and its parents that have
// an ANSI name, nearest first, so that a hard link or rename stays on the same volume, then the temp directory.
static std::vector<TempDir> TempDirs(const std::wstring& dir) {
  std::vector<TempDir> dirs;
  auto add = [&dirs](const std::wstring& wide) {
    TempDir d{std::string(), wide};
    if (!wide.empty() && !WideToAnsiExact(wide, &d.ansi)) {
      d.ansi = ShortAsciiPath(wide);
      if (d.ansi.empty()) return;
      if (d.ansi.back() != '\\' && d.ansi.back() != '/') d.ansi += '\\';
    }
    dirs.push_back(d);
  };
  for (size_t end = dir.size(); end > 0;) {
    add(dir.substr(0, end));
    const size_t slash = (end >= 2) ? dir.find_last_of(L"\\/", end - 2) : std::wstring::npos;
    if (slash == std::wstring::npos) break;
    end = slash + 1;
  }
  const bool relative = dir.empty() || (dir[0] != L'\\' && dir[0] != L'/' && (dir.size() < 2 || dir[1] != L':'));
  if (relative) add(std::wstring());
  wchar_t temp[MAX_PATH + 1];
  const DWORD len = GetTempPathW(MAX_PATH + 1, temp);
  if (len > 0 && len <= MAX_PATH) add(temp);
  return dirs;
}

// The random part keeps other processes from predicting the name.
static std::wstring TempName(const std::wstring& ext) {
  static unsigned counter = 0;
  std::random_device random;
  wchar_t id[17];
  swprintf(id, 17, L"%08x%08x", random(), random());
  return L"nvvfx_tmp_" + std::to_wstring(GetCurrentProcessId()) + L"_" + id + L"_" + std::to_wstring(counter++) + ext;
}

std::string Utf8ToAnsiPath(const char* path, std::string* temp_link) {
  if (temp_link) temp_link->clear();
  if (!path) return {};
  const std::string utf8(path);
  if (IsAscii(utf8)) return utf8;
  const std::wstring wide = Utf8ToWide(path);
  if (wide.empty()) return {};
  std::string ansi;
  if (WideToAnsiExact(wide, &ansi)) return ansi;
  ansi = ShortAsciiPath(wide);
  if (!ansi.empty() || !temp_link) return ansi;

  std::wstring dir, ext;
  SplitPath(wide, &dir, &ext);
  if (!IsAscii(WideToUtf8(ext.c_str()))) return {};
  const std::vector<TempDir> dirs = TempDirs(dir);
  for (int copy = 0; copy < 2; ++copy) {
    for (const TempDir& d : dirs) {
      const std::wstring name = TempName(ext);
      const BOOL made = copy ? CopyFileW(wide.c_str(), (d.wide + name).c_str(), TRUE)
                             : CreateHardLinkW((d.wide + name).c_str(), wide.c_str(), nullptr);
      if (made) {
        *temp_link = d.ansi + WideToUtf8(name.c_str());
        return *temp_link;
      }
    }
  }
  return {};
}

std::string Utf8ToAnsiWritePath(const char* path, bool* needs_rename) {
  *needs_rename = false;
  if (!path) return {};
  const std::string utf8(path);
  if (IsAscii(utf8)) return utf8;
  const std::wstring wide = Utf8ToWide(path);
  if (wide.empty()) return {};
  std::string ansi;
  if (WideToAnsiExact(wide, &ansi)) return ansi;

  std::wstring dir, ext;
  SplitPath(wide, &dir, &ext);
  if (!IsAscii(WideToUtf8(ext.c_str()))) return {};
  for (const TempDir& d : TempDirs(dir)) {
    const std::wstring name = TempName(ext);
    // The empty file stays to reserve the name until the caller's writer replaces it.
    const HANDLE reserved =
        CreateFileW((d.wide + name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (reserved == INVALID_HANDLE_VALUE) continue;
    CloseHandle(reserved);
    *needs_rename = true;
    return d.ansi + WideToUtf8(name.c_str());
  }
  return {};
}

bool AnsiRenameToUtf8(const char* src, const char* dst) {
  if (!src || !dst) return false;
  const UINT code_page = (GetACP() == CP_UTF8) ? CP_UTF8 : CP_ACP;
  const int len = MultiByteToWideChar(code_page, 0, src, -1, nullptr, 0);
  if (len <= 0) return false;
  std::wstring wsrc(len - 1, L'\0');
  MultiByteToWideChar(code_page, 0, src, -1, &wsrc[0], len);
  const std::wstring wdst = Utf8ToWide(dst);
  if (wsrc.empty() || wdst.empty()) return false;
  return MoveFileExW(wsrc.c_str(), wdst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) != 0;
}

#else  // !_WIN32

FILE* Utf8FileOpen(const char* path, const char* mode) { return fopen(path, mode); }

std::string Utf8ToAnsiPath(const char* path, std::string* temp_link) {
  if (temp_link) temp_link->clear();
  return path ? std::string(path) : std::string();
}

std::string Utf8ToAnsiWritePath(const char* path, bool* needs_rename) {
  *needs_rename = false;
  return path ? std::string(path) : std::string();
}

bool AnsiRenameToUtf8(const char* src, const char* dst) { return 0 == rename(src, dst); }

#endif  // _WIN32
