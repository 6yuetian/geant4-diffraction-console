#include "Visualization.hh"
#include "Beamline.hh"
#include "GoldOptics.hh"

#include "G4Circle.hh"
#include "G4Colour.hh"
#include "G4Polyline.hh"
#include "G4PhysicalConstants.hh"
#include "G4SystemOfUnits.hh"
#include "G4Text.hh"
#include "G4TrajectoryDrawByParticleID.hh"
#include "G4UIExecutive.hh"
#include "G4UImanager.hh"
#include "G4VUserVisAction.hh"
#include "G4VVisManager.hh"
#include "G4VisAttributes.hh"
#include "G4VisExecutive.hh"
#include "G4VisExtent.hh"

#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

namespace diffraction {
namespace {

void DrawPolyline(G4VVisManager& vis, const G4Colour& colour, G4Polyline& line, double width)
{
    G4VisAttributes style(colour);
    style.SetLineWidth(width);
    line.SetVisAttributes(style);
    vis.Draw(line);
}

void Line(G4VVisManager& vis, const G4Colour& colour,
          std::initializer_list<G4ThreeVector> points, double width = 2.0)
{
    G4Polyline line;
    for (const auto& point : points) {
        line.push_back(point);
    }
    DrawPolyline(vis, colour, line, width);
}

void Label(G4VVisManager& vis, const char* label, const G4ThreeVector& position,
           const G4Colour& colour)
{
    G4Text text(label, position);
    text.SetScreenSize(14);
    text.SetVisAttributes(G4VisAttributes(colour));
    vis.Draw(text);
}

void Outline(G4VVisManager& vis, const G4ThreeVector& center, const G4ThreeVector& along,
             double halfHeight, const G4Colour& colour)
{
    const G4ThreeVector height(0, halfHeight, 0);
    Line(vis, colour, {center - along - height, center + along - height,
                      center + along + height, center - along + height, center - along - height});
}

void DrawCircularAperture(G4VVisManager& vis, double z, double radius, const G4Colour& colour)
{
    G4Polyline opening;
    constexpr int segments = 48;
    for (int i = 0; i <= segments; ++i) {
        const double angle = CLHEP::twopi * i / segments;
        opening.push_back({radius * std::cos(angle), radius * std::sin(angle), z});
    }
    DrawPolyline(vis, colour, opening, 1.6);
}

void DrawScanDetector(G4VVisManager& vis, const G4ThreeVector& center, double radius, const G4Colour& colour)
{
    const auto point = [&](double angle, double y) {
        return center + G4ThreeVector(radius * std::sin(angle), y,
                                     radius * std::cos(angle));
    };
    constexpr int sections = 12;
    constexpr int steps = sections * 6;
    const double halfSpan = -kArcMinDeg * deg;
    for (double y : {-kArcHalfHeightMm, kArcHalfHeightMm}) {
        G4Polyline rim;
        for (int i = 0; i <= steps; ++i) {
            rim.push_back(point(halfSpan * (2.0 * i / steps - 1), y));
        }
        DrawPolyline(vis, colour, rim, 2.4);
    }
    for (int i = 0; i <= sections; ++i) {
        const double angle = halfSpan * (2.0 * i / sections - 1);
        Line(vis, colour, {point(angle, -kArcHalfHeightMm), point(angle, kArcHalfHeightMm)}, 1.0);
    }
}

class BeamlineOverlay final : public G4VUserVisAction {
public:
    BeamlineOverlay(const Beamline& beamline, const WhiteLaueLayout& whiteLayout,
                    const std::function<const std::vector<WhiteLaueRayPath>&()>& whitePaths,
                    const GoldOptics* scanGold)
        : beamline_(beamline), whiteLayout_(whiteLayout), whitePaths_(whitePaths), scanGold_(scanGold)
    {
        if (scanGold_) {
            const auto path = beamline_.GetReferencePath();
            const Ray incident{path.secondSilicon, {0, 0, 1}, kLineKeV, 1};
            TraceResult trace;
            WhiteLaueRayPath preview;
            scanGold_->Trace(incident, 0.5, 0.5, {0, 1, 0}, 1, trace, &preview);
            for (std::size_t i = 0; i < trace.hits.size(); ++i) {
                if (trace.hits[i].hkl == std::array{1, 1, 1}) {
                    scanBranch_ = preview.diffraction[i];
                    break;
                }
            }
        }
    }

