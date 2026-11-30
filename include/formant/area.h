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

} // namespace formant
