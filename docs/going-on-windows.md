# Going on with the work on Windows

Written on 2026-12-29, after two days of work on Linux on the same computer. Read this first, then "Next, in the suggested order" in `TODO.md`.

## What happened on Linux

- The program is called **Phausis RAW** now, short Phausis, with the ID `app.phausis` on Android and a new icon. There is no code for data of the old name: settings
  start empty, and old edit files end in `.pixellight.json` while the program reads `.phausis.json`. The name of this repository did not change.
- The import finds cameras by itself on Linux, goes on in the background, tells when it is finished, and can offer photos again that are no longer in the folder.
- The window comes back where it was, also maximised. The gallery has a box to select all.
- The touch layout has a gallery. Android can export in the background, share, back up and restore. The app ran on the Galaxy S10e without a fault.
- Update notice, removal of the settings when uninstalling, licence of the beta, publishing to a public repository, public page with a feedback page.
- Licences: ScanCode and a comparison with eight open projects found nothing unknown. CVLight has no GPL text any more, and the parts from the Adobe DNG SDK carry its notice.

In the evening of 2026-12-29 Windows built it on the owner's laptop (probably with the Intel Arc Pro 140T named on the page, ask the owner), the program ran there and all tests passed. The list below under "What to
test on Windows" has not been gone through.

After that came, on Linux: the filmstrip scrolls with the wheel, a touchpad and a finger and has a slider for its size; the upright large view has the strip, flags and stars in
one place; the manual has parts for tablets and Linux and new pictures; the release script takes the APK; `tools/winget/make.py` writes the manifest for winget.

Last state on Linux, commit `b7f1156`: the installer was built in the container, 794 tests passed there, one was skipped because the container's clock runs in UTC, and none
failed. Installing and removing it on a clean Ubuntu 24.04 worked. The test app on the owner's tablet is older, of commit `e981d1f`, and has all changes for the tablet.
Not tried by hand: two fingers on a real touchpad, a touch screen with the computer layout, the size of the filmstrip after a restart, a phone held upright with the new
large view, `winget` with the manifest.

## First steps

1. The clone in `D:\Projects\PixelLight` is on `devel` of 2026-12-28 and only behind. Seen from Linux many files look changed there, probably only because of
   line ends. Look with `git status` on Windows before throwing anything away. Then:

       git pull --ff-only
       git submodule update --init --recursive

2. The folder `D:\actions-runner` has a file `.env` with the old names. Rename two of them, otherwise the release stops at its first step:
   `PIXELLIGHT_VCPKG_WORK` becomes `PHAUSIS_VCPKG_WORK`, and `PIXELLIGHT_INNO_SETUP` becomes `PHAUSIS_INNO_SETUP`.
3. `gh auth login` with the account of the owner. `publish.sh` uses this login.
4. Build in a new build folder, because names of targets and files have changed: `cmake --workflow --preset release-clang` in a Visual Studio x64 environment. For daily work the preset of
   `CMakeUserPresets.json` can stay.

## What to test on Windows

Use copies of photos.

- [x] It builds, and all tests pass once (laptop, 2026-12-29), and again on this computer (843 tests, one skipped itself).
- [x] The installer without questions: normal, with `/DIR="D:\some folder"`, which is what `winget --location` uses, an update over it, and the removal.
- [ ] The installer with its windows, and the removal that also deletes the settings.
- [x] Start and close three times: the window must not move, and a maximised one must come back maximised (`TitleBar::install` in `system_windows.cpp` was changed without a Windows build).
- [ ] The new icon in the start menu, the taskbar and the title bar.
- [ ] Import from the camera and from a card. In the background while editing, the message at the end, the taskbar when another window is in front.
- [ ] Closing during an import asks first. This was never tried by hand, not on Linux either.
- [ ] Importing photos again that are no longer in the folder of their day.

## What is left before beta 2

| What | Who |
|---|---|
| Everything above on Windows | Owner and Claude |
| Tablet, and a monitor on the S25 or the tablet. The layout is chosen in the settings | Owner |
| The permanent key for Android, with two backups. Never in git or in a chat | Owner and Claude |
| Read the release text `release/notes/1.0.0-beta.2.md`, and the new parts of the manual | Owner |
| Put the permanent key into the settings of the runner on Windows and its fingerprint into `clients/android/release-key.sha256`. The workflow then signs the app | Owner and Claude |
| A runner for Linux in WSL (Tumbleweed, with podman) on the same computer, and its login for CVLight ("The runner on Linux" in `release.md`) | Owner and Claude |
| Try the installer for Windows on ARM on an ARM computer. Nothing of it has run yet | Owner |
| One run of the workflow on `devel`, which publishes nothing ("An installer without a release" in `release.md`) | Owner and Claude |
| Manifest for winget ("winget" in `release.md`). It is sent in after the release, because it needs the public download | Claude |
| Variable `PUBLIC_REPOSITORY` = `siposcsaba89/phausis-releases` in this repository, then GitHub Pages in the public one. From then on a push to `master` publishes everything, also the page | After the owner's yes |
| All tests once more on Windows, for the commit of the release. The `*Layout*` filter leaves out `UiFiles*`, so take both after changes of the window | Claude |
| The owner reads the page in both languages and says yes to the release | Owner |

## Decided by the owner

- Name, icon, ID: see above. Edits stay in our own JSON file. Stars in XMP files come after beta 2.
- Reports: only the forms of GitHub and phausis@outlook.com for beta 2. The own form in `tools/feedback_server` is finished and waits. Nothing is on the owner's server.
- The owner's photos on the page and the owner's name there and in the licence may be public. Their private e-mail address may not: commits in the public repository use the no-reply address of GitHub.
- The APK comes with beta 2 as an experiment. Windows on ARM comes with beta 2 too, Linux on ARM later.
- One workflow makes all versions, and they are published only together, with the page. What goes to `master` is agreed with the owner before each push.
- Adobe RGB, with Display P3, comes right after beta 2.
- The beta is free and may not be passed on. **The source stays private.** Open source is not decided. The suggestion is GPL 3 after beta 2, with an exception for the Adobe DNG SDK, the
  LibRaw files under the LGPL instead of the CDDL, a rule for contributions, and a fresh copy without the old history, which has the owner's private address.
- `devel` may be pushed without asking. Publishing, `master`, keys, devices and the server need a yes each time.
- Critical changes are reviewed by Fable.

## Only on the Linux system

Nothing here is needed on Windows.

- `~/projects/pixellight-samples/77d`: 24 copies of the owner's photos. The originals are on the Windows drive.
- `~/projects/pixellight-worktrees/rename`: the second work folder, with the last test app for Android and the preview of the public page. Both can be built again:
  `clients/android/build_app.sh`, and `python tools/public_page/make.py <folder>`.
- `~/phausis-release`: the work folder of the container that builds the Linux installer.
- `~/tools`: the Android tools, and the key for test apps, which is also in `D:\Projects\PixelLight_handover\android-debug-key`.
- `Phausis.desktop` and icons in `~/.local/share`: the entry in the start menu for the test build.
