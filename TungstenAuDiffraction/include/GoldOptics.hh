#pragma once

#include "Capillary.hh"

namespace diffraction {

inline constexpr double kArcHalfHeightMm = 30;
inline constexpr double kArcMinDeg = -90;
inline constexpr double kArcBinDeg = 0.1;
inline constexpr int kArcBins = 1800;
inline constexpr double kGoldMaximumEnergyKeV = 200;
inline constexpr double kWhiteDetectorHalfWidthMm = 60;
inline constexpr double kWhitePixelMm = 0.25;
inline constexpr int kWhitePixels = 480;

struct Options;

struct WhiteLaueRayPath {
    G4ThreeVector handoff;
    std::optional<G4ThreeVector> capillaryReflection;
    std::optional<G4ThreeVector> goldEntrance;
    // Each branch runs from the representative scattering point through the
    // exit surface to the detector.
    std::vector<std::array<G4ThreeVector, 3>> diffraction;
};

struct WhiteLaueLayout {
    explicit WhiteLaueLayout(const Options& options);

    double DetectorZMm() const { return sampleZMm + detectorDistanceMm; }
    bool HasAperture() const { return apertureDiameterMm > 0; }
    bool PassesAperture(const Ray& ray) const;

    double sampleZMm = 0;
    double detectorDistanceMm;
    double apertureZMm = 0;
    double apertureDiameterMm = 0;
    std::optional<EllipsoidalCapillary> capillary;
};

class GoldOptics {
public:
    GoldOptics(const Options& options, const G4ThreeVector& center, int maxIndex,
               double tiltX = 0, double tiltY = 0);

    void SetRotation(double angle);
    const G4ThreeVector& GetSurfaceNormal() const { return surfaceNormal_; }
    TraceResult TraceWhite(const Ray& ray, WhiteLaueRayPath* preview = nullptr) const;
    void Trace(const Ray& ray, double sigmaWeight, double piWeight, const G4ThreeVector& sigmaAxis,
               int incidentOrder, TraceResult& result, WhiteLaueRayPath* preview = nullptr) const;

private:
    struct Reflection {
        std::array<int, 3> hkl;
        G4ThreeVector referenceNormal;
        G4ThreeVector normal;
    };
    struct Shell {
        double reciprocalLength;
        std::vector<Reflection> reflections;
    };

    bool white_;
    double thicknessNm_;
    double detectorDistanceMm_;
    double maximumEnergyKeV_;
    G4ThreeVector center_;
    G4ThreeVector surfaceNormal_{0, 0, 1};
    std::vector<Shell> shells_;
};

}
