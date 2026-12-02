#include "SingleCrystalDiffraction.hh"
#ifdef GEANT4_CONSOLE_PHYSICS
#include "PhysicsSettings.hh"
#endif

#ifdef AU_ELECTRON_WITH_VIS
#include "Preview.hh"
#endif

#include "G4Box.hh"

#ifdef GEANT4_CONSOLE_CAD
#include "CadMesh.hh"
#endif
#include "G4Colour.hh"
#include "G4Electron.hh"
#include "G4Event.hh"
#include "G4FastSimulationPhysics.hh"
#include "G4FastStep.hh"
#include "G4FastTrack.hh"
#include "G4LogicalVolume.hh"
#include "G4NistManager.hh"
#include "G4PVPlacement.hh"
#include "G4ParticleGun.hh"
#include "G4PhysicalConstants.hh"
#include "G4Region.hh"
#include "G4RotationMatrix.hh"
#include "G4RunManager.hh"
#include "G4SDManager.hh"
#include "G4Step.hh"
#include "G4SystemOfUnits.hh"
#include "G4Transform3D.hh"
#include "G4VFastSimulationModel.hh"
#include "G4VModularPhysicsList.hh"
#include "G4VSensitiveDetector.hh"
#include "G4VUserDetectorConstruction.hh"
#include "G4UserEventAction.hh"
#include "G4VUserPrimaryGeneratorAction.hh"
#include "G4VUserTrackInformation.hh"
#include "G4VisAttributes.hh"
#include "Randomize.hh"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>
#ifdef _WIN32
#include <random>
#else
#include <unistd.h>
#endif

