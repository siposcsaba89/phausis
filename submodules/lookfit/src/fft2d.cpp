#include "fft2d.h"

#include <algorithm>

namespace lookfit
{
Fft2d::Fft2d(model::Size size) :
    m_size(size), m_line(size_t(std::max(size.width, size.height))), m_result(m_line.size())
{
}

void Fft2d::transform(Values & values, bool is_forward)
{
    const auto run = [&](int count) {
        if (is_forward)
            m_fft.fwd(m_result.data(), m_line.data(), count);
        else
            m_fft.inv(m_result.data(), m_line.data(), count);
    };
    for (int y = 0; y < m_size.height; ++y)
    {
        const auto row = values.begin() + size_t(y) * m_size.width;
        std::copy_n(row, m_size.width, m_line.begin());
        run(m_size.width);
        std::copy_n(m_result.begin(), m_size.width, row);
    }
    for (int x = 0; x < m_size.width; ++x)
    {
        for (int y = 0; y < m_size.height; ++y)
            m_line[y] = values[size_t(y) * m_size.width + x];
        run(m_size.height);
        for (int y = 0; y < m_size.height; ++y)
            values[size_t(y) * m_size.width + x] = m_result[y];
    }
}
}
