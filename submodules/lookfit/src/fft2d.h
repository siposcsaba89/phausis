#pragma once

#include <complex>
#include <vector>
#include <model/image.h>
#include <unsupported/Eigen/FFT>

namespace lookfit
{
/// Fourier transform of pictures of one size, in place. Row by row, without padding.
class Fft2d
{
public:
    using Values = std::vector<std::complex<float>>;

    explicit Fft2d(model::Size size);

    void forward(Values & values) { transform(values, true); }
    void inverse(Values & values) { transform(values, false); }
private:
    void transform(Values & values, bool is_forward);

    model::Size m_size;
    Eigen::FFT<float> m_fft;
    Values m_line, m_result;
};
}
