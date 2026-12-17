#!/bin/bash -eu
#
# script to build the video effects sdk sample apps
#
# - ask the location for the sample apps
# - install any pre-requisites via package manager
# - build any pre-requisites not available via package manager (if any)
# - build the sample apps
#
# usage:
#
#  build_samples.sh [ -f | --force ] [-c|--cleanup] [-i <i>|--installdir <i>] [-y|--yes]
#
# where:
#  -f | --force : force rebuild or reinstall of pre-requisites
#  -c | --cleanup : clean up build intermediates
#  -i <i> | --installdir <i> : installation directory (default ~/mysamples)
#  -y | --yes : no prompting - use default values
#
#  always generate prerequisites, but
#  -s|--save-prereq <cache-dir> - save prerequisites and exit
#  -u|--use-prereq <cache-dir>  - verify prerequisites and exit if not
#

# there are exact requirements
_CUDAVER="12"
_TRTVER="10.9.0.34"
_CUDNNVER="9.7.1"

usage() { echo "usage: $0 [-i <dir> | --installdir <dir>] [-y|--yes] [-f|--force]"; exit 1;}
die() { echo "$0: ERROR: $@" 1>&2; exit 1; }
progress() { echo "========== $@ =========="; }

check_exist() {
    msg="$1"
    shift
    for i; do if [ -e "$i" ]; then return; fi; done
    die "Could not find $msg: $@"
}

SDK_DIR="/usr/local/VideoFX"
# usually /usr/local/VideoFX/share or /usr/share/libvideofx
SAMPDIR=$(cd ${VFX_SAMPLES_DIR:-`dirname "$0"`}; pwd)
if [ ! -e "$SAMPDIR/build_samples.sh" ]
then
    die "cannot find samples directory"
fi

# the sample run scripts start from these, not from what this script adds below
_RUNNER_PATH="$PATH"
_RUNNER_LD_LIBRARY_PATH="${LD_LIBRARY_PATH:-}"

if [ -f /etc/os-release ]
then
    . /etc/os-release
    OS="$ID$VERSION_ID"
    case "$OS" in
        rocky8.*) OS="rocky8";;
        rocky9.*) OS="rocky9";;
        rhel8.*) OS="rhel8";;
        rhel9.*) OS="rhel9";;
        centos7 | ubuntu20.04 | ubuntu22.04 | ubuntu24.04 | debian12 );;
        *) die "unsupported linux version: $OS";;
    esac
else
    die "cannot determine os version"
fi

progress "OS is $OS"

# process args
TEMP=$(getopt -o 'xfdci:yHs:u:?' --long 'force,debug,cleanup,installdir:,yes,hardfail,save-prereq:,use-prereq:,help' -- "$@")
if [ $? -ne 0 ]; then usage; fi
eval set -- "$TEMP"
unset TEMP

# for

_YES="false"
_FORCE="false"
_BUILD_TYPE="Release"
_INSTALLDIR=""
_CLEANUP="false"
_SAVE_PREREQ="false"
_USE_PREREQ="false"
_CACHE_DIR=""
_EXTRA_OPTS=""
while true; do
    case "$1" in
        '-x') set -x;;                                      # script debug output
        '-f' | '--force') _FORCE="true";;                   # force build
        '-d' | '--debug') _BUILD_TYPE="Debug";;             # debug build
        '-c' | '--cleanup') _CLEANUP="true";;               # clean build
        '-i' | '--installdir') _INSTALLDIR="$2";shift;;
        '-y' | '--yes') _YES="true";;                       # answer yes to questions
        '-H' | '--hardfail') _EXTRA_OPTS="-DSAMPLES_HARD_FAIL=on";; # fail any feature not installed
        '-s' | '--save-prereq') _SAVE_PREREQ="true"; _CACHE_DIR="$2"; shift;_CLEANUP="true";;  # pregenerate prerequisites
        '-u' | '--use-prereq')  _USE_PREREQ="true";  _CACHE_DIR="$2"; shift;;                  # prerequisites must exist
        '--') shift; break;;
        *) usage;;
    esac
    shift
done


if ! $_YES
then
    echo ""
    echo "===================================================================="
    echo "This script will:"
    case "$OS" in
        centos7 | rhel* | rocky* )
            echo "- INSTALL pre-requisite packages using yum/dnf"
            echo "- BUILD pre-requisite packages (opencv + ffmpeg)"
            ;;
        *)
            echo "- INSTALL pre-requisite packages using apt-get"
            ;;
    esac
    if [ -d "$SAMPDIR/apps/TrueHDREffectApp" ]
    then
        echo "- BUILD a private ffmpeg (x264 + x265) for TrueHDR HDR10 output if the TrueHDR feature is installed and the installed ffmpeg cannot encode HEVC Main 10"
    fi
    echo "- build the sample apps to a location of your choice"
    echo ""
    echo "This may install many pre-requisite packages"
    case "$OS" in
        centos7 | rhel* | rocky*)
            echo "and the the build may take some time"
            ;;
    esac
    echo ""
    read -p "Ok to continue? (yes/no) " ans
    case "$ans" in
        [yY] | [Yy][Ee][Ss]);;
        *) echo "aborted."; exit 1;;
    esac
fi

if [ -z "$_INSTALLDIR" ] && ! $_YES; then
    echo ""
    echo "Please provide an absolute path for installation directory below, or use the default. "
    read -p "Install to [~/mysamples]: " _INSTALLDIR