namespace {
namespace fs = std::filesystem;

constexpr double sourceZ = -5 * mm;
constexpr double beamRadius = 5 * micrometer;
constexpr double detectorThickness = 1 * micrometer;

struct Options {
#ifdef GEANT4_CONSOLE_PHYSICS
    console_physics::Settings physics{console_physics::Model::fast};
#endif
    fs::path cadMesh;
    int events = 100000;
    bool visualize = false;
    double electronEnergy = 200 * keV;
    double beamDivergence = 0;
    int divergenceGridSubdivisions = 1;
    long seed = 75319;
    double filmThickness = 5 * nm;
    double detectorDistance = 500 * mm;
    double detectorWidth = 80 * mm;
    MillerIndices zoneAxis{0, 0, 1};
    double tiltX = 0.0;
    double tiltY = 0.0;
    double maxReciprocalAngstrom = 6.0;
    fs::path output =
        "au_single_crystal_hits.dat";
};

bool UsesFastDiffraction(const Options& options)
{
#ifdef GEANT4_CONSOLE_PHYSICS
    return !options.physics.HasEM();
#else
    static_cast<void>(options);
    return true;
#endif
}

template <typename T>
T ReadPositiveInteger(const std::string& value, const std::string& option)
{
    T number = 0;
    const char* end = value.data() + value.size();
    const auto result = std::from_chars(value.data(), end, number);
    if (result.ec != std::errc{} || result.ptr != end || number <= 0) {
        throw std::invalid_argument(option + " requires a positive integer");
    }
    return number;
}

double ReadNumber(const std::string& value, const std::string& option, double min, double max)
{
    char* end = nullptr;
    const char* start = value.c_str();
    const double number = std::strtod(start, &end);
    if (end == start || *end != '\0' || !std::isfinite(number) || number < min || number > max) {
        throw std::invalid_argument(option + " is outside the supported range. See --help.");
    }
    return number;
}

Options ParseOptions(int argc, char** argv)
{
    Options options;
    bool eventsSet = false;
    bool outputSet = false;
    for (int i = 1; i < argc; ++i) {
        const std::string option = argv[i];
        if (option == "--vis") {
            options.visualize = true;
            continue;
        }
        if (++i == argc || std::string(argv[i]).rfind("--", 0) == 0) {
            throw std::invalid_argument("Missing value for " + option);
        }
        const std::string value = argv[i];
        if (option == "--events") {
            options.events = ReadPositiveInteger<int>(value, option);
            eventsSet = true;
        } else if (option == "--electron-energy-kev") {
            options.electronEnergy = ReadNumber(value, option, 50, 1000) * keV;
        } else if (option == "--beam-divergence-mrad") {
            options.beamDivergence = ReadNumber(value, option, 0, 20) * milliradian;
        } else if (option == "--divergence-grid-subdivisions") {
            options.divergenceGridSubdivisions = ReadPositiveInteger<int>(value, option);
            if (options.divergenceGridSubdivisions > 4) {
                throw std::invalid_argument(option + " must be in the range 1–4");
            }
        } else if (option == "--seed") {
            options.seed = ReadPositiveInteger<long>(value, option);
        } else if (option == "--film-thickness-nm") {
            options.filmThickness = ReadNumber(value, option, 0.1, 100) * nm;
        } else if (option == "--detector-distance-mm") {
            options.detectorDistance = ReadNumber(value, option, 1, 1e6) * mm;
        } else if (option == "--detector-width-mm") {
            options.detectorWidth = ReadNumber(value, option, 0.001, 1e6) * mm;
        } else if (option == "--zone-axis") {
            if (value != "001" && value != "110" && value != "111") {
                throw std::invalid_argument("--zone-axis must be 001, 110, or 111");
            }
            options.zoneAxis = {value[0] - '0', value[1] - '0', value[2] - '0'};
        } else if (option == "--tilt-x-mrad") {
            options.tiltX = ReadNumber(value, option, -50, 50) * milliradian;
        } else if (option == "--tilt-y-mrad") {
            options.tiltY = ReadNumber(value, option, -50, 50) * milliradian;
        } else if (option == "--g-max-inv-a") {
            options.maxReciprocalAngstrom = ReadNumber(value, option, 1, 8);
#ifdef GEANT4_CONSOLE_CAD
        } else if (option == "--cad-mesh" && !value.empty()) {
            options.cadMesh = fs::u8path(value);
#endif
#ifdef GEANT4_CONSOLE_PHYSICS
        } else if (console_physics::Parse(options.physics, option, value)) {
#endif
        } else if (option == "--output" && !value.empty()) {
            options.output = fs::u8path(value);
            outputSet = true;
        } else {
            throw std::invalid_argument("Invalid option or value: " + option);
        }
    }
#ifdef GEANT4_CONSOLE_PHYSICS
    console_physics::Validate(options.physics, true);
#endif
    if (options.visualize) {
        if (!eventsSet) {
            options.events = 24;
        }
        if (!outputSet) {
            options.output.clear();
        }
#ifndef AU_ELECTRON_WITH_VIS
        throw std::invalid_argument("Visualization was disabled at build time (AU_ELECTRON_WITH_VIS=OFF)");
#else
        if (!std::getenv("DISPLAY") && !std::getenv("WAYLAND_DISPLAY")) {
            throw std::invalid_argument("No graphical display. Open the preview from the Ubuntu desktop session.");
        }
#endif
    }
    return options;
}

class HitFile {
public:
    explicit HitFile(const fs::path& destination) : destination_(destination)
    {
        if (destination_.filename().empty()) {
            throw std::invalid_argument("--output requires a file path");
        }
        if (destination_.has_parent_path()) {
            fs::create_directories(destination_.parent_path());
        }
#ifdef _WIN32
        std::random_device random;
        for (int attempt = 0; attempt < 32; ++attempt) {
            const auto directory = destination_.parent_path()
                / (".geant4-write-" + std::to_string(random()) + "-" + std::to_string(random()));
            if (fs::create_directory(directory)) {
                staging_ = directory;
                temporary_ = staging_ / destination_.filename();
                return;
            }
        }
        throw std::runtime_error("Could not reserve a temporary output directory");
#else
        const std::string pattern = destination_.string() + ".partial.XXXXXX";
        std::vector<char> name(pattern.begin(), pattern.end());
        name.push_back('\0');
        const int fd = mkstemp(name.data());
        if (fd == -1) {
            throw std::system_error(errno, std::generic_category(), "Open " + pattern);
        }
        close(fd);
        temporary_ = name.data();
#endif
    }

    ~HitFile()
    {
        std::error_code error;
        fs::remove(temporary_, error);
#ifdef _WIN32
        fs::remove(staging_, error);
#endif
    }

    const fs::path& WorkingPath() const { return temporary_; }

    void Publish() const { fs::rename(temporary_, destination_); }

private:
    fs::path destination_;
    fs::path temporary_;
#ifdef _WIN32
    fs::path staging_;
#endif
};

class DiffractionTrackInfo final : public G4VUserTrackInformation {
public:
    explicit DiffractionTrackInfo(const MillerIndices& reflection) : hkl(reflection) {}
    const MillerIndices hkl;
};

class AngularDiffraction {
public:
    AngularDiffraction(const Options& options, const G4RotationMatrix& filmRotation)
        : options_(options), filmRotation_(filmRotation), inverseRotation_(filmRotation.inverse()),
          halfGrid_(options.beamDivergence > 0 ? 4 * options.divergenceGridSubdivisions : 0),
          width_(2 * halfGrid_ + 1), tables_(width_ * width_)
    {
    }

