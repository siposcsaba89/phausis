"""
Our own demosaic for X-Trans sensors, as the model of a kernel. How it works, how good it is and which methods it must
stay away from is in "X-Trans: prototype of the demosaic" in docs/implementation-notes.md.
"""
import numpy as np

SIDE = 6
BORDER = 12
RED, GREEN, BLUE = 0, 1, 2

DIRECTION_NOISE = 1e-3
LONGEST_PAIR = 3
CHANGE_REACH = 4
CHANGE_WIDTH = 2
CHANGE_SIGMAS = (2.0, 1.0)
OWN_COLOUR_SHARE = 1 / 3
COLOUR_RADIUS = 2
COLOUR_SIGMA = 1.6
COLOUR_STRETCH = 2.0
SIMILAR_GREEN = 4.0
SMALLEST_NOISE = 1e-4
USUAL_NOISE = (8e-5, 1.2e-7)
SECOND_GREEN_SHARE = 0.6


def colours_of(layout, shape):
    rows, columns = np.indices(shape)
    return layout[rows % SIDE, columns % SIDE]


def padded_places(size):
    """Outside of the picture the nearest place with the same colour, so that the pattern goes on."""
    places = np.arange(-BORDER, size + BORDER)
    places = np.where(places < 0, places % SIDE, places)
    beyond = places - size
    return np.where(beyond >= 0, places - (beyond // SIDE + 1) * SIDE, places)


def moved(image, across, down):
    """The value that is `across` to the right and `down` below of each place."""
    return np.roll(image, (-down, -across), (0, 1))


def along(image, step, horizontal):
    return moved(image, step, 0) if horizontal else moved(image, 0, step)


def green_on_line(mosaic, colours, horizontal):
    """Between two greens on each side, or with one green beside the place, one behind it, and the change of the own colour."""
    at = lambda step: along(mosaic, step, horizontal)
    is_green = lambda step: along(colours, step, horizontal) == GREEN

    def with_green_at(side):
        return (3 * at(side) + at(-2 * side) + OWN_COLOUR_SHARE * (4 * mosaic - 3 * at(2 * side) - at(-4 * side))) / 4

    between = 0.75 * (at(-1) + at(1)) - 0.25 * (at(-2) + at(2))
    return np.where(is_green(-1) & is_green(1), between, np.where(is_green(-1), with_green_at(-1), with_green_at(1)))


def change_on_line(mosaic, colours, horizontal):
    """Mean change from one pixel to the next around each place, from pairs of the same colour on lines in this direction."""
    change, count = np.zeros_like(mosaic), np.zeros_like(mosaic)
    for step in range(1, LONGEST_PAIR + 1):
        is_pair = along(colours, step, horizontal) == colours
        difference = np.abs(along(mosaic, step, horizontal) - mosaic) / step * is_pair
        for across in range(-CHANGE_WIDTH, CHANGE_WIDTH + 1):
            for start in range(-CHANGE_REACH, CHANGE_REACH + 1 - step):
                distances = ((start + step / 2) / CHANGE_SIGMAS[0], across / CHANGE_SIGMAS[1])
                weight = np.exp(-(distances[0] ** 2 + distances[1] ** 2) / 2) / step
                offset = (start, across) if horizontal else (across, start)
                change += weight * moved(difference, *offset)
                count += weight * moved(is_pair, *offset)
    return change / count


def spread_colour(difference, is_known, green, horizontal_share, noise):
    """Mean of the known colour differences around, more of those along the edge and with the same green."""
    total, weights = np.zeros_like(green), np.zeros_like(green)
    noise = SMALLEST_NOISE + SIMILAR_GREEN * np.sqrt(noise[0] * np.maximum(green, 0) + noise[1])
    for y in range(-COLOUR_RADIUS, COLOUR_RADIUS + 1):
        for x in range(-COLOUR_RADIUS, COLOUR_RADIUS + 1):
            horizontal = x * x / COLOUR_STRETCH + y * y * COLOUR_STRETCH
            vertical = x * x * COLOUR_STRETCH + y * y / COLOUR_STRETCH
            distance = horizontal_share * horizontal + (1 - horizontal_share) * vertical
            weight = moved(is_known, x, y) * np.exp(-distance / (2 * COLOUR_SIGMA ** 2)) / (
                noise + np.abs(moved(green, x, y) - green))
            total += weight * moved(difference, x, y)
            weights += weight
    return total / weights


def demosaic(mosaic, layout, noise=USUAL_NOISE):
    """White-balanced samples, black is 0 and white 1. Noise is the slope and offset of the variance of green. Gives height x width x 3."""
    rows, columns = (padded_places(size) for size in mosaic.shape)
    mosaic = mosaic[np.ix_(rows, columns)].astype(np.float32)
    colours = colours_of(layout, mosaic.shape)
    changes = [change_on_line(mosaic, colours, horizontal) ** 2 + DIRECTION_NOISE ** 2 for horizontal in (True, False)]
    share = changes[1] / (changes[0] + changes[1])
    green = share * green_on_line(mosaic, colours, True) + (1 - share) * green_on_line(mosaic, colours, False)
    green = np.where(colours == GREEN, mosaic, green)

    def differences(green):
        return [spread_colour(np.where(colours == colour, mosaic - green, 0), colours == colour, green, share, noise)
                for colour in (RED, BLUE)]

    red, blue = differences(green)
    second_green = mosaic - np.where(colours == RED, red, blue)
    mixed = green + SECOND_GREEN_SHARE * (second_green - green)
    green = np.where(colours == GREEN, mosaic, mixed)
    red, blue = differences(green)
    result = np.stack([np.where(colours == RED, mosaic, green + red), green,
                       np.where(colours == BLUE, mosaic, green + blue)], -1)
    return result[BORDER:-BORDER, BORDER:-BORDER]