fi

_INSTALLDIR="${_INSTALLDIR:-~/mysamples}"
_INSTALLDIR="${_INSTALLDIR/#~/$HOME}"
mkdir -p "$_INSTALLDIR/source"

#copy preinstalled packages if any
if $_USE_PREREQ
then
    if [ -d "$_CACHE_DIR" ]
    then
        progress "copy prebuilt packages to $_INSTALLDIR"
        mkdir -p "$_INSTALLDIR"
        cp -r "$_CACHE_DIR/extras" "$_INSTALLDIR"
        echo "installdir:"
        find "$_INSTALLDIR/"
        echo "cachedir:"
        find "$_CACHE_DIR/"
    else
        echo "no prebuilt packages cached"
    fi
fi

# containers don't require / provide sudo
if [ -x /usr/bin/sudo ]
then
    SUDO="sudo"
else
    SUDO=""
fi

progress "check prerequisities"

case "$OS" in

    centos7)

        # also epel-release
        PRE_REQ_LIST="
        cmake3
        gcc
        gcc-c++
        git
        gtk2-devel
        jasper-devel
        libdc1394-devel
        libjpeg-turbo-devel
        libpng-devel
        libtiff-devel
        libv4l-devel
        libwebp-devel
        v4l-utils
        yasm

        autoconf
        automake
        libtool

        make
        wget
        "

    if $_USE_PREREQ
    then
        if rpm -q epel-release $PRE_REQ_LIST
        then
            echo "required packages verified"
        else
            for pkg in epel-release $PRE_REQ_LIST
            do
                if ! rpm -q $pkg
                then
                    echo "*** MISSING: $pkg"
                fi
            done
            die "missing pregenerated packages"
        fi
    elif $_FORCE || ! rpm -q epel-release $PRE_REQ_LIST
        then
            echo "installing required packages:"
            set -x
            $SUDO yum -y install epel-release
            $SUDO yum -y install $PRE_REQ_LIST
            set +x
        else
            echo "Required packages are already installed"
        fi

        CMAKE=cmake3

        ;;

    rocky8)
        PRE_REQ_LIST="
            git
            cmake
            gcc
            gcc-c++
            make
            python36
            python3-numpy
            platform-python-devel
            gtk2-devel
            findutils
            diffutils
            libdc1394
            libjpeg-turbo
            libjpeg-turbo-devel

            libv4l-devel

            autoconf
            automake
            libtool
        "

        if $_USE_PREREQ
        then
            if rpm -q epel-release $PRE_REQ_LIST
            then
                echo "required packages verified"
            else
                for pkg in epel-release $PRE_REQ_LIST
                do
                    if ! rpm -q $pkg
                    then
                        echo "*** MISSING: $pkg"
                    fi
                done
                die "missing pregenerated packages"
            fi
        elif $_FORCE || ! rpm -q epel-release $PRE_REQ_LIST
        then
            echo "installing required packages:"
            set -xe
            # dnf will fail with missing package
            $SUDO yum -y install epel-release
            $SUDO dnf config-manager --set-enabled powertools
            $SUDO dnf -y install $PRE_REQ_LIST
            set +x
        else
            echo "Required packages are already installed"
        fi

        CMAKE=cmake

        ;;

    rhel8)
        PRE_REQ_LIST="
            git
            cmake
            gcc
            gcc-c++
            make
            python36
            python3-numpy
            platform-python-devel
            gtk2-devel
            findutils
            diffutils
            libdc1394
            libjpeg-turbo
            libjpeg-turbo-devel

            libv4l-devel

            autoconf
            automake
            libtool
        "

        if $_USE_PREREQ
        then
            if rpm -q $PRE_REQ_LIST
            then
                echo "required packages verified"

            else
                for pkg in $PRE_REQ_LIST
                do
                    if ! rpm -q $pkg
                    then
                        echo "*** MISSING: $pkg"
                    fi
                done
                die "pregenerated packages missing"
            fi
        elif $_FORCE || ! rpm -q $PRE_REQ_LIST
        then
            echo "installing required packages:"
            if $_FORCE
            then echo "FORCE"
            else echo "no force"
            fi
            for i in $(echo "${PRE_REQ_LIST}")
            do
                if rpm -q $i
                then
                    echo "ok $i"
                else
                    echo "need $i"
                fi
            done
            set -xe
            # dnf will fail with missing package
            $SUDO subscription-manager repos --enable codeready-builder-for-rhel-8-$(arch)-rpms
            $SUDO dnf -y install $PRE_REQ_LIST
            set +x
        else
            echo "Required packages are already installed"
        fi

        CMAKE=cmake

        ;;

    rocky9)
        PRE_REQ_LIST="
            git
            cmake
            gcc
            gcc-c++
            make
            python3
            python3-numpy
            python3-devel
            gtk2-devel
            findutils
            diffutils
            libdc1394
            libjpeg-turbo
            libjpeg-turbo-devel

            libv4l-devel

            autoconf
            automake
            libtool
        "

        if $_USE_PREREQ
        then
            if rpm -q epel-release $PRE_REQ_LIST
            then
                echo "required packages verified"

            else
                for pkg in epel-release $PRE_REQ_LIST
                do
                    if ! rpm -q $pkg
                    then
                        echo "*** MISSING: $pkg"
                    fi
                done
                die "pregenerated packages missing"
            fi
        elif $_FORCE || ! rpm -q epel-release $PRE_REQ_LIST
        then
            echo "installing required packages:"
            set -xe
            # dnf will fail with missing package
            $SUDO yum -y install epel-release
            $SUDO dnf config-manager --set-enabled crb
            $SUDO dnf -y install $PRE_REQ_LIST
            set +x
        else
            echo "Required packages are already installed"
        fi

        CMAKE=cmake

        ;;

    rhel9)
        PRE_REQ_LIST="
            git
            cmake
            gcc
            gcc-c++
            make
            python3-numpy
            python3-devel
            gtk2-devel
            findutils
            diffutils
            libdc1394
            libjpeg-turbo
            libjpeg-turbo-devel

            libv4l-devel

            autoconf
            automake
            libtool
        "

        if $_USE_PREREQ
        then
            if rpm -q $PRE_REQ_LIST
            then
                echo "required packages verified"

            else
                for pkg in $PRE_REQ_LIST
                do
                    if ! rpm -q $pkg
                    then
                        echo "*** MISSING: $pkg"
                    fi
                done
                die "pregenerated packages missing"
            fi
        elif $_FORCE || ! rpm -q $PRE_REQ_LIST
        then
            echo "installing required packages:"
            set -xe
            $SUDO subscription-manager repos --enable codeready-builder-for-rhel-9-$(arch)-rpms
            $SUDO dnf -y install $PRE_REQ_LIST
            set +x
        else
            echo "Required packages are already installed"
        fi

        CMAKE=cmake

        ;;

    ubuntu20.04 | ubuntu22.04 | ubuntu24.04  )

        PRE_REQ_LIST="
        cmake
        g++
        make
        ffmpeg
        libopencv-dev
        libpng-dev
        libjpeg-turbo8-dev
        libssl-dev
        rapidjson-dev
        "

        if $_USE_PREREQ
        then
            if dpkg --verify $PRE_REQ_LIST >/dev/null
            then
                echo "required packages verified"

            else
                for pkg in $PRE_REQ_LIST
                do
                    if ! dpkg --verify $pkg >/dev/null
                    then
                        echo "*** MISSING: $pkg"
                    fi
                done
                die "pregenerated packages missing"
            fi
        elif $_FORCE || ! dpkg --verify $PRE_REQ_LIST >/dev/null
        then
            echo "installing required packages:"
            set -x
            $SUDO apt-get update
            if [ -z "$SUDO" ]
            then
                export DEBIAN_FRONTEND=noninteractive
                apt-get install -y $PRE_REQ_LIST
            else
                $SUDO DEBIAN_FRONTEND=noninteractive apt-get install -y $PRE_REQ_LIST
            fi
            set +x
        else
            echo "Required packages are already installed"
        fi

        CMAKE=cmake

        ;;

    debian12)

        PRE_REQ_LIST="
        cmake
        g++
        make
        ffmpeg
        libopencv-dev
        libpng-dev
        libjpeg62-turbo-dev
        "

        if $_USE_PREREQ
        then
            if dpkg --verify $PRE_REQ_LIST >/dev/null
            then
                echo "required packages verified"

            else
                for pkg in $PRE_REQ_LIST
                do
                    if ! dpkg --verify $pkg >/dev/null
                    then
                        echo "*** MISSING: $pkg"
                    fi
                done
                die "pregenerated packages missing"
            fi
        elif $_FORCE || ! dpkg --verify $PRE_REQ_LIST >/dev/null
        then
            echo "installing required packages:"
            set -x
            $SUDO apt-get update
            if [ -z "$SUDO" ]
            then
                export DEBIAN_FRONTEND=noninteractive
                apt-get install -y $PRE_REQ_LIST
            else
                $SUDO DEBIAN_FRONTEND=noninteractive apt-get install -y $PRE_REQ_LIST
            fi
            set +x
        else
            echo "Required packages are already installed"
        fi

        CMAKE=cmake

        ;;

    *) die "unexpected OS":;