    const SingleCrystalDiffraction& OnAxis() { return Table(0, 0); }

    ElectronExit Sample(const G4ThreeVector& localIncident)
    {
        if (halfGrid_ == 0) {
            return OnAxis().Sample();
        }

        const auto lab = filmRotation_ * localIncident;
        const double step = SlopeStep();
        const int x = SampleGridIndex(lab.x() / (lab.z() * step));
        const int y = SampleGridIndex(lab.y() / (lab.z() * step));
        return Table(x, y).Sample(localIncident);
    }

private:
    double SlopeStep() const
    {
        return options_.beamDivergence / options_.divergenceGridSubdivisions;
    }

    int SampleGridIndex(double coordinate) const
    {
        const double bounded = std::clamp(coordinate, -double(halfGrid_), double(halfGrid_));
        const int lower = static_cast<int>(std::floor(bounded));
        // Independently selecting the neighbouring coordinates produces
        // bilinear interpolation of the four angular diffraction distributions.
        return G4UniformRand() < bounded - lower ? lower + 1 : lower;
    }

    const SingleCrystalDiffraction& Table(int x, int y)
    {
        auto& table = tables_[(y + halfGrid_) * width_ + x + halfGrid_];
        if (!table) {
            const double step = SlopeStep();
            const auto incident = G4ThreeVector(x * step, y * step, 1).unit();
            table.emplace(options_.electronEnergy, options_.filmThickness, options_.zoneAxis,
                          inverseRotation_ * incident, options_.maxReciprocalAngstrom);
        }
        return *table;
    }

    const Options& options_;
    const G4RotationMatrix filmRotation_;
    const G4RotationMatrix inverseRotation_;
    const int halfGrid_;
    const int width_;
    std::vector<std::optional<SingleCrystalDiffraction>> tables_;
};

class FilmModel final : public G4VFastSimulationModel {
public:
    FilmModel(G4Region* region, AngularDiffraction& crystal)
        : G4VFastSimulationModel("AuSingleCrystalDiffraction", region), crystal_(crystal) {}

    G4bool IsApplicable(const G4ParticleDefinition& particle) override
    {
        return &particle == G4Electron::Definition();
    }

    G4bool ModelTrigger(const G4FastTrack& fastTrack) override
    {
        return fastTrack.GetPrimaryTrack()->GetUserInformation() == nullptr;
    }

    void DoIt(const G4FastTrack& fastTrack, G4FastStep& step) override
    {
        const auto& track = *fastTrack.GetPrimaryTrack();
        const auto position = fastTrack.GetPrimaryTrackLocalPosition();
        const auto incident = fastTrack.GetPrimaryTrackLocalDirection();
        const auto exit = crystal_.Sample(incident);

        // Apply the diffraction direction once at the film midplane.
        const double path = -position.z() / incident.z();
        const double deltaTime = path / track.GetVelocity();
        step.ProposePrimaryTrackFinalPosition(position + path * incident);
        step.ProposePrimaryTrackFinalMomentumDirection(exit.direction);
        step.ProposePrimaryTrackFinalTime(track.GetGlobalTime() + deltaTime);
        step.ProposePrimaryTrackFinalProperTime(track.GetProperTime()
            + deltaTime * electron_mass_c2 / track.GetTotalEnergy());
        step.ProposePrimaryTrackPathLength(path);
        track.SetUserInformation(new DiffractionTrackInfo(exit.hkl));
    }

private:
    AngularDiffraction& crystal_;
};

struct HitCounts {
    std::uint64_t direct = 0;
    std::uint64_t bragg = 0;
};

class PlaneDetector final : public G4VSensitiveDetector {
public:
    PlaneDetector(std::ofstream& output, HitCounts& counts, bool requireDiffractionInfo)
        : G4VSensitiveDetector("ElectronDetectionPlane"), output_(output), counts_(counts),
          requireDiffractionInfo_(requireDiffractionInfo) {}

