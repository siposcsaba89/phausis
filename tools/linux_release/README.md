Builds the installer for Linux in Ubuntu 24.04, so it runs there and on newer distributions. Run it in the folder of PixelLight, with the
submodules checked out. The sources are only read. The result is
`~/pixellight-release/package/PixelLight-VERSION-linux-x64.sh`. The work folder is mounted under `/root`,
because an AppArmor profile of curl on the computer can also hold inside the container and only allows writing there.

```sh
podman build -t pixellight-release tools/linux_release
mkdir -p ~/pixellight-release
podman run --rm -v "$PWD:/src:ro" -v ~/pixellight-release:/root/work pixellight-release
```
