# Releases

A release is made on your own computer by two GitHub Actions runners, one on Windows and one on Linux, which can be WSL on the same computer. One workflow,
`.github/workflows/release.yml`, makes all four versions:

| Job | Runner | Makes |
|---|---|---|
| `windows (x64)` | Windows | `Phausis-VERSION-setup.exe` |
| `windows (arm64)` | Windows | `Phausis-VERSION-arm64-setup.exe`, cross-compiled |
| `android` | Windows | `Phausis-VERSION-android.apk`, signed with the permanent key |
| `linux` | Linux | `Phausis-VERSION-linux-x64.sh`, built in Ubuntu 24.04 with podman |

The jobs on Windows run one after another, the one on Linux at the same time. **Only when all four have worked, they are published,** together.

## Branches

| Branch | For | What happens on GitHub | Version |
|---|---|---|---|
| `devel`, and every other branch | Daily work | Nothing | `1.0.0-alpha.N`, N counts the commits |
| `master` | Finished work that comes from `devel` | Every push makes a release | `1.0.0-beta.1`, `1.0.0-beta.2` and so on |

## Making a release

1. Push `devel`, and the branches of the submodules `napalm` and `CVLight` too. The runner downloads all three.
2. Bring the work to `master` and push it. This is what starts the release:

       git switch master
       git merge --ff-only devel
       git push
       git switch devel

3. Start both runners if they aren't running (see below).
4. The workflow builds, runs the tests that need no graphics card and makes the installers. Only if all of this worked, it makes the tag, such as
   `v1.0.0-beta.2`, and a GitHub prerelease with the installers, their SHA-256 files and the debug files. Never make these tags yourself.
5. With the variable `PUBLIC_REPOSITORY` it then makes the public release and changes the public page. **So everything has to be decided before the push.**
6. Download the installers from the release and try them. `git fetch --tags` brings the tag to your computer.

If something fails, nothing is published. If the cause was not in the code, choose "Re-run failed jobs": the finished installers are kept for 30 days and are not
built again. Otherwise repair it and push again. The number isn't lost.
A second run on a commit that is already released ends at once with the message "Nothing to do".

**Waiting for the runners.** Each job waits in GitHub until its runner is started, but at most 24 hours. Then GitHub cancels it. In that case open the
run in Actions and choose "Re-run all jobs". If you push several times before the runner starts, only the newest commit is built. An
older run then says "Nothing to do", or GitHub shows it as cancelled. A run that has started is never stopped by a new push.

**An installer without a release.** Choose Actions, Release, Run workflow, and a branch other than `master`. The installers and the debug files are then only
attached to the run, for 30 days, and the app is a test app with the key for test apps. GitHub shows this button only after the workflow has reached `master`.

## The public repository

People download Phausis from https://github.com/siposcsaba89/phausis-releases, which has only the installers. This repository, with the source, stays private.

After the private release has worked, the job `publish-public` runs two scripts of `tools/public_release`:

1. `publish.sh` makes the release `vVERSION` there with the four installers and their SHA-256 files, never the debug files. Then it changes `latest.json`. An older
   version never replaces a newer one.
2. `publish_page.sh` writes what `tools/public_page/make.py` makes from the released commit: the page with the manual, README, licences and the forms for issues. It
   replaces and adds files, but deletes none.

The text of the release is `release/notes/VERSION.md`, such as `release/notes/1.0.0-beta.2.md`, or `release/notes/default.md` without such a file. It has to be in the
commit that is released. It is public, and so is all that `tools/public_page/make.py` writes. The tag there belongs to a commit of the public repository, so the source archives that GitHub
adds to a release have only what is in that repository.

The program finds new versions in `latest.json`:

    {"format": 1, "beta": {"windows": {"version": "1.0.0-beta.2", "page": "https://..."}, "linux": {...}, "android": {...}}, "final": {...}}