    G4bool ProcessHits(G4Step* step, G4TouchableHistory*) override
    {
        auto* track = step->GetTrack();
        const auto* entry = step->GetPreStepPoint();
        if (entry->GetStepStatus() != fGeomBoundary || track->GetDefinition() != G4Electron::Definition()) {
            return false;
        }
        const auto* info = static_cast<const DiffractionTrackInfo*>(track->GetUserInformation());
        if (!info && (requireDiffractionInfo_ || track->GetParentID() != 0)) {
            return false;
        }
        const auto hkl = info ? info->hkl : MillerIndices{0, 0, 0};
        const bool diffracted = hkl != MillerIndices{0, 0, 0};
        if (output_.is_open()) {
            const auto& p = entry->GetPosition();
            const auto& direction = entry->GetMomentumDirection();
            const auto id = G4RunManager::GetRunManager()->GetCurrentEvent()->GetEventID();
            output_ << id << '\t' << track->GetTrackID() << '\t'
                    << p.x() / mm << '\t' << p.y() / mm << '\t' << p.z() / mm << '\t'
                    << entry->GetKineticEnergy() / keV << '\t'
                    << direction.x() << '\t' << direction.y() << '\t' << direction.z() << '\t'
                    << direction.theta() / milliradian << '\t' << entry->GetGlobalTime() / ns << '\t'
                    << diffracted << '\t' << hkl[0] << '\t' << hkl[1] << '\t' << hkl[2] << '\n';
        }
        ++(diffracted ? counts_.bragg : counts_.direct);
        track->SetTrackStatus(fStopAndKill);
        return true;
    }

private:
    std::ofstream& output_;
    HitCounts& counts_;
    bool requireDiffractionInfo_;
};

class Beamline final : public G4VUserDetectorConstruction {
public:
    Beamline(const Options& options, AngularDiffraction* crystal,
             const G4RotationMatrix& filmRotation, std::ofstream& output, HitCounts& counts)
        : options_(options), crystal_(crystal), filmRotation_(filmRotation), output_(output), counts_(counts) {}

    G4VPhysicalVolume* Construct() override
    {
        auto* nist = G4NistManager::Instance();
        auto* vacuum = nist->FindOrBuildMaterial("G4_Galactic");
        auto* gold = nist->FindOrBuildMaterial("G4_Au");
        const double halfWidth = options_.detectorWidth / 2;
        const double worldHalfSize = std::max({10 * mm, halfWidth + 1 * mm,
                                                options_.detectorDistance + 1 * mm});
        auto* world = new G4LogicalVolume(
            new G4Box("VacuumWorld", worldHalfSize, worldHalfSize, worldHalfSize), vacuum, "VacuumWorld");
        auto* placement = new G4PVPlacement(nullptr, {}, world, "VacuumWorld", nullptr, false, 0);
        world->SetVisAttributes(G4VisAttributes::GetInvisible());

        auto* film = new G4LogicalVolume(
            new G4Box("GoldFilm", 1 * mm, 1 * mm, options_.filmThickness / 2), gold, "GoldFilm");
        new G4PVPlacement(G4Transform3D(filmRotation_, {}), film, "GoldFilm", world, false, 0, true);
        film->SetVisAttributes(G4VisAttributes(G4Colour(1, 0.77, 0.23)));
        filmRegion_ = new G4Region("GoldFilmRegion");
        filmRegion_->AddRootLogicalVolume(film);

        plane_ = new G4LogicalVolume(
            new G4Box("DetectorPlane", halfWidth, halfWidth, detectorThickness / 2), vacuum, "DetectorPlane");
        new G4PVPlacement(nullptr, {0, 0, options_.detectorDistance + detectorThickness / 2},
                          plane_, "DetectorPlane", world, false, 0, true);
        plane_->SetVisAttributes(G4VisAttributes(G4Colour(0.34, 0.85, 0.70, 0.5)));
#ifdef GEANT4_CONSOLE_CAD
        console_cad::Place(options_.cadMesh, world);
#endif
#ifdef GEANT4_CONSOLE_PHYSICS
        limits_.Apply(options_.physics, world);
#endif
        return placement;
    }

