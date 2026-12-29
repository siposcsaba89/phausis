Phausis RAW

GPU accelerated raw image processing application.

- **Gallery:** browse folders, rate with stars and flags, filter, search, and sort by sharpness
- **Large view:** one photo over the whole window with a filmstrip and 100% zoom
- **Editing without changing the original:** light, colour, tone curve, sharpening, noise reduction, crop, spot removal and lens corrections, with undo
  and a comparison of before and after
- **Colours:** profiles for each camera, and looks learned from the camera's own JPEGs
- **Import** from cameras and cards, and **export** as JPEG or TIFF
- **Raw files** of Canon, Nikon, Sony, Fujifilm, Olympus/OM System, Panasonic, Leica and Pentax, and DNG

The [manual](manual/en.html) ([magyarul](manual/hu.html)) explains all of it and lists the supported cameras.

## Build on Linux

Tested on Debian 13 with GCC 14. You need GCC 14 or later, CMake 3.25 or later (4 for the test of the kernels), and a [vcpkg](https://github.com/microsoft/vcpkg)
that is a full git clone.

```sh
sudo apt install g++ cmake ninja-build git curl zip unzip tar pkg-config python3 python3-venv \
    autoconf autoconf-archive automake libtool \
    libx11-dev libxext-dev libxcursor-dev libxi-dev libxfixes-dev libxrandr-dev libxrender-dev libxtst-dev \
    libwayland-dev libwayland-bin libxkbcommon-dev libegl-dev

git clone --recursive -b devel https://github.com/siposcsaba89/pixellight.git
cd pixellight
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
