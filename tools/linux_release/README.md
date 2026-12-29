Builds the installer for Linux in Ubuntu 24.04, so it runs there and on newer distributions. Run it in the folder of Phausis, with the
submodules checked out. The sources are only read. The result is
`~/phausis-release/package/Phausis-VERSION-linux-x64.sh`. The work folder is mounted under `/root`,
because an AppArmor profile of curl on the computer can also hold inside the container and only allows writing there.

```sh
podman build -t phausis-release tools/linux_release
mkdir -p ~/phausis-release
podman run --rm -v "$PWD:/src:ro" -v ~/phausis-release:/root/work phausis-release
```