    void ConstructSDandField() override
    {
        if (crystal_) {
            filmModel_ = std::make_unique<FilmModel>(filmRegion_, *crystal_);
        }
        auto* detector = new PlaneDetector(output_, counts_, crystal_ != nullptr);
        G4SDManager::GetSDMpointer()->AddNewDetector(detector);
        plane_->SetSensitiveDetector(detector);
    }

private:
#ifdef GEANT4_CONSOLE_PHYSICS
    console_physics::GeometryLimits limits_;
#endif
    const Options& options_;
    AngularDiffraction* crystal_;
    const G4RotationMatrix filmRotation_;
    std::ofstream& output_;
    HitCounts& counts_;
    G4Region* filmRegion_ = nullptr;
    G4LogicalVolume* plane_ = nullptr;
    std::unique_ptr<FilmModel> filmModel_;
};

class TransportPhysics final : public G4VModularPhysicsList {
public:
    explicit TransportPhysics(const Options& options) : fast_(UsesFastDiffraction(options))
    {
        if (fast_) {
            auto* fast = new G4FastSimulationPhysics();
            fast->ActivateFastSimulation("e-");
            RegisterPhysics(fast);
        }
#ifdef GEANT4_CONSOLE_PHYSICS
        else {
            RegisterPhysics(console_physics::MakeEM(options.physics.model));
            console_physics::ConfigureEM(options.physics, *this, false);
        }
        if (options.physics.HasTrackingLimits()) {
            RegisterPhysics(new G4StepLimiterPhysics());
        }
#endif
    }

    void ConstructParticle() override
    {
        if (fast_) G4Electron::Definition();
        else G4VModularPhysicsList::ConstructParticle();
    }

    void SetCuts() override
    {
        if (!fast_) SetCutsWithDefault();
    }

private:
    const bool fast_;
};

class ElectronSource final : public G4VUserPrimaryGeneratorAction {
public:
    explicit ElectronSource(const Options& options) : options_(options)
    {
        gun_.SetParticleDefinition(G4Electron::Definition());
        gun_.SetParticleEnergy(options.electronEnergy);
        gun_.SetParticleMomentumDirection({0, 0, 1});
    }

    void GeneratePrimaries(G4Event* event) override
    {
        const double radius = beamRadius * std::sqrt(G4UniformRand());
        const double azimuth = twopi * G4UniformRand();
        gun_.SetParticlePosition({radius * std::cos(azimuth), radius * std::sin(azimuth), sourceZ});
        if (options_.beamDivergence > 0) {
            const double x = G4RandGauss::shoot(0, options_.beamDivergence);
            const double y = G4RandGauss::shoot(0, options_.beamDivergence);
            gun_.SetParticleMomentumDirection(G4ThreeVector(x, y, 1).unit());
        }
        gun_.GeneratePrimaryVertex(event);
    }

private:
    const Options& options_;
    G4ParticleGun gun_{1};
};

class EventProgress final : public G4UserEventAction {
public:
    explicit EventProgress(int total) : total_(total) {}

