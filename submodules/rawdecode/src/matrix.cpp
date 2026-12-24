#include "camera_matrices.h"
#include "formats.h"

namespace rawdecode
{

namespace
{
using Matrix = std::array<double, 9>;

/// D65 as in the standard.
const Matrix SRGB_TO_XYZ{{0.4124564, 0.3575761, 0.1804375,
                          0.2126729, 0.7151522, 0.0721750,
                          0.0193339, 0.1191920, 0.9503041}};

Matrix inverse(const Matrix & m)
{
    const auto minor = [&](int a, int b, int c, int d) { return m[a] * m[d] - m[b] * m[c]; };
    const double determinant = m[0] * minor(4, 5, 7, 8) - m[1] * minor(3, 5, 6, 8) + m[2] * minor(3, 4, 6, 7);
    Matrix result{{minor(4, 5, 7, 8), -minor(1, 2, 7, 8), minor(1, 2, 4, 5),
                   -minor(3, 5, 6, 8), minor(0, 2, 6, 8), -minor(0, 2, 3, 5),
                   minor(3, 4, 6, 7), -minor(0, 1, 6, 7), minor(0, 1, 3, 4)}};
    for (double & value : result)
        value /= determinant;
    return result;
}
}

void setListedMatrix(Info & info)
{
    const CameraMatrix * listed = findCameraMatrix(info.model);
    if (!listed)
        throw Error(Status::Unsupported, "the colours of the " + info.model + " are not known");
    info.xyz_to_camera.emplace();
    Matrix from_srgb;
    for (int row = 0; row < 3; ++row)
    {
        double sum = 0.0;
        for (int column = 0; column < 3; ++column)
        {
            double value = 0.0;
            for (int i = 0; i < 3; ++i)
                value += listed->xyz_to_camera[row * 3 + i] * SRGB_TO_XYZ[i * 3 + column];
            from_srgb[row * 3 + column] = value;
            sum += value;
            (*info.xyz_to_camera)[row * 3 + column] = listed->xyz_to_camera[row * 3 + column] / 10000.0f;
        }
        for (int column = 0; column < 3; ++column)
            from_srgb[row * 3 + column] /= sum;
    }
    const Matrix to_srgb = inverse(from_srgb);
    for (size_t i = 0; i < to_srgb.size(); ++i)
        info.maker_matrix[i] = float(to_srgb[i]);
    info.has_maker_matrix = true;
}

}
