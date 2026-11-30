#include "formant/area.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <stdexcept>

namespace formant {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kSpeedOfSoundCmPerS = 35000.0;
constexpr double kScanStepHz = 2.0;

// Input impedance at the glottal end, in units of 1/area, for one frequency.
// Propagates from the lips (zero impedance) back through each section as a
// lossless transmission line of characteristic impedance 1/area.
std::complex<double> glottalImpedance(const std::vector<double> &areas, double lengthCm,
                                      double frequencyHz) {
    const double k = 2.0 * kPi * frequencyHz / kSpeedOfSoundCmPerS;
    const std::complex<double> j(0.0, 1.0);
    std::complex<double> z = 0.0; // lips: open end, pressure release
    for (std::size_t i = areas.size(); i-- > 0;) {
        const std::complex<double> zk(1.0 / areas[i], 0.0);
        const std::complex<double> t = std::tan(k * lengthCm) * j;
        z = zk * (z + zk * t) / (zk + z * t);
    }
    return z;
}

} // namespace

std::vector<double> tubeResonances(const std::vector<double> &areasCm2,
                                   double sectionLengthCm, double maxHz,
                                   std::size_t count) {
    if (areasCm2.empty()) {
        throw std::invalid_argument("tubeResonances: no sections");
    }
    for (double a : areasCm2) {
        if (!(a > 0.0)) {
            throw std::invalid_argument("tubeResonances: areas must be positive");
        }
    }
    if (!(sectionLengthCm > 0.0) || !(maxHz > kScanStepHz)) {
        throw std::invalid_argument("tubeResonances: bad length or frequency range");
    }

    // Resonances are peaks of |Z| at the glottis. Scan on a log scale, then
    // refine each peak with a parabolic fit through three samples.
    std::vector<double> frequencies;
    std::vector<double> logMagnitude;
    for (double f = kScanStepHz; f <= maxHz; f += kScanStepHz) {
        frequencies.push_back(f);
        logMagnitude.push_back(std::log(std::abs(glottalImpedance(areasCm2, sectionLengthCm, f))));
    }

    std::vector<double> resonances;
    for (std::size_t i = 1; i + 1 < logMagnitude.size() && resonances.size() < count; ++i) {
        const double a = logMagnitude[i - 1];
        const double b = logMagnitude[i];
        const double c = logMagnitude[i + 1];
        if (!(b > a && b >= c)) {
            continue;
        }
        const double denom = a - 2.0 * b + c;
        const double offset = denom < 0.0 ? 0.5 * (a - c) / denom : 0.0;
        resonances.push_back(frequencies[i] + offset * kScanStepHz);
    }
    return resonances;
}

namespace {

// Cox-de Boor basis function of degree p over the knot vector.
double basis(std::size_t i, std::size_t p, double t, const std::vector<double> &knots) {
    if (p == 0) {
        return (knots[i] <= t && t < knots[i + 1]) ? 1.0 : 0.0;
    }
    double value = 0.0;
    const double d1 = knots[i + p] - knots[i];
    if (d1 > 0.0) {
        value += (t - knots[i]) / d1 * basis(i, p - 1, t, knots);
    }
    const double d2 = knots[i + p + 1] - knots[i + 1];
    if (d2 > 0.0) {
        value += (knots[i + p + 1] - t) / d2 * basis(i + 1, p - 1, t, knots);
    }
    return value;
}

double distanceToPolyline(const Point2 &p, const std::vector<Point2> &line) {
    double best = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const double ax = line[i].x, ay = line[i].y;
        const double abx = line[i + 1].x - ax, aby = line[i + 1].y - ay;
        const double len2 = abx * abx + aby * aby;
        double t = len2 > 0.0 ? ((p.x - ax) * abx + (p.y - ay) * aby) / len2 : 0.0;
        t = std::max(0.0, std::min(1.0, t));
        const double dx = p.x - (ax + t * abx);
        const double dy = p.y - (ay + t * aby);
        best = std::min(best, std::sqrt(dx * dx + dy * dy));
    }
    return best;
}

} // namespace

std::vector<Point2> bsplineCurve(const std::vector<Point2> &control, std::size_t samples) {
    if (control.size() < 2) {
        throw std::invalid_argument("bsplineCurve: need at least two control points");
    }
    if (samples < 2) {
        throw std::invalid_argument("bsplineCurve: need at least two samples");
    }
    const std::size_t k = control.size();
    const std::size_t p = std::min<std::size_t>(3, k - 1);

    // Clamped uniform knots: p+1 zeros, interior values, p+1 ones.
    std::vector<double> knots;
    for (std::size_t i = 0; i <= p; ++i) {
        knots.push_back(0.0);
    }
    for (std::size_t i = 1; i + p < k; ++i) {
        knots.push_back(static_cast<double>(i) / static_cast<double>(k - p));
    }
    for (std::size_t i = 0; i <= p; ++i) {
        knots.push_back(1.0);
    }

    std::vector<Point2> curve;
    curve.reserve(samples);
    for (std::size_t s = 0; s < samples; ++s) {
        // Sample [0, 1]; the last point is evaluated at 1 - epsilon to stay in
        // the last knot span, then replaced by the exact final control point.
        const double t = s + 1 == samples ? 1.0 : static_cast<double>(s) / static_cast<double>(samples - 1);
        const double tt = std::min(t, 1.0 - 1e-12);
        Point2 point;
        for (std::size_t i = 0; i < k; ++i) {
            const double b = basis(i, p, tt, knots);
            point.x += b * control[i].x;
            point.y += b * control[i].y;
        }
        curve.push_back(point);
    }
    curve.front() = control.front();
    curve.back() = control.back();
    return curve;
}

