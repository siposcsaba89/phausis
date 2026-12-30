<p align="center"><img src="release/public/docs/pictures/icon.svg" width="112" alt="Logo of Phausis RAW"></p>
<h1 align="center">Phausis RAW</h1>
<p align="center">A fast, free raw photo editor for Windows, Linux and Android</p>
<p align="center"><a href="https://siposcsaba89.github.io/phausis/">Website</a> · <a href="https://github.com/siposcsaba89/phausis/releases">Download</a> · <a href="https://siposcsaba89.github.io/phausis/manual/en.html">Manual</a> · <a href="https://siposcsaba89.github.io/phausis/hu.html">Magyar</a></p>

![Phausis RAW with an open photo](release/public/docs/pictures/editor-en.jpg)

Phausis RAW is a free raw developer for Windows, Linux and Android. You develop your photos on the graphics card and export them as JPEG or TIFF. It never changes
the raw file. This is a **beta**: it can contain faults. Keep backups of your photos and edits.

- **Gallery:** browse folders, rate with stars and flags, filter, search, and sort by sharpness
- **Large view:** one photo over the whole window with a filmstrip and 100% zoom
- **Editing without changing the original:** light, colour, tone curve, sharpening, noise reduction, crop, spot removal and lens corrections, with undo
  and a comparison of before and after
- **Colours:** profiles for each camera, and looks learned from the camera's own JPEGs
- **Import** from cameras and cards, and **export** as JPEG or TIFF
- **Raw files** of Canon, Nikon, Sony, Fujifilm, Olympus/OM System, Panasonic, Leica and Pentax, and DNG

The [manual](manual/en.html) ([magyarul](manual/hu.html)) explains all of it and lists the supported cameras.

## Download

The [releases](https://github.com/siposcsaba89/phausis/releases) have the installers, the newest first.

**Windows 10 and 11, 64 bit:** `Phausis-VERSION-setup.exe`. It needs no administrator rights.

**Windows 11 on ARM,** for computers with a Snapdragon processor: `Phausis-VERSION-arm64-setup.exe`. This is an experiment: automatic tests on an ARM
computer have passed, but it has not been tested on a Windows computer with a Snapdragon yet. On Android, Phausis runs on Snapdragon chips.

The installers aren't signed yet, so Windows SmartScreen warns about an unknown program. Compare the SHA-256 first, as described below. Then choose "More info" and
"Run anyway".

**Linux, 64 bit:** `Phausis-VERSION-linux-x64.sh`, for Ubuntu 24.04 and distributions that are as new or newer (glibc 2.38, libstdc++ of GCC 14). Run it in a
terminal:

    sh Phausis-VERSION-linux-x64.sh

It installs for you alone, into `~/.local/opt/phausis`. `sh ~/.local/opt/phausis/uninstall.sh` removes it.

**Android 12 or newer, for tablets and phones:** `Phausis-VERSION-android.apk`. Tap the downloaded file, and allow your browser or file manager to install apps when
Android asks. It needs a graphics chip with Vulkan 1.1.

Windows and Linux need a graphics driver with Vulkan 1.2. To update, install the new file in the same way. Your edits and settings stay.

## Checking the download

Each file has another one with the same name and `.sha256`. The numbers have to be the same.

Windows, in PowerShell:

    Get-FileHash Phausis-VERSION-setup.exe

Linux, with both files in the same folder:

    sha256sum -c Phausis-VERSION-linux-x64.sh.sha256

This shows that the download is complete and is the file of the release.

## Reporting a problem

Open an [issue](https://github.com/siposcsaba89/phausis/issues), in English or Hungarian. Write the version, your system and graphics card, what you
did, and what happened.

Without a GitHub account, write to phausis@outlook.com.

**Issues are public. Everybody can read them and download what you attach.** The program can make a problem report, a ZIP file on your desktop: the **?** button at the
top right, then "Problem report…". It leaves out your name, but it holds the names of your photo files, and crash files can hold small parts of the program's memory.
Look into it before you attach it. If you don't want to make it public, describe the problem without it. Attach a photo only if everybody may see it.

## Build on Linux

Tested on Debian 13 with GCC 14. You need GCC 14 or later, CMake 3.25 or later (4 for the test of the kernels), and a [vcpkg](https://github.com/microsoft/vcpkg)
that is a full git clone.

```sh
sudo apt install g++ cmake ninja-build git curl zip unzip tar pkg-config python3 python3-venv \
    autoconf autoconf-archive automake libtool \
    libx11-dev libxext-dev libxcursor-dev libxi-dev libxfixes-dev libxrandr-dev libxrender-dev libxtst-dev \
    libwayland-dev libwayland-bin libxkbcommon-dev libegl-dev

git clone --recursive -b devel https://github.com/siposcsaba89/phausis.git
cd phausis
export VCPKG_ROOT=~/vcpkg
cmake --workflow --preset release-linux
./build/release-linux/clients/desktop/Release/phausis
```

The preset `release-linux-shared` builds the same with shared libraries. This puts either of them into a folder that can be
copied to another computer with the same or a newer Linux:

```sh
cmake --install build/release-linux-shared --config Release --component release --prefix Phausis --strip
```

The first build takes long, because vcpkg downloads and builds the libraries. The last step of the workflow runs the tests
that need no graphics chip.

Phausis needs a Vulkan 1.2 driver, or 1.1 with timeline semaphores, with 8-bit and 16-bit numbers in its calculations. Without a graphics chip it runs on
the processor with llvmpipe (`mesa-vulkan-drivers`), which is slow. The Direct3D driver of WSL (dzn) cannot run it, so WSL
uses llvmpipe too.

## Licence

Phausis is under the [Apache License 2.0](LICENSE). Some parts were made by others and keep their own licences: [NOTICE](NOTICE) names those in this
repository, and [CREDITS.md](clients/desktop/CREDITS.md) all others. The names Phausis and Phausis RAW and the logo are not covered by the licence.