An entry that doesn't exist yet is left out. `windows` stands for both processors. `page` is the page of the release. Installed programs read this format, so change it only together with them.

### Setting it up

Without the variable of step 4 the job is skipped, and everything else works as before.

1. The repository `siposcsaba89/phausis-releases` is public, with issues. Leave "Immutable releases" off in its settings, or a release that was interrupted can't be completed.
2. The page comes with each release. To change it between releases, run `python tools/public_page/make.py FOLDER` with a clone of that repository, then commit and
   push it there. Commit with your no-reply address of GitHub, because the
   address of a commit is public. The forms need the labels `problem`, `camera`, `idea` and `magyar`. In the settings, Pages has to serve the folder `docs` of `main`.
   The texts of the page are in `tools/public_page/texts.py`, its pictures and style in `release/public/docs`. `phausis_dev --page-pictures` makes the screenshots.
3. Log in with `gh auth login` on Windows, with the account that starts the runner. The scripts use this login. Linux needs none.
4. In this private repository: Settings, Secrets and variables, Actions. Add the variable `PUBLIC_REPOSITORY` with `siposcsaba89/phausis-releases`. From then on every
   push to `master` publishes.

**With a token instead.** The login of `gh` reaches all your repositories, but whoever controls the runner has it anyway. For a runner with another account make a token: in the
settings of your GitHub account Developer settings, Personal access tokens, Fine-grained tokens, "Only select repositories" with this one repository, the permission
Contents: Read and write, and an expiry date. Save it as the secret `PUBLIC_RELEASE_TOKEN`. When it has expired, only `publish-public` fails. Make a new one, change the
secret, and choose "Re-run failed jobs".

The commits for `latest.json` and the page name `github-actions[bot]` as author and committer, so your address doesn't get into them. The releases show your account as their author.

To try the script without GitHub: `bash tools/public_release/test_publish.sh`, on Linux. It needs `jq`.

## winget

After a release download both Windows installers into a folder. `python tools/winget/make.py VERSION INSTALLERS FOLDER` then writes the manifest. It needs the
installers that are in the public repository, not other builds of them, because of the SHA-256.

1. `winget validate FOLDER`
2. `winget settings --enable LocalManifestFiles` once, as administrator. Then `winget install --manifest FOLDER`, and again with `--location "D:\some folder"`.
3. Send it to https://github.com/microsoft/winget-pkgs as a pull request, in `manifests/c/CsabaSipos/PhausisRAW/VERSION`. The identifier `CsabaSipos.PhausisRAW` cannot be
   changed easily afterwards. The request is public, so commit with the no-reply address of GitHub.

## Version numbers

GitVersion works them out from the branch and the tags. Its settings are in `GitVersion.yml`.

**1.0.0 and later.** When a beta is good enough, choose Actions, Release, Run workflow, the branch `master`, and tick "Final version". This builds the newest
commit of `master` again as `1.0.0` and releases it as a normal release. From then on the versions are `1.1.0-alpha.N` on `devel` and
`1.1.0-beta.1` with the next push to `master`, without changing anything. For another number, such as 2.0.0, change `next-version`.

To see the version of a commit, run in PowerShell:

    dotnet tool restore
    dotnet dotnet-gitversion /showvariable SemVer

A normal build doesn't ask GitVersion. It is called `0.0.0-dev`, unless CMake gets `-DPHAUSIS_VERSION=1.0.0-alpha.4`. The About page, the log, the
problem report and `phausis-cli --version` add the commit: `0.0.0-dev (1857360)`, or `0.0.0-dev (1857360, changed)` when tracked files, also those of a
submodule, were changed. `cmake/build_version.cmake` finds it in every build and changes one small source file only when the text is another one. Without git, as in a
downloaded archive, the commit is left out. File properties, the installer and the name of a problem report have only the plain version, and a
version given with `-DPHAUSIS_VERSION` is shown everywhere as it is.

The Android app has the number of GitVersion, such as `1.0.0-alpha.647`, inside and in the settings of Android. See "The window on Android" in
[android-plan.md](android-plan.md).

