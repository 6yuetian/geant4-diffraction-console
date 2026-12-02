#pragma once

#include "Crystal.hh"
#include "G4ThreeVector.hh"

#include <array>
#include <vector>

namespace diffraction {

// Geometry coordinates and lengths are in mm, as in Geant4 transport.
inline constexpr double kBeamRadius = 0.005;
inline constexpr double kTargetFrontZ = 5.0;
inline constexpr double kHandoffGapMm = 0.010;
inline constexpr double kDefaultCollimatorZ = 40.0;
inline constexpr double kSlitHalfWidth = 0.012;
inline constexpr double kSlitHalfHeight = 3.0;
inline constexpr double kSiliconHalfLength = 12.5;
inline constexpr double kSiliconHalfHeight = 15.0;
inline constexpr double kGoldHalfLength = 5.0;
inline constexpr double kGoldHalfHeight = 15.0;
inline constexpr double kFirstSiZ = 60.0;
inline constexpr double kSecondSiZ = 90.0;
inline constexpr double kPixelPitch = 0.10;
inline constexpr double kDetectorMinX = -5.0;
inline constexpr double kDetectorMinY = -30.0;
inline constexpr int kPixelsX = 250;
inline constexpr int kPixelsY = 600;

struct Ray {
    G4ThreeVector position;
    G4ThreeVector direction;
    double energyKeV;
    double weight;
};

class GoldOptics;
struct Options;

struct DetectorHit {
    double xMm;
    double yMm;
    double energyKeV;
    double angleDeg;
    double weight;
    int order;
    std::array<int, 3> hkl{};
    double detectorAngleDeg = 0;
};

struct ReferencePath {
    G4ThreeVector handoff;
    G4ThreeVector firstSilicon;
    G4ThreeVector secondSilicon;
    G4ThreeVector gold;
    G4ThreeVector goldExit;
    G4ThreeVector detector;
};

struct TraceResult {
    std::array<double, 2> monochromatorWeight{};
    std::vector<DetectorHit> hits;
};

class Beamline {
public:
    explicit Beamline(const Options& options);
    TraceResult Trace(const Ray& ray, int azimuthSamples, const GoldOptics* scan = nullptr) const;
    ReferencePath GetReferencePath() const;
    double GetCollimatorZMm() const { return collimatorZMm_; }
    double GetCollimatorRadiusMm() const { return collimatorRadiusMm_; }
    double GetDetectorDistanceMm() const { return detectorDistanceMm_; }
    double GetDetectorZMm() const { return goldCenter_.z() + detectorDistanceMm_; }
    double GetBeamOffsetMm() const { return goldCenter_.x(); }
    double GetSiliconAngleRad() const { return siliconAngle_; }
    double GetGoldAngleRad() const { return goldAngle_; }

private:
    void Propagate(const Ray& ray, int family, const CrystalDiffraction& silicon,
                   const CrystalDiffraction& gold, TraceResult& result, const GoldOptics* scan) const;

    G4ThreeVector GoldExitPoint(const G4ThreeVector& front, const G4ThreeVector& incoming,
                                const G4ThreeVector& outgoing) const;

    double goldThicknessNm_;
    double handoffZMm_;
    double collimatorZMm_;
    double collimatorRadiusMm_;
    double detectorDistanceMm_;
    double siliconAngle_;
    double goldAngle_;
    G4ThreeVector siliconNormal_;
    G4ThreeVector goldPlaneNormal_;
    G4ThreeVector goldSurfaceNormal_;
    G4ThreeVector firstSilicon_;
    G4ThreeVector secondSilicon_;
    G4ThreeVector goldCenter_;
};

}