esac


cd "$_INSTALLDIR"

if [ "$OS" = "centos7" ] || [ "$OS" = "rocky8" ] || [ "$OS" = "rhel8" ] || \
   [ "$OS" = "rocky9" ] || [ "$OS" = "rhel9" ]
then
    progress "build any additional prerequisites"

    case "$OS" in
        centos7|rocky8|rhel8)
            NASM_TAG="tags/nasm-2.15.05"
            FFMPEG_TAG="n4.3.2"
            OPENCV_TAG="3.4.6"
            ;;
        rocky9|rhel9)
            NASM_TAG="tags/nasm-2.15.05"
            FFMPEG_TAG="n5.1.4"
            OPENCV_TAG="4.7.0" # [rocky 9: opencv 4.6.0 + ffmpeg 5.1.4]
            ;;
        *) die "unexpected OS":;
    esac

    # fail on error
    set -e

    if $_USE_PREREQ
    then
        if [ -e $_INSTALLDIR/extras/bin/nasm ]
        then
            echo "pregenerated prerequisite ok: nasm"
        else
            echo "not found: $_INSTALLDIR/extras/bin/nasm"
            die "*** MISSING pregenerated: nasm"
        fi
    elif [ -e $_INSTALLDIR/extras/bin/nasm ]  && ! $_FORCE
    then

        echo "nasm: already exists"

    else

        progress "nasm $NASM_TAG"

        mkdir -p $_INSTALLDIR/build/nasm
        cd $_INSTALLDIR/build/nasm

        git clone https://github.com/netwide-assembler/nasm
        cd nasm
        git -c advice.detachedHead=false checkout $NASM_TAG

        sh autogen.sh
        sh configure --prefix="$_INSTALLDIR/extras"
        touch nasm.1 ndisasm.1 # cheat

        make -j$(nproc)
        make install

        cd $_INSTALLDIR/build
        $_CLEANUP && rm -rf $_INSTALLDIR/build/nasm
    fi

    export PATH="$PATH:$_INSTALLDIR/extras/bin"

    # -------------- x264 --------------

    if $_USE_PREREQ
    then
        if [ -e $_INSTALLDIR/extras/lib/libx264.a ]
        then
                echo "pregenerated prerequisite ok: libx264"
        else
            echo "not found: $_INSTALLDIR/extras/lib/libx264.a"
            die "*** MISSING pregenerated: libx264"
        fi
    elif [ -e $_INSTALLDIR/extras/lib/libx264.a ] && ! $_FORCE
    then
        echo "libx264: already exists"
    else

        progress "x264"

        mkdir -p $_INSTALLDIR/build/x264
        cd $_INSTALLDIR/build/x264

        git clone https://code.videolan.org/videolan/x264.git
        cd x264
        #git checkout <ver>

        ./configure \
            --enable-static \
            --enable-strip \
            --enable-pic \
            --disable-cli \
            --disable-opencl \
            \
            --disable-avs     \
            --disable-swscale \
            --disable-lavf    \
            --disable-ffms    \
            --disable-gpac    \
            --disable-lsmash \
            \
            --prefix="$_INSTALLDIR/extras"

        make -j$(nproc)
        make install

        cd $_INSTALLDIR/build
        $_CLEANUP && rm -rf $_INSTALLDIR/build/x264
    fi

    # -------------- ffmpeg --------------

    if $_USE_PREREQ
    then
        if [ -e $_INSTALLDIR/extras/bin/ffmpeg ]
        then
            echo "pregenerated prerequisite ok: ffmpeg"
        else
            echo "not found: $_INSTALLDIR/extras/bin/ffmpeg"
            die "*** MISSING pregenerated: ffmpeg"
        fi
    elif [ -e $_INSTALLDIR/extras/bin/ffmpeg ] && ! $_FORCE
    then
        echo "ffmpeg: already exists"
    else

        progress "ffmpeg $FFMPEG_TAG"

        mkdir -p $_INSTALLDIR/build/ffmpeg
        cd $_INSTALLDIR/build/ffmpeg

        export PKG_CONFIG_PATH="$_INSTALLDIR/extras/lib/pkgconfig:${PKG_CONFIG_PATH:-}"

        echo "git clone FFmpeg"
        git -c advice.detachedHead=false clone -b $FFMPEG_TAG --depth=1 https://github.com/FFmpeg/FFmpeg

        cd FFmpeg
        git -c advice.detachedHead=false checkout tags/$FFMPEG_TAG

        ./configure \
            --enable-pic \
            --enable-shared \
            --enable-ffmpeg \
            --enable-ffplay \
            --enable-ffprobe \
            --enable-gpl \
            --enable-libx264 \
            --prefix="$_INSTALLDIR/extras" \
            --disable-doc

        make -j$(nproc)
        make install

        cd $_INSTALLDIR/build
        $_CLEANUP && rm -rf $_INSTALLDIR/build/ffmpeg

        #echo "/usr/local/lib" > /etc/ld.so.conf.d/ffmpeg.conf
        #ldconfig
    fi

    # -------------- opencv --------------

    export LD_LIBRARY_PATH="$_INSTALLDIR/extras/lib:/usr/lib64${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"

    if $_USE_PREREQ
    then
        if [ -e $_INSTALLDIR/extras/lib64/libopencv_core.so ]
        then
                echo "pregenerated prerequisite ok: opencv"
        else
            echo "not found: $_INSTALLDIR/extras/lib64/libopencv_core.so"
            die "*** MISSING pregenerated: opencv"
        fi
    elif [ -e $_INSTALLDIR/extras/lib64/libopencv_core.so ]  && ! $_FORCE
    then
        echo "opencv: already exists"
    else

        progress "opencv $OPENCV_TAG"

        export PKG_CONFIG_PATH="$_INSTALLDIR/extras/lib/pkgconfig:$_INSTALLDIR/extras/lib64/pkgconfig:/usr/lib64/pkgconfig:/usr/share/pkgconfig:${PKG_CONFIG_PATH:-/usr/share/pkgconfig}"
        export PKG_CONFIG_LIBDIR="$_INSTALLDIR/extras/lib:$_INSTALLDIR/extras/lib64:/usr/lib64:${PKG_CONFIG_LIBDIR:-/usr/lib64}"

        cd "$_INSTALLDIR/build"

        echo "git clone opencv"
        git -c advice.detachedHead=false clone https://github.com/opencv/opencv.git

        cd opencv
        git -c advice.detachedHead=false checkout tags/$OPENCV_TAG

        mkdir build
        cd build

        $CMAKE \
            -D CMAKE_INSTALL_PREFIX="$_INSTALLDIR/extras" \
            -D CMAKE_BUILD_TYPE=RELEASE \
            -D BUILD_opencv_stitching=OFF \
            -D WITH_1394=OFF \
            -D WITH_FFMPEG=ON \
            \
            -D WITH_GSTREAMER=OFF \
            -D WITH_V4L=ON \
            -D WITH_LIB4VL=ON \
            -D OPENCV_SKIP_PYTHON_LOADER=ON \
            -D OPENCV_GENERATE_PKGCONFIG=ON \
            -D ENABLE_CXX11=ON \
            \
            -D BUILD_opencv_apps=OFF \
            -D BUILD_DOCS=OFF \
            -D BUILD_PACKAGE=OFF \
            -D BUILD_PERF_TESTS=OFF \
            -D BUILD_TESTS=OFF \
            \
            -DBUILD_LIST=core,videoio,highgui,imgproc \
            ..

        make -j$(nproc)
        make install

        cd $_INSTALLDIR/build
        $_CLEANUP && rm -rf $_INSTALLDIR/build/opencv
    fi

