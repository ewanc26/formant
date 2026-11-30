#pragma once

#include <cstddef>
#include <vector>

namespace formant {

// Resonances of a lossless vocal tract described by cross-sectional areas
// (issue #118). The tube is `areasCm2` in order from the glottis to the lips,
// each section `sectionLengthCm` long. The lips are open (pressure release)
// and the glottis is closed (velocity zero). Only area ratios matter, so
// scaling every area leaves the result unchanged.
//
// Returns up to `count` resonance frequencies in Hz, lowest first, found below
// `maxHz`. Offline analysis only: this is not called by the renderer, so the
// synthesiser still sees four formant bands per phoneme (see docs/articulatory.md).
std::vector<double> tubeResonances(const std::vector<double> &areasCm2,
                                   double sectionLengthCm, double maxHz,
                                   std::size_t count);

// A point in the midsagittal plane, in centimetres. x grows towards the lips
// and y upwards, which is only a convention: nothing here depends on it.
struct Point2 {
    double x = 0.0;
    double y = 0.0;
};

// Clamped uniform cubic B-spline through the control points, sampled at
// `samples` evenly spaced parameter values (issue #117). The curve starts and
// ends on the first and last control points. Deterministic and dependency-free.
std::vector<Point2> bsplineCurve(const std::vector<Point2> &control, std::size_t samples);

// Cross-sectional areas along a vocal-tract centreline (issue #117).
// `centreline` runs from the glottis to the lips. Each section's area is its
// sagittal half-width, the distance from the centreline point to the nearest
// wall polyline, times `widthCm`. The result is never below `minAreaCm`,
// so a closure does not produce a zero area. Only ratios reach the solver,
// so the scale of `widthCm` does not affect resonances.
std::vector<double> sagittalAreas(const std::vector<Point2> &centreline,
                                  const std::vector<std::vector<Point2>> &walls,
                                  double widthCm, double minAreaCm);

// Qualitative vowel tract (issue #119, first slice). Each gesture is in [0, 1]:
//   height:   0 close (narrow tongue gap) .. 1 open (wide gap)
//   backness: 0 front (constriction near the lips) .. 1 back (near the pharynx)
//   rounding: 0 spread .. 1 rounded (narrower lip-end sections)
// The walls are illustrative, not fitted to any speaker, so this model is
// used for ordering checks (F1 follows openness, F2 follows frontness), not
// for absolute frequencies. Returns section areas from the glottis to the
// lips, 20 sections over a 17.5 cm tract.
constexpr double kVowelTractCm = 17.5;
constexpr std::size_t kVowelSections = 20;
std::vector<double> vowelAreas(double height, double backness, double rounding);

// Resonances of a vowel gesture: the first `count` tubeResonances below `maxHz`.
std::vector<double> vowelResonances(double height, double backness, double rounding,
                                    std::size_t count);

// Qualitative consonant constrictions (issue #119). A place sets where the
// constriction sits along the tract (labial near the lips, velar near the
// palate); a manner sets how far it closes (stop, fricative or approximant).
// Same illustrative walls as the vowel model, so use these for ordering
// checks only.
enum class ConsonantPlace { Labial, Alveolar, Velar };
enum class ConsonantManner { Stop, Fricative, Approximant };
std::vector<double> consonantAreas(ConsonantPlace place, ConsonantManner manner);

} // namespace formant
