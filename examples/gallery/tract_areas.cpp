// Prints the illustrative area function of each gesture in mouth_gestures.txt,
// one JSON object per line. Offline tool for the mouth gallery (#119 model);
// the renderer does not use these areas.
#include <formant/area.h>

#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

formant::ConsonantPlace placeFrom(const std::string &word) {
    if (word == "labial") return formant::ConsonantPlace::Labial;
    if (word == "velar") return formant::ConsonantPlace::Velar;
    return formant::ConsonantPlace::Alveolar;
}

formant::ConsonantManner mannerFrom(const std::string &word) {
    if (word == "stop") return formant::ConsonantManner::Stop;
    if (word == "fricative") return formant::ConsonantManner::Fricative;
    return formant::ConsonantManner::Approximant;
}

void emit(const std::string &name, const std::string &kind, const std::vector<double> &areas) {
    std::cout << "{\"sound\":\"" << name << "\",\"kind\":\"" << kind << "\",\"areas\":[";
    for (std::size_t i = 0; i < areas.size(); ++i) {
        std::cout << (i ? "," : "") << std::setprecision(6) << areas[i];
    }
    std::cout << "]}\n";
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "usage: tract_areas mouth_gestures.txt\n";
        return 2;
    }
    std::ifstream file(argv[1]);
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::istringstream fields(line);
        std::string kind;
        std::string name;
        fields >> kind >> name;
        if (kind == "vowel") {
            double height = 0.0, backness = 0.0, rounding = 0.0;
            fields >> height >> backness >> rounding;
            emit(name, kind, formant::vowelAreas(height, backness, rounding));
        } else if (kind == "cons") {
            std::string place, manner;
            fields >> place >> manner;
            emit(name, kind, formant::consonantAreas(placeFrom(place), mannerFrom(manner)));
        }
    }
    return 0;
}
