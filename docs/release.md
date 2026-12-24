# Releases

A release is made on your own computer by a GitHub Actions runner. The workflow is in `.github/workflows/release.yml`.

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

3. Start the runner if it isn't running (see below).
4. The workflow builds, runs the tests that need no graphics card and makes the installer. Only if all of this worked, it makes the tag, such as
   `v1.0.0-beta.2`, and a GitHub prerelease with the installer and its SHA-256 file. Never make these tags yourself.
5. Download the installer from the release and try it once before you tell anybody. `git fetch --tags` brings the tag to your computer.

If something fails, there is no tag and no release. Repair it and push again, or choose "Re-run all jobs" if the cause was not in the code. The number isn't lost.
A second run on a commit that is already released ends at once with the message "Nothing to do".

**Waiting for the runner.** A push waits in GitHub until the runner is started, but at most 24 hours. Then GitHub cancels it. In that case open the
run in Actions and choose "Re-run all jobs". If you push several times before the runner starts, only the newest commit is built. An
older run then says "Nothing to do", or GitHub shows it as cancelled. A run that has started is never stopped by a new push.

**An installer without a release.** Choose Actions, Release, Run workflow, and a branch other than `master`. The installer is then only a file attached to
the run, for 30 days. GitHub shows this button only after the workflow has reached `master`.

## Version numbers

GitVersion works them out from the branch and the tags. Its settings are in `GitVersion.yml`.

**1.0.0 and later.** When a beta is good enough, choose Actions, Release, Run workflow, the branch `master`, and tick "Final version". This builds the newest
commit of `master` again as `1.0.0` and releases it as a normal release. From then on the versions are `1.1.0-alpha.N` on `devel` and
`1.1.0-beta.1` with the next push to `master`, without changing anything. For another number, such as 2.0.0, change `next-version`.

To see the version of a commit, run in PowerShell:

    dotnet tool restore
    dotnet dotnet-gitversion /showvariable SemVer

A normal build doesn't ask GitVersion. It is called `0.0.0-dev`, unless CMake gets `-DPIXELLIGHT_VERSION=1.0.0-alpha.4`.

GitVersion stays at 6.8.2, because version 7 needs .NET 10.

## The runner

It has to be a Windows computer with these. The paths are at the top of the workflow.

| What | Now |
|---|---|
| Visual Studio with the C++ tools and a Windows SDK | `E:\tools\VisualStudio\VisualStudio2026` |
| LLVM with clang-cl and lld-link | `E:\tools\llvm` |
| Ninja | `E:\tools\bin` |
| vcpkg with the packages of `vcpkg.json` and its feature `tests` already installed for `x64-windows` | `E:\vcpkg` |
| Inno Setup 7.1.1 | `E:\tools\innosetup-7.1.1` |
| GitHub CLI. It needs no login | `E:\tools\gh` |
| CMake, Git, PowerShell 7 and the .NET SDK 8, all in `PATH` | |
| About 3 GB of free space in the folder of the runner | |

### Installing it

1. On GitHub open the repository, then Settings, Actions, Runners, New self-hosted runner, Windows, x64.
2. Follow the commands shown there, in a folder with a short path such as `D:\actions-runner`. The token in them is valid for one hour.
3. `config.cmd` asks some questions. The defaults are right: the workflow asks for the labels `self-hosted`, `Windows` and `X64`, which every
   runner on Windows gets.
4. It also asks whether to run as a service. For a private computer answer **no**.

**Started by hand, with your own Windows account (recommended).** Run `run.cmd` when you make a release and close it afterwards. It uses
your git login for `CVLight`, and nothing can run on your computer at other times. While it runs, the workflow has the same rights as you,
so it can read your files.

**As a service.** It always waits for work and needs administrator rights to install. By default it uses the account `NETWORK SERVICE`.
That account sees fewer of your files, but it has neither your git login for `CVLight` nor the `PATH` of your user, so it needs the secret below.

A separate Windows account without administrator rights, also started by hand, protects your files best. It needs its own git login or the secret.

### Keeping it safe

