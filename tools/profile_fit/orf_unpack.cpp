#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

#ifdef _WIN32
#define ORF_API extern "C" __declspec(dllexport)
#else
#define ORF_API extern "C"
#endif

namespace {

class BitReader {
public:
    BitReader(const uint8_t* data, size_t size) : p_(data), end_(data + size) {}

    uint32_t bits(int n) {
        if (n == 0) return 0;
        fill(n);
        count_ -= n;
        return static_cast<uint32_t>(acc_ >> count_) & ((1u << n) - 1u);
    }
    bool overrun() const { return overrun_ > 8; }

private:
    void fill(int n) {
        while (count_ < n) {
            uint8_t b = 0;
            if (p_ < end_) b = *p_++;
            else ++overrun_;
            acc_ = acc_ << 8 | b;
            count_ += 8;
        }
    }
    const uint8_t* p_;
    const uint8_t* end_;
    uint64_t acc_ = 0;
    int count_ = 0;
    int overrun_ = 0;
};

struct Context { int mag = 0, trend = 0, calm = 0; };

}

ORF_API int orf_unpack(const uint8_t* data, size_t size, int width, int height, uint16_t* out) {
    constexpr size_t kHeader = 7;
    if (!data || !out || width < 4 || height < 1 || size <= kHeader) return 1;
    BitReader in(data + kHeader, size - kHeader);

    for (int y = 0; y < height; ++y) {
        Context ctx[2];
        uint16_t* row = out + static_cast<size_t>(y) * width;
        const uint16_t* up = y >= 2 ? row - 2 * static_cast<ptrdiff_t>(width) : nullptr;
        for (int x = 0; x < width; ++x) {
            Context& c = ctx[x & 1];
            const int extra = c.calm < 3 ? 2 : 0;
            int n = 2 + extra;
            while (c.mag >> (n + extra)) ++n;
            if (n > 16) return 3;

            const bool negative = in.bits(1) != 0;
            const int low = static_cast<int>(in.bits(2));
            int high = 0;
            while (high < 12 && in.bits(1) == 0) ++high;
            if (high == 12) high = static_cast<int>(in.bits(16 - n) >> 1);
            c.mag = high << n | static_cast<int>(in.bits(n));
            const int diff = (negative ? ~c.mag : c.mag) + c.trend;
            c.trend = (diff * 3 + c.trend) >> 5;
            c.calm = c.mag > 16 ? 0 : c.calm + 1;

            int pred = 0;
            if (!up) {
                pred = x >= 2 ? row[x - 2] : 0;
            } else if (x < 2) {
                pred = up[x];
            } else {
                const int w = row[x - 2], north = up[x], nw = up[x - 2];
                const int dw = std::abs(w - nw), dn = std::abs(north - nw);
                if ((w < nw && nw < north) || (north < nw && nw < w))
                    pred = (dw > 32 || dn > 32) ? w + north - nw : (w + north) >> 1;
                else
                    pred = dw > dn ? w : north;
            }
            const int value = pred + (diff * 4 | low);
            if (value < 0 || value > 4095) return in.overrun() ? 2 : 3;
            row[x] = static_cast<uint16_t>(value);
        }
        if (in.overrun()) return 2;
    }
    return 0;
}