    void EndOfEventAction(const G4Event* event) override
    {
        const int done = event->GetEventID() + 1;
        if (done < total_ && done % 100 != 0) {
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        if (done >= total_ || now >= next_) {
            std::cout << "Progress " << (100.0 * done / total_) << "% ("
                      << done << '/' << total_ << " events)" << std::endl;
            next_ = now + std::chrono::milliseconds(500);
        }
    }

private:
    const int total_;
    std::chrono::steady_clock::time_point next_ = std::chrono::steady_clock::now();
};

void Run(const Options& options)
{
    G4RotationMatrix rotationX, rotationY;
    rotationX.rotateX(options.tiltX);
    rotationY.rotateY(options.tiltY);
    const auto filmRotation = rotationY * rotationX;
    std::unique_ptr<AngularDiffraction> crystal;
    if (UsesFastDiffraction(options)) {
        crystal = std::make_unique<AngularDiffraction>(options, filmRotation);
    }
    const auto* axialCrystal = crystal ? &crystal->OnAxis() : nullptr;
    const double wavelength = axialCrystal ? axialCrystal->Wavelength()
        : twopi * hbarc / std::sqrt(options.electronEnergy * (options.electronEnergy + 2 * electron_mass_c2));
    std::unique_ptr<HitFile> hitFile;
    std::ofstream output;
    if (!options.output.empty()) {
        hitFile = std::make_unique<HitFile>(options.output);
        output.exceptions(std::ios::badbit | std::ios::failbit);
        output.open(hitFile->WorkingPath());
        output << std::setprecision(12)
               << "# kinetic_keV=" << options.electronEnergy / keV << " wavelength_A=" << wavelength / angstrom
               << " beam_divergence_mrad=" << options.beamDivergence / milliradian
               << " divergence_grid_subdivisions=" << options.divergenceGridSubdivisions
               << " film_nm=" << options.filmThickness / nm << " detector_z_mm=" << options.detectorDistance / mm
               << " detector_width_mm=" << options.detectorWidth / mm
               << " zone_axis=" << options.zoneAxis[0] << options.zoneAxis[1] << options.zoneAxis[2]
               << " tilt_x_mrad=" << options.tiltX / milliradian << " tilt_y_mrad=" << options.tiltY / milliradian
               << " g_max_inv_A=" << options.maxReciprocalAngstrom << " basis_beams=" << (axialCrystal ? axialCrystal->BeamCount() : 0)
               << " seed=" << options.seed << " primaries=" << options.events
               << " model_bragg_probability=" << (axialCrystal ? axialCrystal->BraggProbability() : 0.) << '\n'
               << "event_id\ttrack_id\tx_mm\ty_mm\tz_mm\tkinetic_keV\tdir_x\tdir_y\tdir_z\t"
                  "scatter_mrad\ttime_ns\tdiffracted\th\tk\tl\n";
    }

    HitCounts counts;
    G4Random::setTheSeed(options.seed);
    G4RunManager runManager;
    runManager.SetUserInitialization(new Beamline(options, crystal.get(), filmRotation, output, counts));
    runManager.SetUserInitialization(new TransportPhysics(options));
    runManager.SetUserAction(new ElectronSource(options));
    if (!options.visualize) {
        runManager.SetUserAction(new EventProgress(options.events));
    }
    runManager.Initialize();
#ifdef GEANT4_CONSOLE_PHYSICS
    console_physics::Report(options.physics, false);
#endif

    const auto run = [&] {
        if (!options.visualize) {
            std::cout << "Progress 0% (0/" << options.events << " events)" << std::endl;
        }
        runManager.BeamOn(options.events);
        std::cout << "Detector hits: " << counts.direct + counts.bragg << " ("
                  << counts.direct << " direct, " << counts.bragg << " Bragg)\n";
        if (hitFile) {
            output << "# direct_hits=" << counts.direct << " bragg_hits=" << counts.bragg
                   << " missed=" << options.events - counts.direct - counts.bragg << '\n';
            output.close();
            hitFile->Publish();
            std::cout << "Output: " << fs::absolute(options.output).u8string() << '\n';
        }
    };
#ifdef AU_ELECTRON_WITH_VIS
    if (options.visualize) {
        OpenPreview(run);
        return;
    }
#endif
    run();
}
} // namespace

static int RunMain(int argc, char** argv)
{
    if (argc == 2 && std::string(argv[1]) == "--help") {
        std::cout << "Simulate transmission electron diffraction from a single-crystal gold film.\n"
                     "  --events N                  Number of electrons (100000; 24 with --vis)\n"
                     "  --electron-energy-kev N     Electron kinetic energy (200; 50–1000)\n"
                     "  --beam-divergence-mrad N    Gaussian slope sigma per axis (0; 0–20)\n"
                     "  --divergence-grid-subdivisions N  Angular grid intervals per sigma (1; 1–4)\n"
                     "  --vis                       Open an OpenGL geometry and trajectory preview\n"
                     "  --seed N                    Positive random seed (75319)\n"
                     "  --film-thickness-nm N       Film thickness (5; 0.1–100)\n"
                     "  --detector-distance-mm N    Film center to detector (500; 1–1000000)\n"
                     "  --detector-width-mm N       Square detector side (80; 0.001–1000000)\n"
                     "  --zone-axis 001|110|111      Crystal direction normal to the film (001)\n"
                     "  --tilt-x-mrad N              Film rotation about lab X (0; -50–50)\n"
                     "  --tilt-y-mrad N              Film rotation about lab Y (0; -50–50)\n"
                     "  --g-max-inv-a N             Reciprocal basis cutoff in inverse angstroms (6; 1–8)\n"
                     "  --output PATH               DAT file (default in working directory for batch; opt-in with --vis)\n";
#ifdef GEANT4_CONSOLE_PHYSICS
        console_physics::Help(std::cout, true);
#endif
        return 0;
    }
    try {
        Run(ParseOptions(argc, argv));
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "au_single_crystal_diffraction: " << error.what() << '\n';
        return 1;
    }
}


#ifdef _WIN32
int wmain(int argc, wchar_t** wideArgv)
{
    std::vector<std::string> arguments;
    arguments.reserve(argc);
    for (int i = 0; i < argc; ++i) {
        arguments.push_back(std::filesystem::path(wideArgv[i]).u8string());
    }
    std::vector<char*> argv;
    argv.reserve(argc + 1);
    for (auto& argument : arguments) {
        argv.push_back(argument.data());
    }
    argv.push_back(nullptr);
    return RunMain(argc, argv.data());
}
#else
int main(int argc, char** argv)
{
    return RunMain(argc, argv);
}
#endif
