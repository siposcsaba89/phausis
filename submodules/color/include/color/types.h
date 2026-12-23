#pragma once

#include <cstdint>
#include <vector>

namespace color
{
template <typename T>
struct Table
{
    std::vector<T> table_data;
    int32_t width = 0;
    int32_t height = 0;
    inline bool empty() const { return table_data.empty(); }
    inline const T * data() const { return table_data.data(); }
    inline T * data() { return table_data.data(); }
};

typedef Table<float> TableF;
typedef Table<int32_t> TableI32;
typedef Table<uint16_t> TableU16;
typedef Table<uint8_t> TableU8;


template<typename T>
struct Rect2
{
    T x = T(0);
    T y = T(0);
    T w = T(0);
    T h = T(0);

    T area() { return w * h; }

    Rect2(T xx = T(0), T yy = T(0), T ww = T(0), T hh = T(0)) :
        x(xx), y(yy), w(ww), h(hh) {}
};

typedef Rect2<float> Rect2f;
typedef Rect2<int32_t> Rect2i;

enum class SampleType : int32_t
{
    UInt8,
    UInt16
};
}