    void Draw() override
    {
        auto* vis = G4VVisManager::GetConcreteInstance();
        if (!vis) {
            return;
        }

        const G4Colour text(0.82, 0.88, 0.95);
        const G4Colour silicon(0.38, 0.71, 1.0);
        const G4Colour gold(1.0, 0.85, 0.36);
        const G4Colour detector(0.35, 0.87, 0.71);
        const G4Colour reference(1.0, 0.52, 0.29);
        if (whiteLayout_.sampleZMm > 0) {
            const double sampleZ = whiteLayout_.sampleZMm;
            const double detectorZ = whiteLayout_.DetectorZMm();
            Outline(*vis, {0, 0, sampleZ}, {kGoldHalfLength, 0, 0}, kGoldHalfHeight, gold);
            Outline(*vis, {0, 0, detectorZ}, {kWhiteDetectorHalfWidthMm, 0, 0},
                    kWhiteDetectorHalfWidthMm, detector);
            Label(*vis, "W foil", {-12, 0, kTargetFrontZ}, text);
            Label(*vis, "Au film", {12, 0, sampleZ}, gold);
            Label(*vis, "White-Laue detector", {30, 0, detectorZ - 8}, detector);
            if (whiteLayout_.capillary) {
                const auto& capillary = *whiteLayout_.capillary;
                for (double sign : {-1.0, 1.0}) {
                    G4Polyline profile;
                    for (int i = 0; i <= 48; ++i) {
                        const double z = capillary.InletZMm()
                            + i * (capillary.OutletZMm() - capillary.InletZMm()) / 48;
                        profile.push_back({sign * capillary.BoreRadiusMm(z), 0, z});
                    }
                    profile.SetVisAttributes(G4VisAttributes(reference));
                    vis->Draw(profile);
                }
                Label(*vis, "Ellipsoidal capillary",
                      {-16, 0, 0.5 * (capillary.InletZMm() + capillary.OutletZMm())}, reference);
            } else if (whiteLayout_.HasAperture()) {
                DrawCircularAperture(*vis, whiteLayout_.apertureZMm,
                                     0.5 * whiteLayout_.apertureDiameterMm, reference);
                Label(*vis, "Circular aperture", {-22, 0, whiteLayout_.apertureZMm}, reference);
            }
            const G4Colour incident(1.0, 0.86, 0.28);
            for (const auto& ray : whitePaths_()) {
                if (ray.capillaryReflection) {
                    Line(*vis, incident, {ray.handoff, *ray.capillaryReflection, *ray.goldEntrance});
                } else {
                    Line(*vis, incident, {ray.handoff, *ray.goldEntrance});
                }
                for (const auto& branch : ray.diffraction) {
                    Line(*vis, reference, {*ray.goldEntrance, branch[0], branch[1], branch[2]});
                }
            }
            return;
        }
        const auto path = beamline_.GetReferencePath();
        const double siAngle = beamline_.GetSiliconAngleRad();
        const double auAngle = beamline_.GetGoldAngleRad();

        const double collimatorZ = beamline_.GetCollimatorZMm();
        const double collimatorRadius = beamline_.GetCollimatorRadiusMm();
        if (collimatorRadius > 0) {
            DrawCircularAperture(*vis, collimatorZ, collimatorRadius, reference);
            Label(*vis, "Circular collimator", {7, 0, collimatorZ - 4}, reference);
        } else {
            Outline(*vis, {0, 0, collimatorZ}, {kSlitHalfWidth, 0, 0}, kSlitHalfHeight, text);
            Label(*vis, "Slit", {7, 0, collimatorZ - 4}, text);
        }
        const G4ThreeVector alongSi = kSiliconHalfLength
            * G4ThreeVector(std::sin(siAngle), 0, std::cos(siAngle));
        Outline(*vis, path.firstSilicon, alongSi, kSiliconHalfHeight, silicon);
        Outline(*vis, path.secondSilicon, alongSi, kSiliconHalfHeight, silicon);
        const G4ThreeVector normal = scanGold_ ? scanGold_->GetSurfaceNormal()
            : G4ThreeVector(std::sin(auAngle), 0, std::cos(auAngle));
        const auto alongAu = kGoldHalfLength * G4ThreeVector(normal.z(), 0, -normal.x());
        Outline(*vis, path.gold, alongAu, kGoldHalfHeight, gold);

        std::optional<G4ThreeVector> detectorSpot;
        if (scanGold_) {
            DrawScanDetector(*vis, path.gold, beamline_.GetDetectorDistanceMm(), detector);
            const G4ThreeVector detectorLabel = path.gold + G4ThreeVector(28, 0, beamline_.GetDetectorDistanceMm() + 6);
            Label(*vis, "Semicylindrical detector", detectorLabel, detector);

            const G4Colour planeTrace(0.74, 0.63, 1.0);
            for (int start = -14; start < 16; start += 4) {
                Line(*vis, planeTrace, {path.gold + start * normal, path.gold + (start + 2) * normal});
            }
            Label(*vis, "Au(111) plane trace", {17, 0, path.gold.z() + 16}, planeTrace);

            const G4Colour electrons(0.25, 0.85, 1.0);
            Line(*vis, electrons, {{0, 0, 0}, {0, 0, kTargetFrontZ}});
            Line(*vis, reference, {path.handoff, path.firstSilicon, path.secondSilicon, path.gold}, 2.5);
            if (scanBranch_) {
                const auto& [midpoint, exit, spot] = *scanBranch_;
                Line(*vis, reference, {path.gold, midpoint, exit, spot}, 2.5);
                detectorSpot = spot;
            }
        } else {
            const double halfWidth = 0.5 * kPixelsX * kPixelPitch;
            const double halfHeight = 0.5 * kPixelsY * kPixelPitch;
            const G4ThreeVector detectorCenter(beamline_.GetBeamOffsetMm() + kDetectorMinX + halfWidth,
                                               kDetectorMinY + halfHeight, beamline_.GetDetectorZMm());
            Outline(*vis, detectorCenter, {halfWidth, 0, 0}, halfHeight, detector);
            Line(*vis, reference, {path.handoff, path.firstSilicon, path.secondSilicon,
                                   path.gold, path.goldExit, path.detector}, 2.5);
            detectorSpot = path.detector;
            Label(*vis, "Detector", {27, 0, beamline_.GetDetectorZMm() - 10}, detector);
        }
        if (detectorSpot) {
            G4Circle spot(*detectorSpot);
            spot.SetScreenSize(7);
            spot.SetFillStyle(G4VMarker::filled);
            spot.SetVisAttributes(G4VisAttributes(reference));
            vis->Draw(spot);
        }

        Label(*vis, "Source (z = 0 mm)", {9, 0, -15}, text);
        Label(*vis, "W foil", {-10, 0, -12}, text);
        Label(*vis, "Si(111) 1", {11, 0, kFirstSiZ - 8}, silicon);
        Label(*vis, "Si(111) 2", {11, 0, kSecondSiZ - 8}, silicon);
        Label(*vis, scanGold_ ? "Au film" : "Au(111) Laue", {12, 0, path.gold.z() - 8}, gold);
        Label(*vis, "Design ray (59.319 keV)", {-10, 0, path.gold.z() + 11}, reference);
    }

private:
    const Beamline& beamline_;
    const WhiteLaueLayout& whiteLayout_;
    const std::function<const std::vector<WhiteLaueRayPath>&()>& whitePaths_;
    const GoldOptics* scanGold_;
    std::optional<std::array<G4ThreeVector, 3>> scanBranch_;
};

void Command(G4UImanager& ui, const char* command)
{
    const int status = ui.ApplyCommand(command);
    if (status != 0) {
        throw std::runtime_error(std::string("Geant4 visualization command failed: ") + command
                                 + " (status " + std::to_string(status) + ")");
    }
}

}

void OpenViewer(const Beamline& beamline, const std::function<void()>& runPreview,
                const WhiteLaueLayout& whiteLayout,
                const std::function<const std::vector<WhiteLaueRayPath>&()>& whitePaths,
                const GoldOptics* scanGold)
{
#if defined(__linux__)
    if (!std::getenv("DISPLAY") && !std::getenv("WAYLAND_DISPLAY")) {
        throw std::runtime_error("No graphical display. Run --vis from a terminal in the Ubuntu desktop "
                                 "or from an X11-forwarded session.");
    }
#endif

    int argc = 1;
    char program[] = "tungsten_au";
    char* argv[] = {program, nullptr};
#ifdef _WIN32
    G4UIExecutive session(argc, argv, "win32");
#else
    G4UIExecutive session(argc, argv);
#endif

    BeamlineOverlay overlay(beamline, whiteLayout, whitePaths, scanGold);
    const double whiteSampleZ = whiteLayout.sampleZMm;
    G4VisExecutive vis("quiet");
    vis.Initialize();
    G4VisExtent extent = whiteSampleZ > 0
        ? G4VisExtent(-60, 60, -60, 60, -20, whiteLayout.DetectorZMm())
        : G4VisExtent(-15, 32, -32, 32, -20, beamline.GetDetectorZMm() + 8);
    if (scanGold) {
        const double axisX = beamline.GetBeamOffsetMm();
        const double radius = beamline.GetDetectorDistanceMm();
        extent = G4VisExtent(axisX - radius, axisX + radius,
                             -kArcHalfHeightMm, kArcHalfHeightMm, -20,
                             beamline.GetReferencePath().gold.z() + radius + 10);
    }
    vis.RegisterRunDurationUserVisAction("X-ray beamline", &overlay, extent);
    auto* trackColours = new G4TrajectoryDrawByParticleID("Transport");
    trackColours->Set("e-", G4Colour(0.25, 0.85, 1.0));
    trackColours->Set("gamma", G4Colour(0.77, 1.0, 0.49));
    vis.RegisterModel(trackColours);

    auto& ui = *G4UImanager::GetUIpointer();
#ifdef _WIN32
    Command(ui, "/vis/open TOOLSSG_WINDOWS_GLES 1000x650");
#else
    Command(ui, "/vis/open OGL 1180x720");
#endif
    if (!vis.GetCurrentViewer()) {
        throw std::runtime_error("Could not open the Geant4 OpenGL viewer. Check the graphical display "
                                 "and the Geant4 Qt/OpenGL build.");
    }
    Command(ui, "/vis/viewer/set/autoRefresh false");
    Command(ui, "/vis/drawVolume");
    Command(ui, "/vis/geometry/set/visibility World 0 false");
    Command(ui, "/vis/geometry/set/visibility Downstream 0 false");
    Command(ui, "/vis/scene/add/userAction");
    Command(ui, "/vis/scene/add/trajectories");
    Command(ui, "/vis/scene/endOfEventAction accumulate 10");
    Command(ui, "/vis/viewer/set/upVector 1 0 0");
    Command(ui, "/vis/viewer/set/viewpointVector 0.36 1 -0.16");
    Command(ui, "/vis/viewer/set/background 0.05 0.07 0.11");
    Command(ui, "/vis/viewer/set/autoRefresh true");

    if (whiteLayout.HasAperture()) {
        std::cout << "Preview circular aperture: z=" << whiteLayout.apertureZMm
                  << " mm, diameter=" << whiteLayout.apertureDiameterMm << " mm." << std::endl;
    } else if (whiteSampleZ <= 0) {
        std::cout << "Preview collimator: z=" << beamline.GetCollimatorZMm() << " mm, ";
        if (beamline.GetCollimatorRadiusMm() > 0) {
            std::cout << "diameter=" << 2 * beamline.GetCollimatorRadiusMm() << " mm." << std::endl;
        } else {
            std::cout << "rectangular slit 0.024 x 6 mm." << std::endl;
        }
    }
    if (scanGold) {
        std::cout << "Static preview: orange is the 59.319 keV reference ray; "
                     "purple shows the Au(111) plane trace." << std::endl;
    } else {
        std::cout << "Viewer colours: cyan electrons, green photons in Geant4 transport."
                  << (whiteSampleZ > 0
                          ? " Yellow marks incident rays reaching Au; orange marks weighted diffraction paths."
                          : " Orange shows the monochromatic design ray.") << std::endl;
        runPreview();
    }
    Command(ui, whiteSampleZ > 0 ? "/vis/viewer/rebuild" : "/vis/viewer/flush");
    std::cout << "Preview ready." << std::endl;
    session.SessionStart();
}

}