fi

# -------------- ffmpeg for TrueHDR HDR10 output --------------
#
# TrueHDREffectApp's package_hdr10.sh encodes the x2bgr10le .r10 output to HEVC
# Main 10 with the first ffmpeg on its PATH that lists x2bgr10le and a libx265
# that supports yuv420p10le.
# setup_env.sh puts extras/bin first on that PATH (and appends extras/lib and
# extras/lib64 to LD_LIBRARY_PATH) whenever extras/bin/ffmpeg exists.
# If that ffmpeg cannot do the encode, build one that links x264 and an
# 8/10/12-bit x265 statically and install only the ffmpeg program as
# extras/bin/ffmpeg. No libraries are installed, so the system ffmpeg and
# OpenCV, and the shared ffmpeg libraries that OpenCV uses on
# centos/rhel/rocky, are left alone.
# The check and build run after cmake, only if it configured TrueHDREffectApp, so they follow
# its SDK and TrueHDR feature checks (including CMakeCache.txt); --save-prereq exits before that.

HDR10_FFMPEG_TAG="n5.1.4"
HDR10_X265_TAG="3.6"            # n5.1.4 does not support the x265 >= 4.0 API
HDR10_X264_BRANCH="stable"
HDR10_VERSION_TAG="vfxsdk-hdr10"
HDR10_BUILD_DIR="$_INSTALLDIR/build/ffmpeg-hdr10"
_HDR10_SUMMARY=""