- Whoever can push to the repository can run programs on this computer. Give write access only to people you trust.
- Never add `pull_request` to a workflow that uses this runner.
- If the repository becomes public, remove the runner first.
- The actions of others are fixed to one commit. When you update one, copy the commit of the new version from its own repository.

## Access to CVLight

`CVLight` is on Azure DevOps. Normally no secret is needed: git on this computer already has a login for it, and a runner started by hand with
your account uses it. To check it, run in PowerShell in the folder of PixelLight:

    git ls-remote https://siposcsaba89.visualstudio.com/DefaultCollection/_git/CVLight

If the login has expired, a window asks for it there. The workflow never shows a window: it stops with "Could not get the submodules".

Only a runner with another account needs a secret. Make a personal access token in Azure DevOps with only the scope Code (Read) for this one
organization. Put it in GitHub under Settings, Secrets and variables, Actions, with the name `CVLIGHT_TOKEN`. The workflow uses this name in one
place, the step "Get the submodules".

## The installer

- It installs for one user into `%LOCALAPPDATA%\Programs\PixelLight` and needs no administrator rights.
- Edits and settings are in another folder, `%LOCALAPPDATA%\PixelLight`. Neither an update nor an uninstall changes it, and the
  installer refuses to install into it.
- To update, run the new installer. Files the new version no longer has are removed.
- While PixelLight runs from the folder, installing and uninstalling ask to close it.
- **It isn't signed.** Windows SmartScreen will warn that the program is unknown: "More info", then "Run anyway". Only a code signing
  certificate changes this. Until then people can compare the file with the SHA-256 in the release.
- The pdb files, needed to read a crash, are attached to the run of the workflow for 90 days and not to the release.

To make one without GitHub, build with `BUILD_DESKTOP` on, then:

    cmake --install build/clang-cl --config Release --component release --prefix D:/Projects/PixelLight/build/PixelLight
    E:\tools\innosetup-7.1.1\ISCC.exe /DProgramFolder=D:\Projects\PixelLight\build\PixelLight /OD:\Projects\PixelLight\build release\pixellight.iss

Use an empty folder: everything in it goes into the installer. If CMake doesn't find the Visual C++ runtime, give it the folder with
`-DPIXELLIGHT_MSVC_RUNTIME=...\VC\Redist\MSVC\...\x64\Microsoft.VC145.CRT`.

### Why Inno Setup

| | Inno Setup 7 | NSIS 3 | WiX 7 |
|---|---|---|---|
| For one user, without administrator | One line | By hand | Possible, with more rules |
| Upgrade and uninstall | Built in | By hand | Built in |
| Hungarian | Included | Included | Included |
| Cost for commercial use | Free by its licence. The authors ask commercial users with more than 5000 USD of yearly revenue to buy a licence, but don't require it | Free | A maintenance fee for its releases from 10,000 USD of yearly revenue |

## Publisher and licences

The publisher is Csaba Sipos. The name is in `cmake/program_version.cmake`, and the installer takes it from the program. It is also in the headers
of `crx.cpp`, `nikon_compressed.cpp` and `camera_matrices.cpp`, because their licence, the CDDL, wants whoever changed them to be named. The source of these
three files is installed in `licences\libraw-source`.

`release/COPYRIGHT.txt` is installed with the programs. It reserves all rights in PixelLight itself, and says that the parts of others keep their licences.

## Open decisions

1. **Licence of PixelLight.** With "All rights reserved" nobody has written permission to use the program, not even testers. Decide this before the
   first public release, and then change `release/COPYRIGHT.txt`.
2. **Licence of the DNG SDK, before the first release.** Adobe's SDK has its own agreement beside the patent licence that is already included. Adobe's page can't be
   downloaded by a program. Open https://www.adobe.com/support/downloads/dng/dng_sdk_eula_mac.html, save the text as `release/dng-sdk-licence.txt`,
   and add it to the row of the SDK in `CREDITS.md`. It is then installed as `licences\dng-sdk-licence.txt`. Read these points in it: the notices of Adobe have to
   be kept, the names and logos of Adobe may not advertise the program, and whoever distributes the SDK in a commercial product has to
   protect Adobe from claims that come from it.
3. **Signing.** Whether to buy a certificate.
