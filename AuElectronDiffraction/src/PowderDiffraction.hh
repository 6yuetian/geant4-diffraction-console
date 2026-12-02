#pragma once

#include "G4ThreeVector.hh"

#include <array>
#include <vector>

using MillerIndices = std::array<int, 3>;

struct ElectronExit {
    MillerIndices hkl;
    G4ThreeVector direction;
};

class PowderDiffraction {
public:
    PowderDiffraction(double kineticEnergy, double thickness, double angularSigma);

    ElectronExit Sample(const G4ThreeVector& incident) const;
    double Wavelength() const { return wavelength_; }
    double BraggProbability() const { return rings_.back().cumulativeProbability; }

private:
    struct Ring {
        MillerIndices hkl;
        double angle;
        double cumulativeProbability;
    };

    double wavelength_;
    double angularSigma_;
    std::vector<Ring> rings_;
};
