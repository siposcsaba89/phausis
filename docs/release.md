# Releases

A release is made on your own computer by a GitHub Actions runner. The workflow is in `.github/workflows/release.yml`.

## Making a release

1. Push the branch, and the branches of the submodules `napalm` and `CVLight` too. The runner downloads all three.
2. Start the runner if it isn't running (see below).
3. Tag the commit and push the tag:

       git tag v1.0.0-beta.1
       git push origin v1.0.0-beta.1

4. The workflow builds, runs the tests that need no graphics card, makes the installer and publishes a GitHub release with it and its
   SHA-256 file. A version with a `-` in it, such as `1.0.0-beta.1`, becomes a prerelease.
5. Download the installer from the release and try it once before you tell anybody.

If the workflow fails, repair the cause, delete the tag (`git push --delete origin v1.0.0-beta.1` and `git tag -d v1.0.0-beta.1`)
and tag again. Don't move a tag whose release somebody may already have.

**To try it without a release**, start the workflow by hand: Actions, Release, Run workflow. The installer is then only a file attached
to the run, for 30 days. GitHub shows this button only when the workflow is also on the default branch, so not before `master` has it.
If you choose a tag there instead of a branch, a release is made.

## Version numbers

GitVersion works them out from git. Its settings are in `GitVersion.yml`.

| Commit | Version |
|---|---|
| Before the first tag | `1.0.0-beta.N`, N is the number of commits |
| Tagged `v1.0.0-beta.1` | `1.0.0-beta.1` |
| 3 commits later, on any branch | `1.0.0-beta.4` |
| Tagged `v1.0.0` | `1.0.0` |
| 1 commit later | `1.1.0-beta.1` |

For another number, such as 2.0.0, change `next-version`. To see the version of a commit, run in PowerShell:

    dotnet tool restore
    dotnet dotnet-gitversion /showvariable SemVer

A normal build doesn't ask GitVersion. It is called `0.0.0-dev`, unless CMake gets `-DPIXELLIGHT_VERSION=1.0.0-beta.4`.

GitVersion stays at 6.8.2, because version 7 needs .NET 10.

## The runner

It has to be a Windows computer with these. The paths are at the top of the workflow.

| What | Now |
|---|---|
| Visual Studio with the C++ tools and a Windows SDK | `E:\tools\VisualStudio\VisualStudio2026` |
| LLVM with clang-cl and lld-link | `E:\tools\llvm` |
| Ninja | `E:\tools\bin` |
| vcpkg with the packages of `vcpkg.json` already installed for `x64-windows` | `E:\vcpkg` |
| Inno Setup 7.1.1 | `E:\tools\innosetup-7.1.1` |
| GitHub CLI. It needs no login | `E:\tools\gh` |
| CMake, Git, PowerShell 7 and the .NET SDK 8, all in `PATH` | |
| About @SPACE@ free space in the folder of the runner | |

### Installing it

1. On GitHub open the repository, then Settings, Actions, Runners, New self-hosted runner, Windows, x64.
2. Follow the commands shown there, in a folder with a short path such as `D:\actions-runner`. The token in them is valid for one hour.
3. `config.cmd` asks some questions. The defaults are right: the workflow asks for the labels `self-hosted`, `Windows` and `X64`, which every
   runner on Windows gets.
4. It also asks whether to run as a service. For a private computer answer **no**.

**Started by hand (recommended).** Run `run.cmd` when you make a release and close it afterwards. Nothing can run on your computer at other
times. While it runs, the workflow has the same rights as you, so it can read your files.

**As a service.** It always waits for work and needs administrator rights to install. By default it uses the account `NETWORK SERVICE`,
which sees fewer of your files, but it also doesn't have your git login or the `PATH` of your user.

The safest is a separate Windows account without administrator rights that starts the runner by hand.

### Keeping it safe

- Whoever can push a tag or a workflow file to the repository can run programs on this computer. Give write access only to people you trust.
- Never add `pull_request` to a workflow that uses this runner.
- If the repository becomes public, remove the runner first.
- The actions of others are fixed to one commit. When you update one, copy the commit of the new version from its own repository.

## The secret

`CVLight` is on Azure DevOps, so the runner needs access to it. In GitHub open Settings, Secrets and variables, Actions, and make the secret
`CVLIGHT_TOKEN` with a personal access token of Azure DevOps. It needs only the scope Code (Read), for the one organization.

- If you already have such a secret under another name, change the name in the step "Get the submodules". It is only there.
- Tokens for all organizations ("global") are being switched off by Azure DevOps, at the latest on 27 January 2027. If yours is one of those, make a new one.
- Without the secret the runner uses the git login of the Windows account it runs with. It must have opened CVLight once before.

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

## Open decisions

1. **Publisher name.** It appears in the installer, in the list of installed programs and in the properties of the programs. Set `PUBLISHER` at the top of the workflow.
   It is left out while empty.
2. **Name in the files from LibRaw.** `crx.cpp`, `nikon_compressed.cpp` and `camera_matrices.cpp` in `submodules/rawdecode/src` say "Changed for
   PixelLight in 2026". Their licence, the CDDL, wants the one who made the changes to be named (section 3.3). The source of the three files is
   installed in `licences\libraw-source`.
3. **Licence of PixelLight.** There is none yet, and the installer shows none. Without one, nobody has a clear right to use or copy the program.
4. **Signing.** Whether to buy a certificate.