hdr10_runner_path() {
    if [ -x "$_INSTALLDIR/extras/bin/ffmpeg" ]
    then
        echo "$_INSTALLDIR/extras/bin:$_RUNNER_PATH"
    else
        echo "$_RUNNER_PATH"
    fi
}

# run a command with the PATH / LD_LIBRARY_PATH ffmpeg sees from the sample run scripts
hdr10_run() {
    local ldpath="$_RUNNER_LD_LIBRARY_PATH"
    if [ -x "$_INSTALLDIR/extras/bin/ffmpeg" ]
    then
        ldpath="${ldpath:+$ldpath:}$_INSTALLDIR/extras/lib:$_INSTALLDIR/extras/lib64"
    fi
    env PATH="$(hdr10_runner_path)" LD_LIBRARY_PATH="$ldpath" "$@"
}

# check that ffmpeg $1 has a libx265 that supports yuv420p10le; with an 8-bit-only
# libx265, ffmpeg falls back to yuv420p and writes HEVC Main without failing
hdr10_x265_10bit() {
    hdr10_run "$1" -hide_banner -h encoder=libx265 2>/dev/null |
        sed -n 's/^ *Supported pixel formats://p' | tr ' ' '\n' | grep -qx "yuv420p10le"
}

# print the ffmpeg package_hdr10.sh selects
hdr10_runner_ffmpeg() {
    local dir cand real seen="|" dirs old_ifs="$IFS"
    dirs=$(hdr10_runner_path)
    IFS=":"
    for dir in $dirs
    do
        IFS="$old_ifs"
        cand="${dir:-.}/ffmpeg"
        if [ ! -f "$cand" ] || [ ! -x "$cand" ]
        then
            continue
        fi
        real=$(readlink -f "$cand" 2>/dev/null) || real="$cand"
        case "$seen" in
            *"|$real|"*) continue;;
        esac
        seen="$seen$real|"
        if hdr10_run "$cand" -hide_banner -pix_fmts 2>/dev/null | awk '{print $2}' | grep -qx "x2bgr10le" &&
           hdr10_run "$cand" -hide_banner -encoders 2>/dev/null | awk '{print $2}' | grep -qx "libx265" &&
           hdr10_x265_10bit "$cand"
        then
            echo "$cand"
            return 0
        fi
    done
    IFS="$old_ifs"
    return 1
}

hdr10_ffmpeg_version() {
    hdr10_run "$1" -version 2>/dev/null | head -n 1 | awk '{print $3}'
}

# check, with ffmpeg $1, that $2 is HEVC Main 10 yuv420p10le
hdr10_mp4_ok() {
    local info
    info=$(hdr10_run "$1" -nostdin -hide_banner -i "$2" 2>&1 | grep "Video:") || true
    case "$info" in
        *"hevc (Main 10)"*"yuv420p10le"*) return 0;;
    esac
    echo "$1: $2 is not HEVC Main 10 yuv420p10le:$info"
    return 1
}