GitVersion stays at 6.8.2, because version 7 needs .NET 10.

## The runner on Windows

It has to be a Windows computer with these. The workflow contains no paths of a computer. Its first step checks what is there, and says what is missing.

| What | How the workflow finds it |
|---|---|
| Visual Studio with the C++ tools, also "MSVC ARM64/ARM64EC build tools", and a Windows SDK | By itself, with `vswhere` |
| CMake, Ninja, Git, PowerShell 7, the .NET SDK 8, Python 3.7 or later, and the GitHub CLI `gh`, logged in for the public repository | `PATH` of the account that starts the runner |
| LLVM with `clang-cl` and `lld-link` | `PATH` too |
| vcpkg, a full git clone. Nothing has to be installed in it | `VCPKG_ROOT` |
| The binary cache of vcpkg | `VCPKG_DEFAULT_BINARY_CACHE` |
| A folder for the working files of vcpkg | `PHAUSIS_VCPKG_WORK` |
| Inno Setup 7.1.1 | `PHAUSIS_INNO_SETUP` |
| The Android SDK, the NDK r30 and a JDK 21 | `ANDROID_HOME`, `ANDROID_NDK_HOME`, `JAVA_HOME` |
| The libraries for Android, installed in the clone as in [android-plan.md](android-plan.md) | `VCPKG_ROOT` |
| The permanent key for Android, only for `master` | `PHAUSIS_KEY_FILE`, `PHAUSIS_KEY_ALIAS`, `PHAUSIS_KEY_PASSWORD_FILE` |
| The folder of the key for test apps, for other branches | `PHAUSIS_ANDROID_TEST_KEY` |
| About 6 GB of free space in the folder of the runner, and 4 GB on the drive of `PHAUSIS_VCPKG_WORK` when libraries have to be built | |

The variables are in the file `.env` in the folder of the runner, one in each line and without quotes. The folders must exist. The runner reads the
file when it starts, so start it again after a change. On this computer:

    VCPKG_ROOT=E:\vcpkg
    VCPKG_DEFAULT_BINARY_CACHE=E:\vcpkg_cache
    PHAUSIS_VCPKG_WORK=E:\vcpkg_release
    PHAUSIS_INNO_SETUP=E:\tools\innosetup-7.1.1
    ANDROID_HOME=E:/tools/android-sdk
    ANDROID_NDK_HOME=E:/tools/android-sdk/ndk/30.0.16248370
    JAVA_HOME=E:/tools/jdk-21
    PHAUSIS_ANDROID_TEST_KEY=E:/tools/android-debug-key
    PHAUSIS_KEY_FILE=...
    PHAUSIS_KEY_ALIAS=...
    PHAUSIS_KEY_PASSWORD_FILE=...
    CMAKE_BUILD_PARALLEL_LEVEL=6
    VCPKG_MAX_CONCURRENCY=6

The key and its password stay on this computer: the workflow gives them only to the program that signs. Its fingerprint has to be in `clients/android/release-key.sha256`.
The last two limit the parallel jobs and can be left out.

### The compiler and the presets

A release is built with clang-cl. Phausis also builds with MSVC and exports the same files, bit by bit, but MSVC decodes losslessly compressed photos
more slowly (December 2026, LLVM 23.1.3 and MSVC 14.52, time of MSVC in relation to clang-cl):

| CR2 | CR3 lossless | CR3 C-RAW | ARW lossless | ARW compressed | NEF | ORF | Export of 6 photos | On one thread |
|---|---|---|---|---|---|---|---|---|
| 1.14 | 1.25 to 1.32 | 0.97 | 1.12 | 1.04 | 1.04 to 1.06 | 1.04 | 1.02 | 1.05 |

To release with MSVC, which needs no LLVM, change the `preset` of x64 in the job `windows` of the workflow to `release-msvc` and take the two programs of LLVM
out of its first step.

