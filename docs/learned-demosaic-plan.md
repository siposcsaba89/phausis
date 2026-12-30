# Learned demosaic and noise reduction

State: 2026-12-30. An experiment outside the program. Nothing of it is built into Phausis, and nothing is decided. The training code, the networks and the
comparison pictures are not in this repository.

## Aim

One small network for all Bayer cameras that does the demosaic and the noise reduction together, once per photo, as an option. The present method stays for every
computer. A version for Vulkan comes first, the AI hardware of the vendors later.

## The network

- A small U-Net that corrects the present demosaic, calculated in units of the measured noise. 10,952 operations per raw pixel, 312,028 weights, 0.6 MB as
  16-bit float.
- Trained on low ISO photos of 151 cameras with calculated noise (own photos and CC0 files of raw.pixls.us). RawNIND (CC BY-SA 4.0) is used only for tests.
- It needs the noise measured in the photo. With the old table by pixel size it makes strong colour casts.

## Result

63 real pairs of 6 cameras, ISO 800 to 25600, PSNR of the displayed picture. Compared with the present noise reduction with measured noise and without returned grain:

| | Displayed | Shadows raised 3 stops |
|---|---|---|
| Network alone | +0.37 dB | +0.80 dB |
| Mix of 65 % network and 35 % present method | +0.59 dB | +0.90 dB |

- The mix is better in all 63 photos, the network alone in 51.
- Compared with table noise and returned grain the mix gains 1.71 dB. About 1.1 dB of that needs no network. The measured noise and the demosaic after a
  curve are built in, see K6 in [colour-correctness-plan.md](colour-correctness-plan.md). The curve came after this comparison and takes about 0.05 dB of the lead.
- At ISO 1600 to 6400 in normal light the difference is hard to see.
- Time for 24 MP on a GTX 1080 in PyTorch: 0.42 s, in tiles 0.59 s. The mix also needs the complete present method.
- 16-bit float loses nothing, 16-bit integers nearly nothing, 8-bit values 0.2 to 2.8 dB. Integers were only simulated.

## Faults that are open

- Small dots along strong colour fringes: noise that the network leaves. Weaker in the mix.
- A faint green spot on a nearly clipped wall. The cause is not proved.
- Very dark grey gets slightly too bright and a little magenta.
- A very weak pattern of 8 x 8 pixels, not seen in the pictures.

## Tried without a gain

Training without clean pictures (worse), more training on one camera only (slightly worse), real dark frames in the training noise, more texture in the training, more
steps of the same kind.

## Not tested

X-Trans, real pairs below ISO 800, real pairs of the 77D, phones and tablets, any AI hardware.

## Next steps

1. The owner compares the pictures blind. If the mix does not win clearly, the work stops here.
2. If it wins: photo pairs on a tripod with the 77D, repair the dots and the green spot, then a first version with Vulkan kernels.
3. Only then: whether a larger network is worth it, and the AI hardware.

Open besides the network: how much of the removed grain Phausis gives back.