# check that $1 encodes an x2bgr10le frame to HEVC Main 10 (yuv420p10le) with libx265
hdr10_hevc_ok() {
    local ff="$1" tmp rc=1
    if ! hdr10_x265_10bit "$ff"
    then
        echo "$ff: libx265 does not support yuv420p10le"
        return 1
    fi
    tmp=$(mktemp -d) || return 1
    head -c $((64 * 64 * 4)) /dev/zero > "$tmp/in.r10"
    if hdr10_run "$ff" -nostdin -y -hide_banner -loglevel error \
            -f rawvideo -pixel_format x2bgr10le -video_size 64x64 -framerate 1 -i "$tmp/in.r10" \
            -c:v libx265 -pix_fmt yuv420p10le \
            -x265-params "log-level=error:colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc" \
            "$tmp/out.mp4" > "$tmp/log" 2>&1 && [ -s "$tmp/out.mp4" ]
    then
        hdr10_mp4_ok "$ff" "$tmp/out.mp4" && rc=0
    else
        echo "$ff: HEVC Main 10 test encode failed: $(tail -n 3 "$tmp/log")"
    fi
    rm -rf "$tmp"
    return $rc
}

# check that $1 encodes H.264 with libx264
hdr10_h264_ok() {
    local ff="$1" tmp rc=1
    tmp=$(mktemp -d) || return 1
    head -c $((64 * 64 * 3 / 2)) /dev/zero > "$tmp/in.yuv"
    if hdr10_run "$ff" -nostdin -y -hide_banner -loglevel error \
            -f rawvideo -pixel_format yuv420p -video_size 64x64 -framerate 1 -i "$tmp/in.yuv" \
            -c:v libx264 "$tmp/out.mp4" > "$tmp/log" 2>&1 && [ -s "$tmp/out.mp4" ]
    then
        rc=0
    else
        echo "$ff: H.264 test encode failed: $(tail -n 3 "$tmp/log")"
    fi
    rm -rf "$tmp"
    return $rc
}

hdr10_build_tools() {
    case "$OS" in
        ubuntu* | debian*)
            if ! dpkg --verify ca-certificates git nasm pkg-config > /dev/null 2>&1
            then
                echo "installing packages to build ffmpeg: ca-certificates git nasm pkg-config"
                $SUDO apt-get update &&
                $SUDO env DEBIAN_FRONTEND=noninteractive apt-get install -y ca-certificates git nasm pkg-config || return 1
            fi
            ;;
        *)
            # nasm is in extras/bin
            if ! command -v pkg-config > /dev/null
            then
                $SUDO yum -y install pkgconfig || return 1
            fi
            ;;
    esac
}

# build x264, 8/10/12-bit x265 and a static ffmpeg in $1, installed to $1/prefix
hdr10_build_ffmpeg() {
    local top="$1" prefix="$1/prefix" jobs x265_opts
    jobs=$(nproc)
    x265_opts="-DCMAKE_BUILD_TYPE=Release -DENABLE_SHARED=OFF -DENABLE_CLI=OFF -DENABLE_LIBNUMA=OFF -DENABLE_PIC=ON -DCMAKE_POLICY_VERSION_MINIMUM=3.5"
    cd "$top" || return 1

    progress "x264 $HDR10_X264_BRANCH (for TrueHDR ffmpeg)"
    git -c advice.detachedHead=false clone -b "$HDR10_X264_BRANCH" --depth=1 https://code.videolan.org/videolan/x264.git || return 1
    ( cd x264 &&
        ./configure \
            --prefix="$prefix" \
            --enable-static \
            --enable-pic \
            --disable-cli \
            --disable-opencl \
            --disable-avs \
            --disable-swscale \
            --disable-lavf \
            --disable-ffms \
            --disable-gpac \
            --disable-lsmash &&
        make -j"$jobs" &&
        make install ) || return 1

    # the 10- and 12-bit builds are linked into the 8-bit library, as in x265's build/linux/multilib.sh
    progress "x265 $HDR10_X265_TAG (for TrueHDR ffmpeg)"
    git -c advice.detachedHead=false clone -b "$HDR10_X265_TAG" --depth=1 https://bitbucket.org/multicoreware/x265_git.git x265 || return 1
    mkdir -p x265/build12 x265/build10 x265/build8 || return 1
    ( cd x265/build12 &&
        $CMAKE ../source $x265_opts -DHIGH_BIT_DEPTH=ON -DMAIN12=ON -DEXPORT_C_API=OFF &&
        make -j"$jobs" ) || return 1
    ( cd x265/build10 &&
        $CMAKE ../source $x265_opts -DHIGH_BIT_DEPTH=ON -DEXPORT_C_API=OFF &&
        make -j"$jobs" ) || return 1
    ( cd x265/build8 &&
        ln -sf ../build10/libx265.a libx265_main10.a &&
        ln -sf ../build12/libx265.a libx265_main12.a &&
        $CMAKE ../source $x265_opts \
            -DCMAKE_INSTALL_PREFIX="$prefix" \
            -DLIB_INSTALL_DIR=lib \
            -DEXTRA_LIB="x265_main10.a;x265_main12.a" \
            -DEXTRA_LINK_FLAGS=-L. \
            -DLINKED_10BIT=ON \
            -DLINKED_12BIT=ON &&
        make -j"$jobs" &&
        mv libx265.a libx265_main.a &&
        printf 'CREATE libx265.a\nADDLIB libx265_main.a\nADDLIB libx265_main10.a\nADDLIB libx265_main12.a\nSAVE\nEND\n' | ar -M &&
        make install ) || return 1

    progress "ffmpeg $HDR10_FFMPEG_TAG (for TrueHDR)"
    git -c advice.detachedHead=false clone -b "$HDR10_FFMPEG_TAG" --depth=1 https://github.com/FFmpeg/FFmpeg ffmpeg || return 1
    ( cd ffmpeg &&
        PKG_CONFIG_PATH="$prefix/lib/pkgconfig" PKG_CONFIG_LIBDIR="$prefix/lib/pkgconfig" ./configure \
            --prefix="$prefix" \
            --pkg-config-flags=--static \
            --extra-cflags="-I$prefix/include" \
            --extra-ldflags="-L$prefix/lib" \
            --extra-libs="-lpthread -lm" \
            --extra-version="$HDR10_VERSION_TAG" \
            --enable-gpl \
            --enable-libx264 \
            --enable-libx265 \
            --enable-static \
            --disable-shared \
            --enable-pic \
            --disable-ffplay \
            --disable-doc &&
        make -j"$jobs" &&
        make install ) || return 1
}

