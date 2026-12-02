#pragma once

#include "Beamline.hh"

#include <optional>

namespace diffraction {

struct CapillaryRay {
    Ray ray;
    bool reflected;
    G4ThreeVector reflectionPoint{};
};

class EllipsoidalCapillary {
public:
    EllipsoidalCapillary(double sourceZ, double sourceToInlet, double length,
                         double workingDistance, double semiMinor);

    double InletZMm() const { return inletZ_; }
    double OutletZMm() const { return outletZ_; }
    double FocusZMm() const { return focusZ_; }
    double SemiMinorMm() const { return semiMinor_; }
    double BoreRadiusMm(double z) const;
    std::optional<CapillaryRay> Trace(const Ray& ray) const;

private:
    G4ThreeVector ScaledPosition(const G4ThreeVector& point) const;

    double inletZ_;
    double outletZ_;
    double focusZ_;
    double centerZ_;
    double semiMinor_;
    double semiMajor_;
};

}