`CMakePresets.json` has the options of a release. To build one yourself, open the "x64 Native Tools Command Prompt" of Visual Studio, set
`VCPKG_ROOT` (the prompt can bring one of its own) and run in the folder of Phausis:

    cmake --workflow --preset release-clang

This configures, builds and tests in `build/release-clang`. `release-msvc` does the same with MSVC and needs no LLVM. The single steps
are `cmake --preset`, `cmake --build --preset` and `ctest --preset`, each with the name.

### Windows on ARM

The job `windows (arm64)` cross-compiles for ARM, with the preset `release-clang-arm64`, the triplet `arm64-windows-release` in `triplets` and the component
"MSVC ARM64/ARM64EC build tools" of Visual Studio, which the runner needs. `CMakeLists.txt` makes ARM round like x64, or an edit would not find its colour
profile on the other processor.

The job `arm-test` then tries it on an ARM computer of GitHub, which counts against the allowance of the plan. `release/test_windows_arm.ps1` runs the test programs,
installs Phausis, opens and closes its window and removes it. That computer has no graphics card, so Mesa's `lavapipe` calculates Vulkan on the processor. The job gets no
source and no secrets, only what the installer has too and the test programs, so the few tests that read the source are left out. The release does not wait for it. **It says nothing about a real graphics driver of
Qualcomm:** try the installer on such a computer when there is one.

To build it yourself, open the "x64_arm64 Cross Tools Command Prompt", set `VCPKG_ROOT`, build with `cmake --preset release-clang-arm64` and
`cmake --build --preset release-clang-arm64`, and make the installer as below, with `/DArm64` for `ISCC.exe`.

### Leaving out a compression of Panasonic

US patent 8,275,207 may cover decoding the compression with differences of Panasonic (RawFormat 4 and 6: most cameras before 2022 and small ones since) until about January 2030. The CMake option
`PHAUSIS_PANASONIC_DIFFERENCE_CODING` is ON by default. With `-DPHAUSIS_PANASONIC_DIFFERENCE_CODING=OFF` in the configuration this code is not compiled at all: such a photo is refused with a
message that says why, and its tests are skipped. RawFormat 5 and 8 always work. If you release this way, change the list of cameras in the manual too.

### Libraries

A release is built from the library versions written in the repository, not from what is installed in `E:\vcpkg`. `vcpkg.json` lists the libraries and
the two `baseline` commits in `vcpkg-configuration.json` fix the version of every one, including those they need themselves. One is a commit of vcpkg,
the other a commit of our own ports (dng-sdk and xmp-toolkit-sdk).

The workflow uses the triplet `x64-windows-release`, which has no debug libraries. Development builds use `x64-windows` from the classic `E:\vcpkg`, so
they can have other versions than a release. Keep them the same: see "Updating the libraries".

The libraries are installed into the build folder of the run. They come from the binary cache if they were built before with the same version, port
files, triplet and compiler. Otherwise vcpkg builds them from source, which took 10 minutes with 5 jobs for all of them.

**What the clone in `VCPKG_ROOT` still decides.** vcpkg takes the ports from its own copy in the folder `registries` of `PHAUSIS_VCPKG_WORK`. Every run
updates that copy from GitHub, so it needs the internet, but not much is downloaded after the first time. The clone gives the program
`vcpkg.exe`, the triplets and the shared build scripts:

- If the clone is older than the baseline, its program and scripts may not suit the newer ports. The step "Prepare vcpkg" then stops the
  workflow and says so.
- If you update the clone, the library versions of a release stay the same. But new scripts, a new `vcpkg.exe`, or a new Visual Studio, CMake or PowerShell can
  change the key of the cache. The next release then builds some or all libraries again, once, with the new tools.

**Updating the libraries.**

