#include "color/lens.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace color
{
double RadialScale::at(double distance) const
{
    double result = 0.0;
    for (size_t i = coefficients.size(); i-- > 0;)
        result = result * distance + coefficients[i];
    return result;
}

RadialScale fitRadialScale(std::span<const double> scales)
{
    RadialScale result;
    const Eigen::Index terms = Eigen::Index(result.coefficients.size());
    Eigen::MatrixXd powers(scales.size(), terms);
    for (Eigen::Index row = 0; row < powers.rows(); ++row)
    {
        const double distance = double(row) / double(powers.rows() - 1);
        double power = 1.0;
        for (Eigen::Index term = 0; term < terms; ++term, power *= distance)
            powers(row, term) = power;
    }
    const Eigen::Map<const Eigen::VectorXd> wanted(scales.data(), Eigen::Index(scales.size()));
    Eigen::Map<Eigen::VectorXd>(result.coefficients.data(), terms) = powers.colPivHouseholderQr().solve(wanted);
    return result;
}

Eigen::Vector2d Distortion::toSensor(const Eigen::Vector2d & straight, const Eigen::Vector2d & sensor_size) const
{
    const Eigen::Vector2d middle = centre.cwiseProduct(sensor_size);
    const Eigen::Vector2d from_middle = straight - middle;
    return middle + from_middle * scale.at(from_middle.norm() / unit);
}

Eigen::Vector2d Distortion::toStraight(const Eigen::Vector2d & sensor, const Eigen::Vector2d & sensor_size) const
{
    const Eigen::Vector2d middle = centre.cwiseProduct(sensor_size);
    const Eigen::Vector2d wanted = sensor - middle;
    Eigen::Vector2d from_middle = wanted;
    for (int round = 0; round < 30; ++round)
        from_middle = wanted / scale.at(from_middle.norm() / unit);
    return middle + from_middle;
}

bool Vignetting::isUsable(const Eigen::Vector2i & sensor_size) const
{
    const int STEPS = 64;
    const double LEAST_LIGHT = 0.05, MOST_LIGHT = 1.5;
    const double farthest = centre.cwiseMax(Eigen::Vector2d::Ones() - centre).cwiseProduct(sensor_size.cast<double>()).norm() / unit;
    for (int step = 0; step <= STEPS; ++step)
        if (const double left = light.at(farthest * step / STEPS); !(left > LEAST_LIGHT && left < MOST_LIGHT))
            return false;
    return true;
}

std::optional<Distortion> fillFrame(const Distortion & distortion, const Eigen::Vector2i & sensor_size)
{
    const double LARGEST_CHANGE = 1.5;
    const int STEPS = 256;
    const Eigen::Vector2d sensor = sensor_size.cast<double>();
    const Eigen::Vector2d middle = distortion.centre.cwiseProduct(sensor);
    const double farthest = middle.cwiseMax(sensor - middle).norm() / distortion.unit;

    std::vector<double> reached; // the distance on the sensor for each step of the straight picture
    const double step = LARGEST_CHANGE * farthest / STEPS;
    for (int i = 0; i <= STEPS; ++i)
    {
        const double place = i * step * distortion.scale.at(i * step);
        if (!std::isfinite(place) || (i > 0 && place <= reached.back()))
        {
            if (i == 0 || reached.back() < farthest)
                return std::nullopt;
            break;
        }
        reached.push_back(place);
    }
    if (reached.back() < farthest)
        return std::nullopt;

    // for each place on the border: how much smaller the straight picture must be shown to stay inside
    double zoom = LARGEST_CHANGE;
    for (int i = 0; i <= STEPS; ++i)
    {
        const double share = double(i) / STEPS;
        for (const Eigen::Vector2d & place : {Eigen::Vector2d(share, 0.0), Eigen::Vector2d(share, 1.0), Eigen::Vector2d(0.0, share),
                Eigen::Vector2d(1.0, share)})
        {
            const double distance = (place.cwiseProduct(sensor) - middle).norm() / distortion.unit;
            const size_t next = size_t(std::ranges::lower_bound(reached, distance) - reached.begin());
            const double straight = next == 0 ? 0.0 :
                step * (double(next) - (reached[next] - distance) / (reached[next] - reached[next - 1]));
            zoom = std::min(zoom, straight / distance);
        }
    }
    if (zoom < 1.0 / LARGEST_CHANGE || zoom >= LARGEST_CHANGE)
        return std::nullopt;

    Distortion result = distortion;
    double power = zoom;
    for (double & coefficient : result.scale.coefficients)
    {
        coefficient *= power;
        power *= zoom;
    }
    return result;
}
}
