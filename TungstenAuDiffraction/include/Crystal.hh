#pragma once

#include <complex>

namespace diffraction {

inline constexpr double kGoldLatticeAngstrom = 4.07894;
inline constexpr double kHcKeVAngstrom = 12.39841984332;
inline constexpr double kGoldMinimumEnergyKeV = 5;

inline constexpr double kLineKeV = 59.318847;

enum class Element { Silicon, Gold };

struct DiffractionEfficiency {
    double sigma = 0;
    double pi = 0;
};

class CrystalDiffraction {
public:
    CrystalDiffraction(Element element, int order, double energyKeV);
    CrystalDiffraction(Element element, double reciprocalLength, double energyKeV);
    double BraggSine() const { return braggSine_; }
    double BraggCenterSine() const;
    double HalfWidthSine() const;
    double LaueDeviation(double incidenceSine, double entranceCosine, double exitCosine) const;
    DiffractionEfficiency ThickBragg(double incidenceSine) const;
    DiffractionEfficiency Laue(double incidenceSine, double entranceCosine,
                               double exitCosine, double thicknessNm) const;

private:
    double wavelengthAngstrom_;
    double braggSine_;
    std::complex<double> chi0_;
    std::complex<double> chiH_;
};

}