hdr10_install_ffmpeg() {
    local bin="$_INSTALLDIR/extras/bin"
    mkdir -p "$bin" &&
    rm -f "$bin"/.ffmpeg-hdr10.* &&
    cp "$HDR10_BUILD_DIR/prefix/bin/ffmpeg" "$bin/.ffmpeg-hdr10.$$" &&
    mv -f "$bin/.ffmpeg-hdr10.$$" "$bin/ffmpeg"
}

# check that the last cmake configure added the TrueHDREffectApp target, i.e. found an SDK with
# a TrueHDR feature version the app accepts
hdr10_app_configured() {
    make -C "$_INSTALLDIR" help 2>/dev/null | grep -qx '\.\.\. TrueHDREffectApp'
}

if $_SAVE_PREREQ
then
    progress "cache prerequisites and exit"
    if [ -d "$_INSTALLDIR/extras" ]
    then
        mkdir -p $_CACHE_DIR
        cp -r "$_INSTALLDIR/extras" "$_CACHE_DIR"
        echo "installdir:"
        find "$_INSTALLDIR/"
        echo "cachedir:"
        find "$_CACHE_DIR/"
    else
        echo "(nothing in $_INSTALLDIR/extras)"
    fi
    exit 0
fi

progress "verify cuda / cudnn / tensorrt"

if [ -d $SDK_DIR/external/cuda ] && [ -d $SDK_DIR/external/tensorrt ]
then
    echo "found VideoFX tensorrt/cuda/cudnn"
    # cuda/cudnn
    export LD_LIBRARY_PATH="$SDK_DIR/external/cuda/lib${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
    export PATH="$SDK_DIR/external/cuda/bin:$PATH"

    # tensorrt
    export LD_LIBRARY_PATH="$SDK_DIR/external/tensorrt/lib:$LD_LIBRARY_PATH"
    export PATH="$SDK_DIR/external/tensorrt/bin:$PATH"
else

    # 7.2.2.3 -> 7.2.2.
    _TRT_VER_SHORT=$(echo $_TRTVER | sed 's/^\([0-9]*\)\.\([0-9]*\)\.\([0-9]*\)\..*/\1.\2\.\3/')

    check_exist "CUDA" /usr/local/cuda-$_CUDAVER
    check_exist "TensorRT" /usr/local/TensorRT-$_TRTVER/lib/libnvinfer.so.$_TRT_VER_SHORT \
                /usr/lib64/libnvinfer.so.$_TRT_VER_SHORT \
                /usr/lib/$(arch)-linux-gnu/libnvinfer.so.$_TRT_VER_SHORT
    check_exist "cuDNN" /usr/local/cuda-$_CUDAVER/lib64/libcudnn.so.$_CUDNNVER \
                /usr/lib64/libcudnn.so.$_CUDNNVER \
                /usr/lib/$(arch)-linux-gnu/libcudnn.so.$_CUDNNVER

    export LD_LIBRARY_PATH="/usr/local/cuda-${_CUDAVER}/lib64${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
    export PATH="/usr/local/cuda-${_CUDAVER}/bin:$PATH"

    export LD_LIBRARY_PATH="/usr/local/TensorRT-${_TRTVER}/lib:${LD_LIBRARY_PATH}"
    export PATH="/usr/local/TensorRT-${_TRTVER}/bin:$PATH"
fi

progress "copy samples to $_INSTALLDIR"

