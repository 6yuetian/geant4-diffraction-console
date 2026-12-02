#pragma once

#include "Beamline.hh"
#ifdef GEANT4_CONSOLE_PHYSICS
#include "PhysicsSettings.hh"
#endif

#include <filesystem>
#include <optional>
#include <vector>

namespace diffraction {


struct Options {
#ifdef GEANT4_CONSOLE_PHYSICS
    console_physics::Settings physics{console_physics::Model::livermore};
#endif
    std::filesystem::path cadMesh;
    bool mono = false;
    bool whiteLaue = false;
    bool visualize = false;
    int threads = 16;
    int events = 1000000;
    long seed = 143597;
    double monoEnergyKeV = kLineKeV;
    double electronEnergyKeV = 200;
    double beamDivergenceMrad = 0;
    double tungstenThicknessUm = 20;
    std::optional<double> tungstenToSampleMm;
    std::optional<double> collimatorDistanceMm;
    std::optional<double> collimatorDiameterMm;
    double detectorDistanceMm = 60;
    double goldThicknessNm = 100;
    double goldRockMicrorad = 0;
    int azimuthSamples = 64;
    std::vector<double> scanAnglesDeg;
    bool laueAperture = true;
    double laueApertureDistanceMm = 10;
    double laueApertureDiameterMm = 1;
    double laueApertureToAuMm = 1;
    double laueGapUm = 10;
    bool laueCapillary = false;
    double capillarySourceToInletMm = 12;
    double capillaryLengthMm = 110;
    double capillaryWorkingDistanceMm = 20;
    double capillarySemiMinorMm = 0.10;
    double laueTiltXDeg = 0;
    double laueTiltYDeg = 0;
    int laueMaxIndex = 4;
    std::filesystem::path output;
    std::filesystem::path sharedOutput;

    double PrimaryEnergyKeV() const { return mono ? monoEnergyKeV : electronEnergyKeV; }
    double TargetBackZMm() const { return kTargetFrontZ + tungstenThicknessUm / 1000.0; }
    double HandoffZMm() const { return TargetBackZMm() + kHandoffGapMm; }
    double CollimatorZMm() const
    {
        return collimatorDistanceMm ? TargetBackZMm() + *collimatorDistanceMm : kDefaultCollimatorZ;
    }
    double GoldZMm() const
    {
        return tungstenToSampleMm ? TargetBackZMm() + *tungstenToSampleMm : 120.0;
    }
};

void RunSimulation(const Options& options);

}
