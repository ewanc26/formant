#include "formant/area.h"

#include <cmath>
#include <complex>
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

} // namespace formant