echo "cp -r $SAMPDIR/* $_INSTALLDIR/source/"
cp -r $SAMPDIR/* "$_INSTALLDIR/source/"

progress "build sample apps"

# quit on error
set -e

# build samples referencing the read-only source
cd $_INSTALLDIR

${CMAKE:-cmake} \
    -DCMAKE_BUILD_TYPE=$_BUILD_TYPE \
    $_INSTALLDIR/source \
    $_EXTRA_OPTS

_HDR10_APP="false"
if hdr10_app_configured
then
    _HDR10_APP="true"
    progress "ffmpeg for TrueHDR HDR10 output"

    _HDR10_BUILD="true"
    _HDR10_FFMPEG=$(hdr10_runner_ffmpeg) || _HDR10_FFMPEG=""
    if [ -z "$_HDR10_FFMPEG" ]
    then
        echo "no ffmpeg on the sample run scripts' PATH has x2bgr10le (ffmpeg >= 5.0) and a libx265 that supports yuv420p10le"
    elif hdr10_hevc_ok "$_HDR10_FFMPEG"
    then
        echo "$_HDR10_FFMPEG ($(hdr10_ffmpeg_version "$_HDR10_FFMPEG")) can encode HEVC Main 10"
        if $_FORCE && ! $_USE_PREREQ && hdr10_ffmpeg_version "$_HDR10_FFMPEG" | grep -q -- "-$HDR10_VERSION_TAG\$"
        then
            echo "--force: rebuilding it"
        else
            _HDR10_BUILD="false"
        fi
    fi

    if $_HDR10_BUILD && $_USE_PREREQ
    then
        _HDR10_SUMMARY="WARNING: no ffmpeg in the pregenerated prerequisites can encode HEVC Main 10; the TrueHDR run scripts will skip the .mp4 (raw .r10 only)"
    elif $_HDR10_BUILD
    then
        rm -rf "$HDR10_BUILD_DIR"
        mkdir -p "$HDR10_BUILD_DIR"
        if hdr10_build_tools &&
           ( hdr10_build_ffmpeg "$HDR10_BUILD_DIR" ) &&
           hdr10_hevc_ok "$HDR10_BUILD_DIR/prefix/bin/ffmpeg" &&
           hdr10_h264_ok "$HDR10_BUILD_DIR/prefix/bin/ffmpeg" &&
           hdr10_install_ffmpeg
        then
            echo "installed $_INSTALLDIR/extras/bin/ffmpeg"
            $_CLEANUP && rm -rf "$HDR10_BUILD_DIR"
            _HDR10_FFMPEG=$(hdr10_runner_ffmpeg) || _HDR10_FFMPEG=""
            if [ -z "$_HDR10_FFMPEG" ] || ! hdr10_hevc_ok "$_HDR10_FFMPEG"
            then
                _HDR10_SUMMARY="WARNING: installed $_INSTALLDIR/extras/bin/ffmpeg, but the TrueHDR run scripts do not select a working one"
            fi
        else
            _HDR10_SUMMARY="WARNING: building ffmpeg for TrueHDR failed (see above, build tree $HDR10_BUILD_DIR); the TrueHDR run scripts will skip the .mp4 (raw .r10 only)"
        fi
    fi

    if [ -z "$_HDR10_SUMMARY" ]
    then
        _HDR10_SUMMARY="TrueHDR HDR10 output: $_HDR10_FFMPEG ($(hdr10_ffmpeg_version "$_HDR10_FFMPEG"))"
    fi
    echo "$_HDR10_SUMMARY"
fi

make -k

_HDR10_APPDIR="$_INSTALLDIR/apps/TrueHDREffectApp"
if $_HDR10_APP && [ -x "$_HDR10_APPDIR/package_hdr10.sh" ] && [ -f "$_HDR10_APPDIR/setup_env.sh" ]
then
    progress "check TrueHDR HDR10 output"
    _HDR10_TMP=$(mktemp -d)
    head -c $((64 * 64 * 4)) /dev/zero > "$_HDR10_TMP/check.r10"
    _HDR10_RC=0
    ( cd "$_HDR10_APPDIR" &&
      export PATH="$_RUNNER_PATH" LD_LIBRARY_PATH="$_RUNNER_LD_LIBRARY_PATH" &&
      . ./setup_env.sh > /dev/null 2>&1 &&
      ./package_hdr10.sh "$_HDR10_TMP/check.r10" 64 64 1 ) || _HDR10_RC=$?
    if [ "$_HDR10_RC" = 0 ]
    then
        _HDR10_FFMPEG=$(hdr10_runner_ffmpeg) || _HDR10_FFMPEG=""
        if [ -z "$_HDR10_FFMPEG" ] || ! hdr10_mp4_ok "$_HDR10_FFMPEG" "$_HDR10_TMP/check.mp4"
        then
            _HDR10_RC="not-main10"
        fi
    fi
    case "$_HDR10_RC" in
        0) _HDR10_SUMMARY="TrueHDR HDR10 output: package_hdr10.sh test encode ok (HEVC Main 10, $_HDR10_FFMPEG)";;
        5) _HDR10_SUMMARY="WARNING: package_hdr10.sh found no usable ffmpeg (see above); the TrueHDR run scripts will skip the .mp4 (raw .r10 only)";;
        not-main10) _HDR10_SUMMARY="WARNING: package_hdr10.sh test encode is not verified HEVC Main 10 yuv420p10le (see above); the TrueHDR .mp4 output may not be HDR10";;
        *) _HDR10_SUMMARY="WARNING: package_hdr10.sh test encode failed with exit code $_HDR10_RC (see above)";;
    esac
    rm -rf "$_HDR10_TMP"
fi

echo ""
echo "the sample apps have been created"
if [ -n "${_HDR10_SUMMARY:-}" ]
then
    echo "$_HDR10_SUMMARY"
fi
echo "If you used sudo permissions to execute this build_samples.sh script"
echo "please use sudo permissions when trying out the samples below as well"

echo "You can try the samples using:"
echo "  cd $_INSTALLDIR/apps"

echo "or follow the instructions in the documentation found in:"
echo "  $SAMPDIR/apps/doc"
echo ""
echo "you can modify the sources in $_INSTALLDIR/source and rebuild:"
echo "  cd $_INSTALLDIR"
echo "  $CMAKE $_INSTALLDIR/source"
echo "  make"
