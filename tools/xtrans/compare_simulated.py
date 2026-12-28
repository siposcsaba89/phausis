"""
Compare our prototype with LibRaw's 3-pass X-Trans demosaic on photos whose true colours are known.

usage: python compare_simulated.py CARRIER.RAF BAYER_PHOTO [BAYER_PHOTO ...] [--noise SLOPE,OFFSET] [--darker STOPS]

A Bayer photo at half its size has all three colours in each pixel. The part with the most detail is sampled with the
pattern of CARRIER.RAF, an uncompressed X-Trans file, which is also how LibRaw gets the samples. Needs rawpy and scipy.

The columns are PSNR in dB of all colours, of green and of the brightness, and the false colour (mean and the worst
hundredth, in thousandths), all from the square roots of the values. Noise has the variance SLOPE * value + OFFSET.
"""
import argparse
import os

import numpy as np
import rawpy
from scipy import ndimage

import prototype

SIDE = 768
STEP = 16
EDGE = 16
HIGHEST = 16383
CLIPPED = 0.97
MOST_GAIN = 4.0


def detailed_part(path):
    with rawpy.imread(path) as file:
        photo = file.postprocess(output_color=rawpy.ColorSpace.raw, gamma=(1, 1), no_auto_bright=True, use_camera_wb=True,
                                 output_bps=16, user_flip=0).astype(np.float32) / 65535
    height, width = photo.shape[0] // 2, photo.shape[1] // 2
    half = photo[:2 * height, :2 * width].reshape(height, 2, width, 2, 3).mean((1, 3))
    green = np.sqrt(half[..., 1])
    detail = np.minimum(np.abs(green - ndimage.uniform_filter(green, 5)), 0.1) - 0.3 * (half.max(-1) > CLIPPED)
    middle = SIDE // 2
    scores = ndimage.uniform_filter(detail, SIDE)[middle:-middle:STEP, middle:-middle:STEP]
    y, x = (STEP * index for index in np.unravel_index(scores.argmax(), scores.shape))
    part = half[y:y + SIDE, x:x + SIDE]
    return np.clip(part * min(1 / np.percentile(part, 99.7), MOST_GAIN), 0, 1)


def with_noise(samples, noise, random):
    slope, offset = noise
    return samples + random.normal(size=samples.shape) * np.sqrt(slope * samples + offset)


def demosaic_both(carrier, truths, noise):
    """Pairs of pictures, ours and that of LibRaw."""
    random = np.random.default_rng(1)
    with rawpy.imread(carrier) as file:
        sensor = file.raw_image_visible
        colours = np.where(file.raw_colors_visible == 3, prototype.GREEN, file.raw_colors_visible)
        black = int(file.black_level_per_channel[0])
        across = sensor.shape[1] // SIDE
        if len(truths) > across * (sensor.shape[0] // SIDE):
            raise SystemExit("Too many photos for the size of the carrier")
        places = [(index // across * SIDE, index % across * SIDE) for index in range(len(truths))]
        ours = []
        for truth, (y, x) in zip(truths, places):
            area = np.s_[y:y + SIDE, x:x + SIDE]
            samples = np.take_along_axis(truth, colours[area][..., None].astype(int), 2)[..., 0]
            samples = with_noise(samples, noise, random)
            stored = np.clip(np.round(samples * (HIGHEST - black) + black), 0, HIGHEST)
            sensor[area] = stored
            ours.append(prototype.demosaic((stored - black) / (HIGHEST - black), colours[area][:6, :6], noise))
        picture = file.postprocess(output_color=rawpy.ColorSpace.raw, gamma=(1, 1), no_auto_bright=True, output_bps=16,
                                   user_wb=[1, 1, 1, 1], user_flip=0, user_black=black, user_sat=HIGHEST, adjust_maximum_thr=0,
                                   demosaic_algorithm=rawpy.DemosaicAlgorithm.AHD)
    picture = picture.astype(np.float32) / 65535 * HIGHEST / (HIGHEST - black)
    return [(own, picture[y:y + SIDE, x:x + SIDE]) for own, (y, x) in zip(ours, places)]


def scores(result, truth):
    inner = np.s_[EDGE:-EDGE, EDGE:-EDGE]
    error = (np.sqrt(np.clip(result, 0, 1)) - np.sqrt(truth))[inner]
    psnr = lambda values: -10 * np.log10((values ** 2).mean())
    false_colour = np.stack([ndimage.uniform_filter(error[..., side] - error[..., 1], 3) for side in (0, 2)], -1)
    return (psnr(error), psnr(error[..., 1]), psnr(error.mean(-1)), 1000 * np.sqrt((false_colour ** 2).mean()),
            1000 * np.percentile(np.hypot(false_colour[..., 0], false_colour[..., 1]), 99))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("carrier")
    parser.add_argument("photos", nargs="+")
    parser.add_argument("--noise", default="0,0")
    parser.add_argument("--darker", type=float, default=0.0)
    args = parser.parse_args()

    truths = [detailed_part(path) * 2 ** -args.darker for path in args.photos]
    pairs = demosaic_both(args.carrier, truths, [float(value) for value in args.noise.split(",")])
    results = np.array([[scores(result, truth) for result in pair] for pair, truth in zip(pairs, truths)])
    titles = "   all  green light false worst"
    print(f"{'':28}{'our prototype':^31}   {'LibRaw, 3 passes':^31}\n{'':28}{titles}   {titles}")
    for name, values in [*zip(map(os.path.basename, args.photos), results), ("mean", results.mean(0))]:
        print(f"{name:28}" + "   ".join("".join(f"{value:6.2f}" for value in values[side]) for side in (0, 1)))


if __name__ == "__main__":
    main()
