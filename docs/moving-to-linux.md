# Going on with the work on Linux

The way back is in [going-on-windows.md](going-on-windows.md).

Written on 2026-12-28, when the owner moved the work from Windows to the Linux system of the same computer. "TODO.md" says where the work stands and what is left.
The Windows drives stay as they are. Everything in git is on the servers.

## Before leaving Windows

"Fast startup" is on, so an ordinary shutdown leaves the Windows drives in a state in which Linux can only read them, or should not touch them. Choose
**Restart**, not "Shut down", and boot Linux from there.

## The first steps

1. Install what "Build on Linux" in `README.md` lists. It was tested on Debian 13 with GCC 14, and needs GCC 14 or later. The pictures of the repository need Git LFS too:
   `sudo apt install git-lfs && git lfs install`.
2. Log in to GitHub (`gh auth login`, or an SSH key) and to Azure DevOps for CVLight, which needs its own login (a personal access token or an SSH key).
3. Clone into the home folder, not onto a Windows drive: `git clone --recursive -b devel git@github.com:siposcsaba89/pixellight.git`.
   The commits of the submodules lie on the branches `linear-noise` (CVLight) and `older-phones` (napalm).
4. `napalm` has an HTTPS address. The password saved on Windows was refused when pushing, so push over SSH:
   `git -C submodules/napalm remote set-url --push origin git@github.com:siposcsaba89/napalm.git`.
5. Run the workflow of `README.md`: `cmake --workflow --preset release-linux`. It builds the libraries too, which takes long the first time, and runs the tests without graphics.
6. Install the driver of the graphics card with Vulkan, look at `vulkaninfo --summary`, and run the tests of the graphics chip and the program.

## What to check first on Linux

The last Linux build is older than the work of 2026-12-28. Since then these parts have changed code that only Linux or Android uses:

- `submodules/core/src/file_system.cpp`: names are given with `renameat2()`, then `link()`, then by checking first. Exports, edits and renaming go through it.
- `submodules/core/src/file_replacing.*` and `file_saver.*`: saving where nothing can be replaced in one step.
- `clients/desktop/src/system/*_linux.cpp`: the folder watcher and the list of folders, which Android shares.
- The window and the kernels accept Vulkan 1.1 with two extensions.
- `common_tests` has a test that finds file access outside the one file system.

So run all tests once there, then open, edit, close, open again and export a sample photo.

## Files that are not in git

They are on the Windows drive D:, which Linux can open. `PixelLight_handover` has the small ones, copied together:

| In `D:\Projects\PixelLight_handover` | What for |
|---|---|
| `android-debug-key/debug.keystore` | Signs the Android app. With another key Android refuses to install over the present app, and removing the app loses its settings |
| `claude-memory/` | Notes of Claude about working on this project. On Linux they belong into the `memory` folder of the project below `~/.claude/projects` |
| `old-branches/*.bundle` | Old local branches of the submodules and of `vcpkg_custom_ports` that are on no server. Read with `git fetch <file>` |
| `scripts/` | Small scripts for the phone and for building. Their paths are of Windows |
| `notes/` | Reports of reviews from the build folder, and the results of the folder trials on the tablet |
| `CMakeUserPresets.json` | The presets of the Windows build |
| `PixelLight-*.apk` | The last app |

Larger, left in their place below `D:\Projects`:

- `PixelLight_desktop\build\raw_samples`: public raw files for tests, 1.4 GB.
- `PixelLight\build\phone_samples`: raw photos of the owner's Galaxy S25. Private: they are sent nowhere and do not go into git.
- `PixelLight_photo\build\exposure_reference`: the 247 reference pictures, 4.7 GB. They come from Windows and the GTX 1080. Another compiler may differ in the
  last digit, so make new ones on Linux before a change of the picture calculation, and compare with those.
- `PixelLight_desktop\build\touch_design`: the drawing of the touch layout that the owner approved.

## Android on Linux

The SDK, the NDK and the libraries in `E:\tools` and `E:\vcpkg` are for Windows and have to be installed again: the command line tools of Android with
`platform-tools`, `platforms;android-36`, `build-tools;36.1.0` and `ndk;30.0.16248370`, a JDK 21, and the libraries as "Building for Android" in `android-plan.md` says, with
`x64-linux` instead of `x64-windows` as the host triplet. `clients/android/build_app.sh` runs on Linux too. For the version number of a commit it needs `dotnet`.

- The owner installs the app on the tablet by tapping the file, because installing over the cable needs a Xiaomi login. On the Galaxy S10e `adb install -r` works.
- To use USB on Linux without root, `adb` needs a udev rule (`sudo apt install adb` brings one on Debian).

## Agreements about the owner's devices and photos

- The owner's photo collection is only read. Nothing is written, renamed, marked or deleted there.
- On the tablet and the phones only the app's own storage, `/sdcard/PixelLight-test` and `/data/local/tmp/pixellight` are used. No unlocking, no granting of permissions,
  no screenshots of private folder names, and no load without asking first.
- `devel` may be pushed without asking (since 2026-12-29). Anything public, `master` and the devices need a yes each time.