1. Update `E:\vcpkg` with `git pull` and `bootstrap-vcpkg.bat`, and the installed packages with `vcpkg upgrade` and our own ports as
   `--overlay-ports`. It first only shows what it would build. Read that, because other projects use this clone too and a large library can fill
   the drive, then repeat it with `--no-dry-run`. Build Phausis and try it.
2. Write the commit that `git -C E:\vcpkg rev-parse HEAD` shows into `vcpkg-configuration.json` as the baseline of the default registry.
3. If our own ports changed, push them, with their entry in `versions/`, and write that commit into the other baseline.
4. See what a release would use, in the folder of Phausis. This installs nothing:

       $env:X_VCPKG_REGISTRIES_CACHE = 'E:/vcpkg_release/registries'   # exists after the first release
       E:\vcpkg\vcpkg.exe install --dry-run --x-feature=tests --triplet x64-windows-release --host-triplet x64-windows-release --x-install-root=build/plan

   The list doesn't say what comes from the cache. With `--only-binarycaching` in place of `--dry-run` vcpkg installs into `build/plan`, but stops instead of building.

The cache is never cleaned by itself. Old files in it can be deleted: what is missing is built again. What is in `PHAUSIS_VCPKG_WORK` can be deleted too.

### Installing it

1. On GitHub open the repository, then Settings, Actions, Runners, New self-hosted runner, Windows, x64.
2. Follow the commands shown there, in a folder with a short path such as `D:\actions-runner`. The token in them is valid for one hour.
3. `config.cmd` asks some questions. The defaults are right: the workflow asks for the labels `self-hosted`, `Windows` and `X64`, which every
   runner on Windows gets.
4. It also asks whether to run as a service. For a private computer answer **no**.
5. Write the variables above into the file `.env` in this folder.

**Started by hand, with your own Windows account (recommended).** Run `run.cmd` when you make a release and close it afterwards. It uses
your git login for `CVLight`, and nothing can run on your computer at other times. While it runs, the workflow has the same rights as you,
so it can read your files.

**As a service.** It always waits for work and needs administrator rights to install. By default it uses the account `NETWORK SERVICE`.
That account sees fewer of your files, but it has neither your git login for `CVLight` nor the `PATH` of your user, so it needs the secret below.

A separate Windows account without administrator rights, also started by hand, protects your files best. It needs its own git login or the secret.

### Keeping it safe

- Whoever can push to the repository can run programs on this computer. Give write access only to people you trust.
- Never add `pull_request` to a workflow that uses this runner.
- If this repository becomes public, remove the runner first. The public repository for the installers needs no runner.
- The actions of others are fixed to one commit. When you update one, copy the commit of the new version from its own repository.

## Access to CVLight

`CVLight` is on Azure DevOps. Normally no secret is needed: git on this computer already has a login for it, and a runner started by hand with
your account uses it. To check it, run in PowerShell in the folder of Phausis:

    git ls-remote https://siposcsaba89.visualstudio.com/DefaultCollection/_git/CVLight

If the login has expired, a window asks for it there. The workflow never shows a window: it stops with "Could not get the submodules".

Only a runner with another account needs a secret. Make a personal access token in Azure DevOps with only the scope Code (Read) for this one
organization. Put it in GitHub under Settings, Secrets and variables, Actions, with the name `CVLIGHT_TOKEN`. The workflow uses this name in one
place, the step "Get the submodules".

## The installer

- It installs for one user into `%LOCALAPPDATA%\Programs\Phausis` and needs no administrator rights.
- Edits and settings are in another folder, `%LOCALAPPDATA%\Phausis`. An update never changes it, and the
  installer refuses to install into it. After an uninstall a question, with No as the default, offers to delete the settings, logs and caches in it, by a fixed list of
  names in `release/phausis.iss`. Edits, presets, looks, `imported.db` and unknown files always stay. A silent uninstall asks nothing and deletes none of it.
- To update, run the new installer. Files the new version no longer has are removed.
- While Phausis runs from the folder, installing and uninstalling ask to close it.
- **It isn't signed.** Windows SmartScreen will warn that the program is unknown: "More info", then "Run anyway". Only a code signing
  certificate changes this. Until then people can compare the file with the SHA-256 in the release.