std::vector<double> sagittalAreas(const std::vector<Point2> &centreline,
                                  const std::vector<std::vector<Point2>> &walls,
                                  double widthCm, double minAreaCm) {
    if (centreline.size() < 2) {
        throw std::invalid_argument("sagittalAreas: need at least two centreline points");
    }
    if (!(widthCm > 0.0) || !(minAreaCm > 0.0)) {
        throw std::invalid_argument("sagittalAreas: width and minimum must be positive");
    }
    // One area per section between consecutive centreline points, taken at the
    // section midpoint.
    std::vector<double> areas;
    areas.reserve(centreline.size() - 1);
    for (std::size_t i = 0; i + 1 < centreline.size(); ++i) {
        const Point2 mid{0.5 * (centreline[i].x + centreline[i + 1].x),
                         0.5 * (centreline[i].y + centreline[i + 1].y)};
        double halfWidth = std::numeric_limits<double>::infinity();
        for (const auto &wall : walls) {
            if (wall.size() >= 2) {
                halfWidth = std::min(halfWidth, distanceToPolyline(mid, wall));
            }
        }
        if (!std::isfinite(halfWidth)) {
            throw std::invalid_argument("sagittalAreas: no wall polylines");
        }
        areas.push_back(std::max(minAreaCm, widthCm * halfWidth));
    }
    return areas;
}

// Builds the tract from a constriction position (cm from the glottis), a
// tongue-palate aperture (cm), a bump width (cm) and a lip-end rounding factor.
// Shared by vowels and consonants so both use the same illustrative walls.
std::vector<double> tractAreas(double constrictionX, double gap, double spread, double rounding) {
    const double palateY = 2.0;
    const double centreY = 1.0;

    const std::size_t n = kVowelSections;
    const double step = kVowelTractCm / static_cast<double>(n);
    std::vector<Point2> centre;
    std::vector<Point2> palate;
    std::vector<Point2> tongue;
    for (std::size_t i = 0; i <= n; ++i) {
        const double x = step * static_cast<double>(i);
        const double d = (x - constrictionX) / spread;
        const double lift = std::exp(-d * d);
        centre.push_back({x, centreY});
        palate.push_back({x, palateY});
        tongue.push_back({x, palateY - gap * lift});
    }
    const std::vector<Point2> floor = {{0.0, 0.0}, {kVowelTractCm, 0.0}};

    std::vector<double> areas = sagittalAreas(centre, {palate, tongue, floor}, 1.0, 0.05);
    const std::size_t lipStart = n - n / 4;
    for (std::size_t i = lipStart; i < areas.size(); ++i) {
        areas[i] = std::max(0.05, areas[i] * (1.0 - 0.6 * rounding));
    }
    return areas;
}

std::vector<double> vowelAreas(double height, double backness, double rounding) {
    const auto clamp01 = [](double v) { return std::max(0.0, std::min(1.0, v)); };
    height = clamp01(height);
    backness = clamp01(backness);
    rounding = clamp01(rounding);
    const double gap = 0.2 + 1.8 * height;             // 0.2 cm close .. 2 cm open
    const double constrictionX = 12.0 - 7.0 * backness; // cm from the glottis
    return tractAreas(constrictionX, gap, 3.0, rounding);
}

std::vector<double> consonantAreas(ConsonantPlace place, ConsonantManner manner) {
    double constrictionX = 12.0;
    switch (place) {
    case ConsonantPlace::Labial:
        constrictionX = 16.0;
        break;
    case ConsonantPlace::Alveolar:
        constrictionX = 12.0;
        break;
    case ConsonantPlace::Velar:
        constrictionX = 7.0;
        break;
    }
    // A stop closes the tract (aperture reaches the centreline), a fricative
    // leaves a narrow channel, and an approximant leaves a wide one.
    double gap = 0.3;
    switch (manner) {
    case ConsonantManner::Stop:
        gap = 1.0;
        break;
    case ConsonantManner::Fricative:
        gap = 0.85;
        break;
    case ConsonantManner::Approximant:
        gap = 0.3;
        break;
    }
    return tractAreas(constrictionX, gap, 1.0, 0.0);
}

std::vector<double> vowelResonances(double height, double backness, double rounding,
                                    std::size_t count) {
    return tubeResonances(vowelAreas(height, backness, rounding),
                          kVowelTractCm / static_cast<double>(kVowelSections), 6000.0, count);
}

} // namespace formant
