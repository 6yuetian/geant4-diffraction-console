#pragma once

#include "G4ThreeVector.hh"

#include <array>
#include <vector>

using MillerIndices = std::array<int, 3>;

struct ElectronExit {
    MillerIndices hkl;
    G4ThreeVector direction;
};

class SingleCrystalDiffraction {
public:
    SingleCrystalDiffraction(double kineticEnergy, double thickness, const MillerIndices& zone,
                             const G4ThreeVector& localIncident, double maxReciprocalAngstrom);

    ElectronExit Sample() const;
    ElectronExit Sample(const G4ThreeVector& localIncident) const;
    double Wavelength() const { return wavelength_; }
    double BraggProbability() const { return 1.0 - beams_.front().cumulativeProbability; }
    std::size_t BeamCount() const { return beams_.size(); }

private:
    struct Beam {
        ElectronExit exit;
        double cumulativeProbability;
    };

    G4ThreeVector referenceIncident_;
    double wavelength_;
    std::vector<Beam> beams_;
};