To make one without GitHub, build with the preset `release-clang`, then run in PowerShell in the folder of Phausis:

    cmake --install build/release-clang --config Release --component release --prefix build/Phausis
    & "$env:PHAUSIS_INNO_SETUP\ISCC.exe" "/DProgramFolder=$PWD\build\Phausis" "/O$PWD\build" release\phausis.iss

Use an empty folder: everything in it goes into the installer. If CMake doesn't find the Visual C++ runtime, give it the folder with
`-DPHAUSIS_MSVC_RUNTIME=...\VC\Redist\MSVC\...\x64\Microsoft.VC145.CRT`.

### Reading a crash

Every release has a file `Phausis-VERSION-debug-files.zip` with the three programs and their pdb files. It stays as long as the release. Testers don't need it.
Unpack it, open the crash dump in Visual Studio or WinDbg, and give the folder as the symbol path. The source is the tag of the version.
These files are only in the private release, never in the public repository, because they show names and the structure of the source.

### Why Inno Setup

| | Inno Setup 7 | NSIS 3 | WiX 7 |
|---|---|---|---|
| For one user, without administrator | One line | By hand | Possible, with more rules |
| Upgrade and uninstall | Built in | By hand | Built in |
| Hungarian | Included | Included | Included |
| Cost for commercial use | Free by its licence. The authors ask commercial users with more than 5000 USD of yearly revenue to buy a licence, but don't require it | Free | A maintenance fee for its releases from 10,000 USD of yearly revenue |

## Linux

The installer is built in Ubuntu 24.04 with `tools/linux_release`, so it runs there and on newer distributions. It holds the libraries of Phausis,
but not the graphics driver, the Vulkan loader, X11, Wayland, D-Bus or gvfs, which come from the system.

`sh Phausis-VERSION-linux-x64.sh` installs into `~/.local/opt/phausis`, or into `/opt/phausis` as root, and adds the menu entry and the links
to the programs. `--prefix=FOLDER` chooses another folder. `uninstall.sh` in that folder removes what the installer wrote and nothing else.
With `--purge` it also removes the settings and logs in `~/.local/share/Phausis` and the caches in `~/.cache/Phausis`, only of the user who calls it and only by a
fixed list of names. Edits, presets, looks, `imported.db` and unknown files always stay. A new file that the programs write there has to be added to both lists, or it stays.

### The runner on Linux

Its jobs run with your rights and can reach your keys and logins, so start it only for a release. The keyring has to be unlocked for the
login of `CVLight`. The runner program needs `libicu`.

It can be a distribution in WSL. It needs `git` and `podman`, and about 5 GB of free space. The compiler is in a container.

1. On GitHub: Settings, Actions, Runners, New self-hosted runner, Linux, x64. Follow the commands shown there. Don't install it as a service.
2. Put the limits for parallel jobs into the file `.env` of the runner, as on Windows. Both runners work at the same time, so count them together.
3. Start it with `./run.sh` when you make a release. It uses your git login for `CVLight`, or the secret `CVLIGHT_TOKEN`.
4. The work folder is `~/phausis-release`, or the variable `PHAUSIS_LINUX_WORK` in the file `.env` of the runner. It keeps the compiled
   libraries, so only the first build takes long.

**The login for `CVLight` in WSL** is in the keyring of GNOME (`gnome-keyring` and `git-credential-libsecret`), only for this address:

    git config --global --add credential.https://siposcsaba89.visualstudio.com.helper ''
    git config --global --add credential.https://siposcsaba89.visualstudio.com.helper /usr/libexec/git/git-credential-libsecret

The first `git ls-remote` asks for the login, where the password is a token of Azure DevOps with the scope Code (Read). The keyring asks for its own password once after
each start of WSL, so run `git ls-remote` for `CVLight` before `./run.sh`: the workflow can't answer a window.

