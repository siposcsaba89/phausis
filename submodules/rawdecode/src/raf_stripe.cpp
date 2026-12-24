#include "raf_stripe.h"
#include "raf_coder.h"

#include <memory>

namespace rawdecode::raf
{

namespace
{
const int MOST_PLACES = 512;
const int LINES_ABOVE = 2;
const int HEAD_START = 4; /// of the even places before the odd ones
const int COUNTER_SETS = 3;
const int SMOOTH_GROUPS = 3;

const std::array<std::array<Line, 2>, 6> PASSES{{{R1, G1}, {G2, B1}, {R2, G3}, {G4, B2}, {R3, G5}, {G6, B3}}};

/// The lines of one colour with the last two of the band before, and one more place at both ends.
template <int COUNT>
class ColourLines
{
public:
    uint16_t * line(int number) { return &m_lines[size_t(number + LINES_ABOVE)][1]; }
    void nextBand() { std::copy_n(m_lines.end() - LINES_ABOVE, LINES_ABOVE, m_lines.begin()); }

private:
    std::array<std::array<uint16_t, MOST_PLACES + 2>, COUNT + LINES_ABOVE> m_lines{};
};

struct Places
{
    uint16_t * now;
    const uint16_t * above;
    const uint16_t * two_above;
    int without_code;
};

struct Counters
{
    std::array<Counter, 41> main;
    std::array<std::array<Counter, 5>, SMOOTH_GROUPS> smooth;
};

template <bool IS_LOSSY>
class StripeDecoder
{
public:
    StripeDecoder(const Stripe & stripe, const Layout & layout) :
        m_stripe(stripe), m_layout(layout), m_numbers(stripe.data), m_step(stripe.bits, 0),
        m_smooth_steps{Step(stripe.bits, 0), Step(stripe.bits, 1), Step(stripe.bits, 2)}
    {
        for (Counters & counters : m_counters)
            for (size_t i = 0; i < SMOOTH_GROUPS; ++i)
                counters.smooth[i].fill(Counter(m_smooth_steps[i]));
        setStep(0);
    }

    void decode(uint16_t * out, size_t row_length)
    {
        std::array<const uint16_t *, LINES> lines;
        for (int i = 0; i < LINES; ++i)
            lines[size_t(i)] = line(i, 0);
        for (int band = 0; band < m_stripe.bands; ++band, out += row_length * BAND_HEIGHT)
        {
            if constexpr (IS_LOSSY)
                if (const int half = m_stripe.steps[size_t(band)]; half != m_step.half())
                    setStep(half);
            for (size_t pass = 0; pass < PASSES.size(); ++pass)
                decodePass(PASSES[pass], &m_counters[pass % COUNTER_SETS * 2]);
            m_numbers.checkEnd();
            storeBand(m_layout, lines, m_stripe.columns, out, row_length);
            m_red.nextBand();
            m_green.nextBand();
            m_blue.nextBand();
        }
    }

private:
    void setStep(int half)
    {
        m_step = Step(m_stripe.bits, half);
        m_smooth_groups = std::min(half, SMOOTH_GROUPS);
        for (Counters & counters : m_counters)
            counters.main.fill(Counter(m_step));
    }

    uint16_t * line(int number, int above)
    {
        return number < G1 ? m_red.line(number - R1 - above) : number < B1 ? m_green.line(number - G1 - above) :
            m_blue.line(number - B1 - above);
    }

    Places startLine(int number)
    {
        const Places places{line(number, 0), line(number, 1), line(number, 2), m_layout.without_code[size_t(number)]};
        const int length = m_layout.line_length;
        places.now[-1] = places.above[0];
        places.now[length] = places.above[length - 1];
        return places;
    }

    void decodePass(const std::array<Line, 2> & numbers, Counters * counters)
    {
        const std::array<Places, 2> lines{startLine(numbers[0]), startLine(numbers[1])};
        const int pairs = m_layout.line_length / 2;
        for (int i = 0; i < pairs + HEAD_START; ++i)
        {
            if (i < pairs)
                for (const Places & places : lines)
                    decodeEven(places, i, counters[0]);
            if (i >= HEAD_START)
                for (const Places & places : lines)
                    decodeOdd(places, i - HEAD_START, counters[1]);
        }
    }

    void decodeEven(const Places & places, int pair, Counters & counters)
    {
        const int at = pair * 2;
        const int north = places.above[at], west = places.above[at - 1], east = places.above[at + 1], far = places.two_above[at];
        const int to_west = std::abs(west - north), to_far = std::abs(far - north), to_east = std::abs(east - north);
        const int left_out = to_west > std::max(to_far, to_east) ? west : to_east > std::max(to_west, to_far) ? east : far;
        const int prediction = (west + east + far - left_out + 2 * north) / 4;
        const bool has_code = !(places.without_code >> (pair & 1) & 1);
        places.now[at] = has_code ? readSample(prediction, north - far, west - north, counters) : uint16_t(prediction);
    }

    void decodeOdd(const Places & places, int pair, Counters & counters)
    {
        const int at = pair * 2 + 1;
        const int west = places.now[at - 1], east = places.now[at + 1];
        const int north = places.above[at], north_west = places.above[at - 1], north_east = places.above[at + 1];
        const bool is_peak = (north > north_west && north > north_east) || (north < north_west && north < north_east);
        const int prediction = is_peak ? (west + east + 2 * north) / 4 : (west + east) / 2;
        places.now[at] = readSample(prediction, north - north_west, north_west - west, counters);
    }

    uint16_t readSample(int prediction, int first, int second, Counters & counters)
    {
        if constexpr (IS_LOSSY)
            if (const int group = std::max(std::abs(first) + std::abs(second) - 5, 0); group < m_smooth_groups)
                return readSample(prediction, first, second, m_smooth_steps[size_t(group)], 3, counters.smooth[size_t(group)].data());
        return readSample(prediction, first, second, m_step, 9, counters.main.data());
    }

    uint16_t readSample(int prediction, int first, int second, const Step & step, int levels, Counter * counters)
    {
        const int context = levels * step.level(first) + step.level(second);
        const int number = m_numbers.read(step, counters[std::abs(context)]);
        return step.sample(prediction, context < 0 ? -number : number);
    }

    const Stripe & m_stripe;
    const Layout & m_layout;
    NumberReader m_numbers;
    Step m_step;
    std::array<Step, SMOOTH_GROUPS> m_smooth_steps;
    int m_smooth_groups = 0;
    std::array<Counters, COUNTER_SETS * 2> m_counters; /// for even and odd places of each set
    ColourLines<3> m_red, m_blue;
    ColourLines<6> m_green;
};
}

void decodeStripe(const Stripe & stripe, const Layout & layout, uint16_t * out, size_t row_length)
{
    if (stripe.steps.empty())
        std::make_unique<StripeDecoder<false>>(stripe, layout)->decode(out, row_length);
    else
        std::make_unique<StripeDecoder<true>>(stripe, layout)->decode(out, row_length);
}

}
