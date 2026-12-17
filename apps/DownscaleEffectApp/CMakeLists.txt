# SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: MIT
#
# Permission is hereby granted, free of charge, to any person obtaining a
# copy of this software and associated documentation files (the "Software"),
# to deal in the Software without restriction, including without limitation
# the rights to use, copy, modify, merge, publish, distribute, sublicense,
# and/or sell copies of the Software, and to permit persons to whom the
# Software is furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in
# all copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
# THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
# FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
# DEALINGS IN THE SOFTWARE.

# In the SDK source tree, Downscale is opt-in (ENABLE_FX_DOWNSCALE defaults to OFF).
if(DEFINED ENABLE_FX_DOWNSCALE AND NOT ENABLE_FX_DOWNSCALE)
  return()
endif()

set(REQUIRED_FEATURES nvVFXDownscale:1.3.1.0)
foreach(REQUIRED_FEATURE_AND_VERSION IN LISTS REQUIRED_FEATURES)
  verify_app_feature_dependency(${REQUIRED_FEATURE_AND_VERSION} RESULT)
  if(NOT RESULT)
    message(${SAMPLES_DEPS_ERROR_LEVEL} "Skipping DownscaleEffectApp.")
    return()
  endif()
endforeach()

if(WIN32)
  set(RUN_FILES
    run_downscaleeffectapp.bat
    run_downscaleeffectapp_webcam.bat
  )
else()
  set(RUN_FILES
    run_downscaleeffectapp.sh
    run_downscaleeffectapp_webcam.sh
    setup_env.sh)
endif()

set(SOURCE_FILES
  DownscaleEffectApp.cpp
  ${VFXSDKSampleApps_UTILS_DIR}/unicodeUtf8Utils.cpp
  ${VFXSDKSampleApps_UTILS_DIR}/unicodeUtf8Utils.h
  ${VFXSDKSampleApps_UTILS_DIR}/imageIO.cpp
  ${VFXSDKSampleApps_UTILS_DIR}/imageIO.h)

add_executable(DownscaleEffectApp README.md ${SOURCE_FILES})

if(TARGET OpenCV)
  set(OPENCV OpenCV)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64|arm64|aarch64")
  set(OPENCV opencv4120)
else()
  set(OPENCV opencv346)
endif()
target_include_directories(DownscaleEffectApp PRIVATE
  ${OpenCV_INCLUDE_DIRS}
  ${VFXSDKSampleApps_UTILS_DIR}
)

target_link_libraries(DownscaleEffectApp PRIVATE
  ${OPENCV}
  NVVideoEffects
  NVCVImage
)

get_target_property(NVVFX_DYNAMIC_LIBRARY_DIR NVVideoEffects DYNAMIC_LIBRARY_DIR)
set(NVVFX_DYNAMIC_LIBRARY_DIRS ${NVVFX_DYNAMIC_LIBRARY_DIR})

foreach(REQUIRED_FEATURE_AND_VERSION IN LISTS REQUIRED_FEATURES)
  string(REGEX MATCH "^([^:]+):([^:]+)" _ "${REQUIRED_FEATURE_AND_VERSION}")
  set(REQUIRED_FEATURE_NAME ${CMAKE_MATCH_1})
  target_link_libraries(DownscaleEffectApp PRIVATE ${REQUIRED_FEATURE_NAME})
  get_target_property(FEATURE_DYNAMIC_LIBRARY_DIR ${REQUIRED_FEATURE_NAME} INTERFACE_DYNAMIC_LIBRARY_DIRECTORY)
  if(FEATURE_DYNAMIC_LIBRARY_DIR)
    list(APPEND NVVFX_DYNAMIC_LIBRARY_DIRS ${FEATURE_DYNAMIC_LIBRARY_DIR})
  endif()
endforeach()

get_target_property(NVVFX_MODEL_DIR NVVideoEffects MODEL_DIR)

if(MSVC)
  get_target_property(OPENCV_PATH_STR ${OPENCV} DYNAMIC_LIBRARY_DIR)
  set(PATH_STR "PATH=%PATH%" ${OPENCV_PATH_STR};${NVVFX_DYNAMIC_LIBRARY_DIRS})
  set(CMD_ARG_STR "--model_dir=\"${NVVFX_MODEL_DIR}\"")
  set_target_properties(DownscaleEffectApp PROPERTIES
    FOLDER SampleApps
    VS_DEBUGGER_ENVIRONMENT "${PATH_STR}"
    VS_DEBUGGER_COMMAND_ARGUMENTS "${CMD_ARG_STR} --in_file=input_downscale.mp4 --out_prefix=output"
  )
  target_compile_options(DownscaleEffectApp PRIVATE $<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:CXX>>:/Zi>) # Keep flag specific to C++ to avoid Cuda build errors
  target_link_options(DownscaleEffectApp PRIVATE $<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:CXX>>:/INCREMENTAL:NO;/DEBUG;/OPT:REF;/OPT:ICF>)
endif(MSVC)

foreach(RUN_FILE IN LISTS RUN_FILES)
  # Copy separately to preserve executable permissions with older CMake versions.
  configure_file(${RUN_FILE}.in ${CMAKE_CURRENT_BINARY_DIR}/tmp/${RUN_FILE} @ONLY)
  file(COPY ${CMAKE_CURRENT_BINARY_DIR}/tmp/${RUN_FILE} DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/run_files FILE_PERMISSIONS OWNER_EXECUTE OWNER_READ OWNER_WRITE)
  file(REMOVE_RECURSE ${CMAKE_CURRENT_BINARY_DIR}/tmp/)
  add_custom_command(TARGET DownscaleEffectApp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${CMAKE_CURRENT_BINARY_DIR}/run_files/${RUN_FILE}
    $<TARGET_FILE_DIR:DownscaleEffectApp>)
endforeach()

# Copy README.md and sample input video to output directory
add_custom_command(TARGET DownscaleEffectApp POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
  ${CMAKE_CURRENT_SOURCE_DIR}/README.md
  $<TARGET_FILE_DIR:DownscaleEffectApp>
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
  ${VFXSDKSampleApps_RESOURCES_DIR}/input_vsr_1.mp4
  $<TARGET_FILE_DIR:DownscaleEffectApp>/input_downscale.mp4
)