To build one without GitHub, see `tools/linux_release/README.md`. To try an installer, on a clean system or in a container:
`bash tools/linux_release/test_install.sh Phausis-VERSION-linux-x64.sh`. It works in a home folder of its own.

## Telling about a newer version

An installed Phausis can look once a day whether there is a newer version, after the user has allowed it. It only shows a button for the page of the release.
The CMake variable `PHAUSIS_UPDATE_ADDRESS` has the https address of `latest.json` in the public repository (see "The public repository") as its default. When it is
empty, nothing of this shows. Installed programs keep the address they were built with, so don't rename that repository or its branch `main` after the first release.
The same holds for `feedback.html` on the public page, which the program opens for problems and ideas (`clients/desktop/src/logic/feedback_page.cpp`).

- A beta offers the newer one of `beta` and `final`, a final version only `final`, which must not name a beta.
- `page` must be on `github.com` or on the host of the file, without `%`, `&` and other special characters. Otherwise the entry is not used.
- Unknown fields are ignored. With another number in `format`, installed programs ignore the whole file.
- The file can have 64 KB. On Linux the program `curl` of the system reads it.
- Only a beta or final version with `installed-files.txt` beside it looks. Development builds and Android never do.

`phausis_dev --fake-renderer --check-updates` checks the window without the network.

## Publisher and licences

The publisher is Csaba Sipos. The name is in `cmake/program_version.cmake`, and the installer takes it from the program. It is also in the headers
of `crx.cpp`, `nikon_compressed.cpp` and `camera_matrices.cpp`, because their licence, the CDDL, wants whoever changed them to be named. The source of these
three files is installed in `licences\libraw-source`.

`release/LICENCE.txt` is the licence of the beta: free to use, also for paid photo work, but not to pass on. The source stays private. The Windows installer
shows it, in Hungarian from `LICENCE.hu.txt`, and wants it accepted. The Linux installer names the file and asks nothing. An installation without questions
(`/VERYSILENT`) shows nothing. `release/COPYRIGHT.txt` says that the parts of others keep their licences. All three are installed with the programs.

## Open decisions

1. **Licence of Phausis.** `release/LICENCE.txt` is a draft that no lawyer has read. Have it read, also for the consumer law of the EU, before many
   people use the program or it costs money. It has no contact address and doesn't say which country's law counts. It is only for beta versions, so 1.0.0 needs a
   decision and a new text.
2. **Licence of the DNG SDK.** `release/dng-sdk-licence.txt` is the text that Android and ScanCode publish, and both copies agree. Compare it once with Adobe's page,
   https://www.adobe.com/support/downloads/dng/dng_sdk_eula_mac.html, which programs can't read. The use is free. The notices of Adobe have to be kept, its names and logos
   may not advertise the program, and whoever distributes the SDK in a commercial product has to protect Adobe from claims that come from it.
3. **Signing.** Whether to buy a certificate.

## Opening a crash file

A problem report of a tester has crash files, `.dmp`, in its folder `logs`. The last line of the `.log` with the same name says what happened. To see where:

1. Read the version in the first line of the log. Its release in the private repository has the installer and `Phausis-VERSION-debug-files.zip` with the `.pdb` files. Every build has other addresses.
2. Put the `.dmp`, the `.exe` and `.dll` files of the installed program and the `.pdb` files into one folder.
3. Open the `.dmp` in Visual Studio and choose "Debug with Native Only". The first time, allow the symbols of Microsoft. The call stack shows
   the functions and lines. Or with LLVM, which needs a `python3.dll` in `PATH`:

       lldb -o "settings set target.exec-search-paths C:/crash" -o "target create --core C:/crash/NAME.dmp" -o "bt all"

A dump holds the stacks of all threads, and no photos. A stop without a dump was a power cut, the Task Manager, or an error for which Windows ends a
program at once, such as a damaged heap.
