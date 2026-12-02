#include "Simulation.hh"
#include "Beamline.hh"
#include "GoldOptics.hh"

#ifdef TUNGSTEN_AU_WITH_VIS
#include "Visualization.hh"
#endif

#include "G4Box.hh"

#ifdef GEANT4_CONSOLE_CAD
#include "CadMesh.hh"
#endif
#include "G4DecayPhysics.hh"
#include "G4Electron.hh"
#include "G4EmLivermorePhysics.hh"
#include "G4EmParameters.hh"
#include "G4Event.hh"
#include "G4Gamma.hh"
#include "G4LogicalVolume.hh"
#include "G4MTRunManager.hh"
#include "G4NistManager.hh"
#include "G4PVPlacement.hh"
#include "G4ParticleGun.hh"
#include "G4PhysicalConstants.hh"
#include "G4Run.hh"
#include "G4RunManager.hh"
#include "G4Step.hh"
#include "G4SystemOfUnits.hh"
#include "G4Track.hh"
#include "G4Tubs.hh"
#include "G4UserEventAction.hh"
#include "G4UserRunAction.hh"
#include "G4UserSteppingAction.hh"
#include "G4VModularPhysicsList.hh"
#include "G4VUserActionInitialization.hh"
#include "G4VUserDetectorConstruction.hh"
#include "G4VUserPrimaryGeneratorAction.hh"
#include "Randomize.hh"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace diffraction {
namespace {

constexpr G4double handoffThickness = 1.0 * um;
constexpr int defaultSpectrumBins = 2000;
constexpr double spectrumBinKeV = 0.1;

class Geometry final : public G4VUserDetectorConstruction {
public:
    explicit Geometry(const Options& options) : options_(options) {}

    G4VPhysicalVolume* Construct() override
    {
        auto* nist = G4NistManager::Instance();
        auto* vacuum = nist->FindOrBuildMaterial("G4_Galactic");
        auto* tungsten = nist->FindOrBuildMaterial("G4_W");
        auto* world = new G4LogicalVolume(new G4Box("World", 40 * mm, 40 * mm, 20 * mm),
                                          vacuum, "World");
        auto* worldPV = new G4PVPlacement(nullptr, {}, world, "World", nullptr, false, 0);

        auto* target = new G4LogicalVolume(
            new G4Tubs("W", 0, 1.0 * mm, 0.5 * options_.tungstenThicknessUm * um, 0, CLHEP::twopi),
            tungsten, "W");
        new G4PVPlacement(nullptr, {0, 0, kTargetFrontZ * mm + 0.5 * options_.tungstenThicknessUm * um},
                          target, "W", world, false, 0, true);

        auto* handoff = new G4LogicalVolume(
            new G4Box("Downstream", 35 * mm, 35 * mm, 0.5 * handoffThickness),
            vacuum, "Downstream");
        handoff_ = new G4PVPlacement(nullptr, {0, 0, options_.HandoffZMm() * mm + 0.5 * handoffThickness},
                                    handoff, "Downstream", world, false, 0, true);
#ifdef GEANT4_CONSOLE_CAD
        console_cad::Place(options_.cadMesh, world);
#endif
#ifdef GEANT4_CONSOLE_PHYSICS
        limits_.Apply(options_.physics, world);
#endif
        return worldPV;
    }

    const G4VPhysicalVolume* Handoff() const { return handoff_; }

private:
#ifdef GEANT4_CONSOLE_PHYSICS
    console_physics::GeometryLimits limits_;
#endif
    const Options& options_;
    G4VPhysicalVolume* handoff_ = nullptr;
};

class Physics final : public G4VModularPhysicsList {
public:
    explicit Physics(const Options& options)
    {
        SetVerboseLevel(0);
#ifdef GEANT4_CONSOLE_PHYSICS
        RegisterPhysics(console_physics::MakeEM(options.physics.model));
        RegisterPhysics(new G4DecayPhysics(0));
        if (options.physics.HasTrackingLimits()) {
            RegisterPhysics(new G4StepLimiterPhysics());
        }
        console_physics::ConfigureEM(options.physics, *this, true);
#else
        static_cast<void>(options);
        RegisterPhysics(new G4EmLivermorePhysics(0));
        RegisterPhysics(new G4DecayPhysics(0));
        auto* em = G4EmParameters::Instance();
        em->SetFluo(true);
        // G4EMLOW 8.0 EADL places W K-alpha1 at 59.483 keV. The Bearden
        // table uses the measured line at 59.31824 keV for crystal alignment.
        em->SetBeardenFluoDir(true);
        em->SetPixe(true);
        em->SetDeexcitationIgnoreCut(true);
        em->SetStepFunction(0.2, 2 * um);
        SetDefaultCutValue(0.1 * um);
#endif
    }
};

class Primary final : public G4VUserPrimaryGeneratorAction {
public:
    explicit Primary(const Options& options) : options_(options)
    {
        if (options_.mono) {
            gun_.SetParticleDefinition(G4Gamma::Gamma());
            gun_.SetParticleEnergy(options.monoEnergyKeV * keV);
        } else {
            gun_.SetParticleDefinition(G4Electron::Electron());
            gun_.SetParticleEnergy(options.electronEnergyKeV * keV);
        }
        gun_.SetParticleMomentumDirection({0, 0, 1});
    }

    void GeneratePrimaries(G4Event* event) override
    {
        const double radius = kBeamRadius * mm * std::sqrt(G4UniformRand());
        const double phi = CLHEP::twopi * G4UniformRand();
        const double z = options_.mono ? (options_.TargetBackZMm() + options_.HandoffZMm()) * 0.5 * mm : 0.0;
        gun_.SetParticlePosition({radius * std::cos(phi), radius * std::sin(phi), z});
        if (!options_.mono && options_.beamDivergenceMrad > 0) {
            const double sigma = options_.beamDivergenceMrad * milliradian;
            const double x = G4RandGauss::shoot(0, sigma);
            const double y = G4RandGauss::shoot(0, sigma);
            gun_.SetParticleMomentumDirection(G4ThreeVector(x, y, 1).unit());
        }
        gun_.GeneratePrimaryVertex(event);
    }

private:
    const Options& options_;
    G4ParticleGun gun_{1};
};

struct TaggedHit {
    G4int event;
    G4int track;
    DetectorHit hit;
    bool capillaryReflected = false;
};

struct SpectrumBin {
    std::uint64_t downstream = 0;
    double monochromated = 0;
    double diffracted = 0;
};

class ResultRun final : public G4Run {
public:
    explicit ResultRun(double energyKeV)
        : spectrum(std::max(defaultSpectrumBins, static_cast<int>(std::ceil(energyKeV / spectrumBinKeV)))) {}

    void Merge(const G4Run* run) override
    {
        const auto& worker = static_cast<const ResultRun&>(*run);
        downstream += worker.downstream;
        downstreamElectrons += worker.downstreamElectrons;
        afterAperture += worker.afterAperture;
        afterApertureInBand += worker.afterApertureInBand;
        capillaryDirect += worker.capillaryDirect;
        capillaryReflected += worker.capillaryReflected;
        capillaryReflectedWeight += worker.capillaryReflectedWeight;
        capillaryRadiusSquares += worker.capillaryRadiusSquares;
        capillaryAngleSquares += worker.capillaryAngleSquares;
        capillaryReflectedDiffraction += worker.capillaryReflectedDiffraction;
        for (std::size_t i = 0; i < spectrum.size(); ++i) {
            spectrum[i].downstream += worker.spectrum[i].downstream;
            spectrum[i].monochromated += worker.spectrum[i].monochromated;
            spectrum[i].diffracted += worker.spectrum[i].diffracted;
        }
        for (std::size_t family = 0; family < 2; ++family) {
            monochromated[family] += worker.monochromated[family];
            diffracted[family] += worker.diffracted[family];
        }
        diffractedEventSquares += worker.diffractedEventSquares;
        hitEvents += worker.hitEvents;
        hits.insert(hits.end(), worker.hits.begin(), worker.hits.end());
        G4Run::Merge(run);
    }

    std::vector<SpectrumBin> spectrum;
    std::uint64_t downstream = 0;
    std::uint64_t downstreamElectrons = 0;
    std::uint64_t afterAperture = 0;
    std::uint64_t afterApertureInBand = 0;
    std::uint64_t capillaryDirect = 0;
    std::uint64_t capillaryReflected = 0;
    double capillaryReflectedWeight = 0;
    double capillaryRadiusSquares = 0;
    double capillaryAngleSquares = 0;
    double capillaryReflectedDiffraction = 0;
    std::uint64_t hitEvents = 0;
    std::array<double, 2> monochromated{};
    std::array<double, 2> diffracted{};
    double diffractedEventSquares = 0;
    std::vector<TaggedHit> hits;
    std::vector<WhiteLaueRayPath> whitePaths;
};

bool StdoutIsTerminal()
{
#ifdef _WIN32
    return _isatty(_fileno(stdout)) != 0;
#else
    return isatty(STDOUT_FILENO) != 0;
#endif
}

std::string FormatDuration(long long seconds)
{
    std::ostringstream time;
    time << std::setfill('0') << std::setw(2) << (seconds / 3600) << ':'
         << std::setw(2) << (seconds / 60 % 60) << ':' << std::setw(2) << (seconds % 60);
    return time.str();
}

class RunProgress {
public:
    void Start(int total)
    {
        // Geant4 calls the master run action before starting the workers.
        total_ = total;
        completed_.store(0, std::memory_order_relaxed);
        checkEvery_ = std::clamp(total / 100, 1, 1000);
        previousWidth_ = 0;
        lastReport_ = started_ = Clock::now();
        Print(0, 0.0, false);
    }

    void CompleteEvent()
    {
        const int count = completed_.fetch_add(1, std::memory_order_relaxed) + 1;
        if (count % checkEvery_ != 0) {
            return;
        }
        const std::lock_guard<std::mutex> lock(reportMutex_);
        const auto now = Clock::now();
        const int done = completed_.load(std::memory_order_relaxed);
        if (done < total_ && now - lastReport_ >= interval_) {
            lastReport_ = now;
            Print(done, std::chrono::duration<double>(now - started_).count(), false);
        }
    }

    void Finish()
    {
        // In MT mode all workers have stopped before the master ends the run.
        const int done = completed_.load(std::memory_order_relaxed);
        Print(done, std::chrono::duration<double>(Clock::now() - started_).count(), true);
    }

private:
    using Clock = std::chrono::steady_clock;

    void Print(int done, double elapsed, bool final)
    {
        const auto percentTenths = total_ > 0 ? 1000LL * done / total_ : 0LL;
        std::ostringstream row;
        row << "Progress " << percentTenths / 10 << '.' << percentTenths % 10
            << "% (" << done << '/' << total_ << " events)"
            << " | elapsed " << FormatDuration(static_cast<long long>(elapsed));
        if (!final) {
            row << " | ETA ";
            if (done > 0) {
                const auto remaining = static_cast<long long>(std::ceil(elapsed * (total_ - done) / done));
                row << FormatDuration(remaining);
            } else {
                row << "--:--:--";
            }
        }

        const auto line = row.str();
        if (terminal_) {
            std::cout << '\r' << line;
            if (previousWidth_ > line.size()) {
                std::cout << std::string(previousWidth_ - line.size(), ' ');
            }
            previousWidth_ = line.size();
        } else {
            std::cout << line;
        }
        if (final || !terminal_ || done == 0) {
            std::cout << '\n';
        }
        std::cout << std::flush;
    }

    const bool terminal_ = StdoutIsTerminal();
    const std::chrono::seconds interval_{terminal_ ? 1 : 5};
    std::atomic<int> completed_{0};
    int total_ = 1;
    int checkEvery_ = 1;
    Clock::time_point started_;
    Clock::time_point lastReport_;
    std::mutex reportMutex_;
    std::size_t previousWidth_ = 0;
};

class RunAction final : public G4UserRunAction {
public:
    RunAction(RunProgress& progress, const Options& options)
        : progress_(progress), options_(options) {}

    G4Run* GenerateRun() override { return new ResultRun(options_.PrimaryEnergyKeV()); }

    void BeginOfRunAction(const G4Run* run) override
    {
        if (IsMaster()) {
            progress_.Start(run->GetNumberOfEventToBeProcessed());
        }
    }

    void EndOfRunAction(const G4Run* run) override
    {
        if (IsMaster()) {
            progress_.Finish();
            if (options_.visualize && options_.whiteLaue) {
                const auto& result = static_cast<const ResultRun&>(*run);
                std::cout << "White-Laue preview: " << result.whitePaths.size()
                          << " rays reached the Au film, " << result.hits.size()
                          << " weighted diffraction paths reached the detector." << std::endl;
            }
        }
    }

private:
    RunProgress& progress_;
    const Options& options_;
};

class Score final : public G4UserSteppingAction {
public:
    Score(const Geometry& geometry, const Beamline& beamline, const GoldOptics* gold,
          const WhiteLaueLayout& whiteLayout, const Options& options)
        : geometry_(geometry), beamline_(beamline), gold_(gold), whiteLayout_(whiteLayout),
          options_(options)
    {
    }

    void BeginEvent(const G4Event* event)
    {
        run_ = static_cast<ResultRun*>(G4RunManager::GetRunManager()->GetNonConstCurrentRun());
        event_ = event->GetEventID();
        eventWeight_ = 0;
    }

    void EndEvent()
    {
        if (eventWeight_ > 0) {
            ++run_->hitEvents;
            run_->diffractedEventSquares += eventWeight_ * eventWeight_;
        }
    }

    void UserSteppingAction(const G4Step* step) override
    {
        const auto* post = step->GetPostStepPoint();
        if (post->GetStepStatus() != fGeomBoundary || post->GetPhysicalVolume() != geometry_.Handoff()) {
            return;
        }

        auto* track = step->GetTrack();
        track->SetTrackStatus(fStopAndKill);
        if (post->GetMomentumDirection().z() <= 0) {
            return;
        }
        if (track->GetDefinition() != G4Gamma::Gamma()) {
            if (track->GetDefinition() == G4Electron::Electron()) {
                ++run_->downstreamElectrons;
            }
            return;
        }

        const double energy = post->GetKineticEnergy() / keV;
        const int lastBin = static_cast<int>(run_->spectrum.size()) - 1;
        const int bin = std::clamp(static_cast<int>(energy / spectrumBinKeV), 0, lastBin);
        ++run_->downstream;
        auto& spectrum = run_->spectrum[bin];
        ++spectrum.downstream;

        Ray ray{post->GetPosition() / mm, post->GetMomentumDirection(), energy, track->GetWeight()};
        WhiteLaueRayPath preview;
        const bool showWhitePaths = options_.visualize && options_.whiteLaue;
        if (showWhitePaths) {
            preview.handoff = ray.position;
        }
        bool capillaryReflected = false;
        if (whiteLayout_.capillary) {
            const auto transmitted = whiteLayout_.capillary->Trace(ray);
            if (!transmitted || transmitted->ray.weight <= 0) {
                return;
            }
            ray = transmitted->ray;
            capillaryReflected = transmitted->reflected;
            if (capillaryReflected) {
                if (showWhitePaths) {
                    preview.capillaryReflection = transmitted->reflectionPoint;
                }
                ++run_->capillaryReflected;
                run_->capillaryReflectedWeight += ray.weight;
                const double distance = (whiteLayout_.sampleZMm - ray.position.z()) / ray.direction.z();
                const auto focalPoint = ray.position + distance * ray.direction;
                const double angle = std::atan2(ray.direction.perp(), ray.direction.z());
                run_->capillaryRadiusSquares += ray.weight * focalPoint.perp2();
                run_->capillaryAngleSquares += ray.weight * angle * angle;
            } else {
                ++run_->capillaryDirect;
            }
        }
        if (whiteLayout_.HasAperture()) {
            if (!whiteLayout_.PassesAperture(ray)) {
                return;
            }
            ++run_->afterAperture;
            const double limit = std::min(options_.electronEnergyKeV, kGoldMaximumEnergyKeV);
            if (energy >= kGoldMinimumEnergyKeV && energy <= limit) {
                ++run_->afterApertureInBand;
            }
        }
        const auto trace = options_.whiteLaue ? gold_->TraceWhite(ray, showWhitePaths ? &preview : nullptr)
            : beamline_.Trace(ray, options_.azimuthSamples, gold_);
        if (preview.goldEntrance) {
            run_->whitePaths.push_back(std::move(preview));
        }
        for (std::size_t family = 0; family < 2; ++family) {
            const double weight = trace.monochromatorWeight[family];
            spectrum.monochromated += weight;
            run_->monochromated[family] += weight;
        }
        for (const auto& hit : trace.hits) {
            spectrum.diffracted += hit.weight;
            run_->diffracted[(hit.order - 1) / 2] += hit.weight;
            eventWeight_ += hit.weight;
            if (capillaryReflected) {
                run_->capillaryReflectedDiffraction += hit.weight;
            }
            run_->hits.push_back({event_, track->GetTrackID(), hit, capillaryReflected});
        }
    }

private:
    const Geometry& geometry_;
    const Beamline& beamline_;
    const GoldOptics* gold_;
    const WhiteLaueLayout& whiteLayout_;
    const Options& options_;
    ResultRun* run_ = nullptr;
    G4int event_ = 0;
    double eventWeight_ = 0;
};

class EventAction final : public G4UserEventAction {
public:
    EventAction(Score& score, RunProgress& progress) : score_(score), progress_(progress) {}
    void BeginOfEventAction(const G4Event* event) override { score_.BeginEvent(event); }

    void EndOfEventAction(const G4Event* event) override
    {
        score_.EndEvent();
        if (!event->IsAborted()) {
            progress_.CompleteEvent();
        }
    }

private:
    Score& score_;
    RunProgress& progress_;
};

class Actions final : public G4VUserActionInitialization {
public:
    Actions(const Options& options, const Geometry& geometry, const Beamline& beamline,
            const GoldOptics* gold, const WhiteLaueLayout& whiteLayout, RunProgress& progress)
        : options_(options), geometry_(geometry), beamline_(beamline), gold_(gold),
          whiteLayout_(whiteLayout), progress_(progress)
    {
    }

    void BuildForMaster() const override { SetUserAction(new RunAction(progress_, options_)); }

    void Build() const override
    {
        SetUserAction(new Primary(options_));
        SetUserAction(new RunAction(progress_, options_));
        auto* score = new Score(geometry_, beamline_, gold_, whiteLayout_, options_);
        SetUserAction(new EventAction(*score, progress_));
        SetUserAction(score);
    }

private:
    const Options& options_;
    const Geometry& geometry_;
    const Beamline& beamline_;
    const GoldOptics* gold_;
    const WhiteLaueLayout& whiteLayout_;
    RunProgress& progress_;
};

namespace fs = std::filesystem;

constexpr char hitsFile[] = "detector_hits.dat";
constexpr char patternFile[] = "diffraction_pattern.dat";
constexpr char spectrumFile[] = "spectrum.dat";
constexpr char summaryFile[] = "summary.dat";
constexpr std::array resultNames{hitsFile, patternFile, spectrumFile, summaryFile};
constexpr std::array scanNames{"rotation_scan.dat"};
constexpr std::array whiteNames{"laue_hits.dat", "laue_pattern.dat", "laue_summary.dat"};

void PrepareOutput(const fs::path& output)
{
    fs::create_directories(fs::absolute(output));
}

class ResultFiles {
public:
    explicit ResultFiles(const fs::path& directory)
        : directory_(fs::absolute(directory)), staging_(directory_ / ".tungsten_au-write")
    {
        if (!fs::create_directory(staging_)) {
            throw std::runtime_error("Output staging directory already exists: " + staging_.u8string());
        }
    }

    ResultFiles(const ResultFiles&) = delete;
    ResultFiles& operator=(const ResultFiles&) = delete;

    ~ResultFiles()
    {
        if (!keepForRecovery_) {
            std::error_code error;
            fs::remove_all(staging_, error);
        }
    }

    const fs::path& Staging() const { return staging_; }

    template <std::size_t N>
    void Publish(const std::array<const char*, N>& names)
    {
        struct File {
            fs::path fresh;
            fs::path target;
            fs::path previous;
            bool hadPrevious = false;
        };
        std::array<File, N> files;
        const auto backup = staging_ / "previous";
        fs::create_directory(backup);

        for (std::size_t i = 0; i < files.size(); ++i) {
            const char* name = names[i];
            auto& file = files[i];
            file.fresh = staging_ / name;
            file.target = directory_ / name;
            file.previous = backup / name;
            const auto status = fs::symlink_status(file.target);
            file.hadPrevious = fs::exists(status);
            if (file.hadPrevious) {
                if (!fs::is_regular_file(status)) {
                    throw std::runtime_error("Result path is not a regular file: " + file.target.u8string());
                }
                fs::copy_file(file.target, file.previous);
            }
        }

        // All files have been written and closed. Publish the summary last.
        std::size_t published = 0;
        try {
            for (const auto& file : files) {
                fs::rename(file.fresh, file.target);
                ++published;
            }
        } catch (const fs::filesystem_error& failure) {
            while (published != 0) {
                const auto& file = files[--published];
                std::error_code error;
                if (file.hadPrevious) {
                    fs::rename(file.previous, file.target, error);
                } else {
                    fs::remove(file.target, error);
                }
                keepForRecovery_ = keepForRecovery_ || bool(error);
            }
            if (keepForRecovery_) {
                throw std::runtime_error(std::string(failure.what())
                                         + "; recovery files kept in " + staging_.u8string());
            }
            throw;
        }
    }

private:
    fs::path directory_;
    fs::path staging_;
    bool keepForRecovery_ = false;
};

template <std::size_t N>
void CopyToShared(const fs::path& source, const fs::path& destination,
                  const std::array<const char*, N>& names)
{
    PrepareOutput(destination);
    if (fs::equivalent(source, destination)) {
        return;
    }

    ResultFiles shared(destination);
    for (const char* name : names) {
        fs::copy_file(source / name, shared.Staging() / name);
    }
    shared.Publish(names);
}

std::ofstream Open(const std::filesystem::path& directory, const char* filename)
{
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(directory / filename);
    out << std::setprecision(12);
    return out;
}

template <std::size_t N>
void MirrorOutput(const Options& options, const std::array<const char*, N>& names)
{
    if (options.sharedOutput.empty()) {
        return;
    }
    try {
        CopyToShared(options.output, options.sharedOutput, names);
    } catch (const std::exception& error) {
        throw std::runtime_error("Local DAT saved to " + fs::absolute(options.output).u8string()
            + ", but the shared copy failed: " + error.what());
    }
    std::cout << "Shared DAT ready in " << fs::absolute(options.sharedOutput) << '\n';
}

void WriteCollimatorSummary(std::ostream& output, const Options& options, const char* prefix = "")
{
    output << prefix << "collimator_shape " << (options.collimatorDiameterMm ? "circular" : "rectangular") << '\n'
           << prefix << "collimator_z_mm " << options.CollimatorZMm() << '\n'
           << prefix << "collimator_from_W_mm " << options.CollimatorZMm() - options.TargetBackZMm() << '\n';
    if (options.collimatorDiameterMm) {
        output << prefix << "collimator_diameter_mm " << *options.collimatorDiameterMm << '\n';
    } else {
        output << prefix << "collimator_width_mm " << 2 * kSlitHalfWidth << '\n'
               << prefix << "collimator_height_mm " << 2 * kSlitHalfHeight << '\n';
    }
}

void Save(const Options& options, const Beamline& beamline, const ResultRun& run, int threads)
{
    ResultFiles files(options.output);
    const int events = run.GetNumberOfEvent();
    const double inverseEvents = 1.0 / events;
    std::vector<std::array<double, 2>> pixels(kPixelsX * kPixelsY);
    {
        auto hits = Open(files.Staging(), hitsFile);
        hits << "# event_id track_id order x_mm y_mm energy_keV scatter_angle_deg photon_weight\n";
        for (const auto& entry : run.hits) {
            const auto& hit = entry.hit;
            hits << entry.event << ' ' << entry.track << ' ' << hit.order << ' '
                 << hit.xMm << ' ' << hit.yMm << ' ' << hit.energyKeV << ' '
                 << hit.angleDeg << ' ' << hit.weight << '\n';
            const int i = std::min(kPixelsX - 1, static_cast<int>((hit.xMm - kDetectorMinX) / kPixelPitch));
            const int j = std::min(kPixelsY - 1, static_cast<int>((hit.yMm - kDetectorMinY) / kPixelPitch));
            pixels[j * kPixelsX + i][(hit.order - 1) / 2] += hit.weight;
        }
        hits.close();
    }
    {
        auto image = Open(files.Staging(), patternFile);
        image << "# x_mm y_mm Au111_photons_per_primary Au333_photons_per_primary\n"
              << "# Dense raster. x is measured from the direct beam axis.\n";
        for (int j = 0; j < kPixelsY; ++j) {
            const double y = kDetectorMinY + (j + 0.5) * kPixelPitch;
            for (int i = 0; i < kPixelsX; ++i) {
                const double x = kDetectorMinX + (i + 0.5) * kPixelPitch;
                const auto& bin = pixels[j * kPixelsX + i];
                image << x << ' ' << y << ' ' << bin[0] * inverseEvents
                      << ' ' << bin[1] * inverseEvents << '\n';
            }
            image << '\n';
        }
        image.close();
    }
    {
        auto spectrum = Open(files.Staging(), spectrumFile);
        spectrum << "# energy_keV downstream_photons_per_primary "
                    "after_Si_photons_per_primary after_Au_on_detector_photons_per_primary\n";
        for (std::size_t i = 0; i < run.spectrum.size(); ++i) {
            const auto& bin = run.spectrum[i];
            spectrum << (i + 0.5) * spectrumBinKeV << ' ' << bin.downstream * inverseEvents
                     << ' ' << bin.monochromated * inverseEvents << ' '
                     << bin.diffracted * inverseEvents << '\n';
        }
        spectrum.close();
    }

    const double combined = run.diffracted[0] + run.diffracted[1];
    const double centeredSquares = std::max(0.0,
        run.diffractedEventSquares - combined * combined * inverseEvents);
    const double standardError = events > 1
        ? std::sqrt(centeredSquares / (static_cast<double>(events) * (events - 1))) : 0.0;

    const auto designRay = beamline.GetReferencePath();
    auto summary = Open(files.Staging(), summaryFile);
    summary << "# key value\n"
            << "mode " << (options.mono ? "mono" : "tungsten") << '\n'
            << "threads " << threads << '\n'
            << "primaries " << events << '\n'
            << "seed " << options.seed << '\n'
            << "azimuth_samples " << options.azimuthSamples << '\n'
            << "primary_energy_keV " << options.PrimaryEnergyKeV() << '\n'
            << "tungsten_fluorescence_library Bearden\n"
            << "beam_diameter_um " << 2000 * kBeamRadius << '\n'
            << "beam_divergence_mrad " << options.beamDivergenceMrad << '\n'
            << "W_thickness_um " << options.tungstenThicknessUm << '\n'
            << "W_front_z_mm " << kTargetFrontZ << '\n'
            << "W_back_z_mm " << options.TargetBackZMm() << '\n'
            << "monochromator_design_energy_keV " << kLineKeV << '\n'
            << "Si1_z_mm " << kFirstSiZ << '\n'
            << "Si2_z_mm " << kSecondSiZ << '\n'
            << "Si_incidence_deg " << beamline.GetSiliconAngleRad() / deg << '\n'
            << "direct_beam_offset_mm " << beamline.GetBeamOffsetMm() << '\n'
            << "Au_geometry symmetric_Laue\n"
            << "Au_gap_um " << (options.GoldZMm() - options.TargetBackZMm()) * 1000.0 << '\n'
            << "Au_z_mm " << options.GoldZMm() << '\n'
            << "Au_reference_exit_z_mm " << designRay.goldExit.z() << '\n'
            << "Au_surface_angle_from_beam_normal_deg " << beamline.GetGoldAngleRad() / deg << '\n'
            << "detector_distance_from_Au_mm " << options.detectorDistanceMm << '\n'
            << "Au_thickness_nm " << options.goldThicknessNm << '\n'
            << "Au_incidence_deg " << beamline.GetGoldAngleRad() / deg << '\n'
            << "detector_z_mm " << beamline.GetDetectorZMm() << '\n'
            << "pixel_pitch_mm " << kPixelPitch << '\n'
            << "expected_111_spot_x_mm " << designRay.detector.x() - beamline.GetBeamOffsetMm() << '\n'
            << "downstream_photons " << run.downstream << '\n'
            << "events_contributing_to_detector " << run.hitEvents << '\n'
            << "weighted_detector_rows " << run.hits.size() << '\n'
            << "after_Si111_photons_per_primary " << run.monochromated[0] * inverseEvents << '\n'
            << "after_Si333_photons_per_primary " << run.monochromated[1] * inverseEvents << '\n'
            << "Au111_photons_per_primary " << run.diffracted[0] * inverseEvents << '\n'
            << "Au333_photons_per_primary " << run.diffracted[1] * inverseEvents << '\n'
            << "detector_photons_per_primary " << combined * inverseEvents << '\n'
            << "detector_mc_standard_error_per_primary " << standardError << '\n';
    WriteCollimatorSummary(summary, options);
    summary.close();
    files.Publish(resultNames);

    std::cout << "Wrote " << run.hits.size() << " weighted detector rows to "
              << fs::absolute(options.output).u8string() << std::endl;
    MirrorOutput(options, resultNames);
}

void SaveWhite(const Options& options, const WhiteLaueLayout& layout, const ResultRun& run,
               int threads)
{
    ResultFiles files(options.output);
    const double normalization = 1.0 / run.GetNumberOfEvent();
    std::vector<double> pixels(kWhitePixels * kWhitePixels);
    auto hitOutput = Open(files.Staging(), whiteNames[0]);
    hitOutput << "# event_id track_id h k l x_mm y_mm energy_keV scatter_angle_deg photon_weight";
    if (layout.capillary) {
        hitOutput << " capillary_reflected";
    }
    hitOutput << '\n';
    for (const auto& entry : run.hits) {
        const auto& hit = entry.hit;
        const auto& hkl = hit.hkl;
        hitOutput << entry.event << ' ' << entry.track << ' '
                  << hkl[0] << ' ' << hkl[1] << ' ' << hkl[2] << ' '
                  << hit.xMm << ' ' << hit.yMm << ' ' << hit.energyKeV << ' '
                  << hit.angleDeg << ' ' << hit.weight;
        if (layout.capillary) {
            hitOutput << ' ' << static_cast<int>(entry.capillaryReflected);
        }
        hitOutput << '\n';
        const int i = std::min(kWhitePixels - 1,
            static_cast<int>((hit.xMm + kWhiteDetectorHalfWidthMm) / kWhitePixelMm));
        const int j = std::min(kWhitePixels - 1,
            static_cast<int>((hit.yMm + kWhiteDetectorHalfWidthMm) / kWhitePixelMm));
        pixels[j * kWhitePixels + i] += hit.weight;
    }
    hitOutput.close();

    auto pattern = Open(files.Staging(), whiteNames[1]);
    pattern << "# x_mm y_mm diffracted_photons_per_electron_per_pixel\n";
    for (int j = 0; j < kWhitePixels; ++j) {
        const double y = -kWhiteDetectorHalfWidthMm + (j + 0.5) * kWhitePixelMm;
        for (int i = 0; i < kWhitePixels; ++i) {
            const double x = -kWhiteDetectorHalfWidthMm + (i + 0.5) * kWhitePixelMm;
            pattern << x << ' ' << y << ' ' << pixels[j * kWhitePixels + i] * normalization << '\n';
        }
    }
    pattern.close();

    const double value = run.diffracted[0] * normalization;
    const int events = run.GetNumberOfEvent();
    const double standardError = events > 1 ? std::sqrt(std::max(0.0,
        run.diffractedEventSquares / events - value * value) / (events - 1)) : 0.0;
    const double sampleZ = layout.sampleZMm;
    auto summary = Open(files.Staging(), whiteNames[2]);
    summary << "# key value\n"
            << "mode white-laue\n"
            << "threads " << threads << '\n'
            << "primaries " << events << '\n'
            << "seed " << options.seed << '\n'
            << "primary_energy_keV " << options.electronEnergyKeV << '\n'
            << "beam_divergence_mrad " << options.beamDivergenceMrad << '\n'
            << "W_thickness_um " << options.tungstenThicknessUm << '\n'
            << "W_front_z_mm " << kTargetFrontZ << '\n'
            << "W_back_z_mm " << options.TargetBackZMm() << '\n'
            << "handoff_z_mm " << options.HandoffZMm() << '\n'
            << "aperture_enabled " << static_cast<int>(layout.HasAperture()) << '\n';
    if (layout.HasAperture()) {
        summary << "aperture_z_mm " << layout.apertureZMm << '\n'
                << "aperture_diameter_mm " << layout.apertureDiameterMm << '\n'
                << "aperture_to_Au_mm " << options.laueApertureToAuMm << '\n'
                << "after_aperture_photons " << run.afterAperture << '\n'
                << "after_aperture_photons_in_diffraction_band " << run.afterApertureInBand << '\n';
    }
    if (layout.capillary) {
        const auto& capillary = *layout.capillary;
        summary << "capillary_inlet_z_mm " << capillary.InletZMm() << '\n'
                << "capillary_outlet_z_mm " << capillary.OutletZMm() << '\n'
                << "capillary_focus_z_mm " << capillary.FocusZMm() << '\n'
                << "capillary_semi_minor_mm " << capillary.SemiMinorMm() << '\n'
                << "capillary_inlet_diameter_mm " << 2 * capillary.BoreRadiusMm(capillary.InletZMm()) << '\n'
                << "capillary_outlet_diameter_mm " << 2 * capillary.BoreRadiusMm(capillary.OutletZMm()) << '\n'
                << "capillary_direct_rays " << run.capillaryDirect << '\n'
                << "capillary_reflected_rays " << run.capillaryReflected << '\n'
                << "capillary_reflected_photons_per_electron "
                << run.capillaryReflectedWeight * normalization << '\n'
                << "capillary_reflected_diffracted_photons_per_electron "
                << run.capillaryReflectedDiffraction * normalization << '\n';
        if (run.capillaryReflectedWeight > 0) {
            summary << "capillary_reflected_focal_rms_radius_um "
                    << 1000 * std::sqrt(run.capillaryRadiusSquares / run.capillaryReflectedWeight) << '\n'
                    << "capillary_reflected_rms_axial_angle_mrad "
                    << 1000 * std::sqrt(run.capillaryAngleSquares / run.capillaryReflectedWeight) << '\n';
        }
    }
    summary << "Au_gap_um " << (sampleZ - options.TargetBackZMm()) * 1000.0 << '\n'
            << "Au_entrance_z_mm " << sampleZ << '\n'
            << "Au_thickness_nm " << options.goldThicknessNm << '\n'
            << "Au_crystal_tilt_x_deg " << options.laueTiltXDeg << '\n'
            << "Au_crystal_tilt_y_deg " << options.laueTiltYDeg << '\n'
            << "Au_max_abs_hkl " << options.laueMaxIndex << '\n'
            << "diffraction_min_keV " << kGoldMinimumEnergyKeV << '\n'
            << "diffraction_max_keV " << std::min(options.electronEnergyKeV, kGoldMaximumEnergyKeV) << '\n'
            << "detector_distance_from_Au_mm " << options.detectorDistanceMm << '\n'
            << "detector_z_mm " << layout.DetectorZMm() << '\n'
            << "pixel_pitch_mm " << kWhitePixelMm << '\n'
            << "downstream_photons " << run.downstream << '\n'
            << "downstream_electrons " << run.downstreamElectrons << '\n'
            << "events_contributing_to_detector " << run.hitEvents << '\n'
            << "weighted_detector_rows " << run.hits.size() << '\n'
            << "diffracted_photons_per_electron " << value << '\n'
            << "detector_mc_standard_error_per_electron " << standardError << '\n';
    summary.close();

    files.Publish(whiteNames);
    std::cout << "Wrote " << run.hits.size() << " white-Laue detector rows to "
              << fs::absolute(options.output).u8string() << std::endl;
    MirrorOutput(options, whiteNames);
}

void WriteScanExposure(std::ostream& out, const ResultRun& run, std::size_t index,
                       double rotationDeg, double sampleTiltDeg)
{
    struct Bin {
        double total = 0;
        double family111 = 0;
        double si333 = 0;
    };
    std::array<Bin, kArcBins> bins{};
    for (const auto& entry : run.hits) {
        const auto& hit = entry.hit;
        const int column = std::min(kArcBins - 1,
            static_cast<int>((hit.detectorAngleDeg - kArcMinDeg) / kArcBinDeg));
        auto& bin = bins[column];
        bin.total += hit.weight;
        if (std::abs(hit.hkl[0]) == 1 && std::abs(hit.hkl[1]) == 1 && std::abs(hit.hkl[2]) == 1) {
            bin.family111 += hit.weight;
        }
        if (hit.order == 3) {
            bin.si333 += hit.weight;
        }
    }
    const double normalization = 1.0 / run.GetNumberOfEvent();
    for (int i = 0; i < kArcBins; ++i) {
        const double center = kArcMinDeg + (i + 0.5) * kArcBinDeg;
        const auto& bin = bins[i];
        out << index << ' ' << rotationDeg << ' ' << sampleTiltDeg << ' ' << center << ' '
            << bin.total << ' ' << bin.total * normalization << ' '
            << bin.family111 * normalization << ' ' << bin.si333 * normalization << '\n';
    }
}

}

void RunSimulation(const Options& options)
{
#ifndef TUNGSTEN_AU_WITH_VIS
    if (options.visualize) {
        throw std::runtime_error("Visualization was disabled at build time (TUNGSTEN_AU_WITH_VIS=OFF)");
    }
#endif

    if (!options.visualize) {
        PrepareOutput(options.output);
    }

    CLHEP::HepRandom::setTheSeed(options.seed);
    const Beamline beamline(options);
    const bool scanning = !options.scanAnglesDeg.empty();
    const WhiteLaueLayout whiteLayout(options);
    std::unique_ptr<GoldOptics> gold;
    if (options.whiteLaue) {
        gold = std::make_unique<GoldOptics>(options,
            G4ThreeVector(0, 0, whiteLayout.sampleZMm), options.laueMaxIndex,
            options.laueTiltXDeg * deg, options.laueTiltYDeg * deg);
    } else if (scanning) {
        gold = std::make_unique<GoldOptics>(options,
                                           beamline.GetReferencePath().gold, 4);
    }
    RunProgress progress;
    std::unique_ptr<G4RunManager> manager;
    int threads = 1;
    if (options.visualize) {
        manager = std::make_unique<G4RunManager>();
    } else {
        auto batch = std::make_unique<G4MTRunManager>();
        batch->SetNumberOfThreads(options.threads);
        G4MTRunManager::SetSeedOncePerCommunication(0);
        threads = batch->GetNumberOfThreads();
        manager = std::move(batch);
    }

    manager->SetPrintProgress(0);
    auto* geometry = new Geometry(options);
    manager->SetUserInitialization(geometry);
    manager->SetUserInitialization(new Physics(options));
    manager->SetUserInitialization(new Actions(options, *geometry, beamline, gold.get(), whiteLayout, progress));
    manager->Initialize();
#ifdef GEANT4_CONSOLE_PHYSICS
    console_physics::Report(options.physics, true);
#endif

    const auto expose = [&]() -> const ResultRun& {
        std::cout << "Running " << options.events << " primaries with " << threads
                  << (threads == 1 ? " Geant4 thread" : " Geant4 threads") << std::endl;
        manager->BeamOn(options.events);
        const auto* result = static_cast<const ResultRun*>(manager->GetCurrentRun());
        if (!result || result->GetNumberOfEvent() != options.events) {
            throw std::runtime_error("Geant4 did not complete all requested events");
        }
        return *result;
    };

    if (scanning && !options.visualize) {
        ResultFiles files(options.output);
        auto output = Open(files.Staging(), scanNames[0]);
        output << "# mode " << (options.mono ? "mono" : "tungsten") << '\n'
               << "# primaries_per_exposure " << options.events << '\n'
               << "# threads " << threads << '\n'
               << "# seed " << options.seed << '\n'
               << "# Au_thickness_nm " << options.goldThicknessNm << '\n'
               << "# primary_energy_keV " << options.PrimaryEnergyKeV() << '\n'
               << "# beam_divergence_mrad " << options.beamDivergenceMrad << '\n'
               << "# W_thickness_um " << options.tungstenThicknessUm << '\n'
               << "# Au_z_mm " << options.GoldZMm() << '\n'
               << "# detector_radius_mm " << options.detectorDistanceMm << '\n'
               << "# detector_half_height_mm " << kArcHalfHeightMm << '\n';
        WriteCollimatorSummary(output, options, "# ");
        output << "# exposure_index rotation_deg sample_tilt_deg detector_2theta_deg "
               << "weighted_photons_per_exposure photons_per_primary "
               << "Au111_family_photons_per_primary Si333_channel_photons_per_primary\n";
        for (std::size_t i = 0; i < options.scanAnglesDeg.size(); ++i) {
            const double rotation = options.scanAnglesDeg[i];
            const double angle = beamline.GetGoldAngleRad() + rotation * deg;
            std::cout << "Exposure " << i + 1 << '/' << options.scanAnglesDeg.size()
                      << " | sample rotation " << rotation << " deg" << std::endl;
            gold->SetRotation(angle);
            WriteScanExposure(output, expose(), i + 1, rotation, angle / deg);
        }
        output.close();
        files.Publish(scanNames);
        std::cout << "Wrote " << fs::absolute(options.output / scanNames[0]).u8string() << std::endl;
        MirrorOutput(options, scanNames);
        return;
    }

    const auto run = [&] {
        if (options.visualize && !options.output.empty()) {
            PrepareOutput(options.output);
        }
        const auto& result = expose();
        if (options.output.empty()) {
            return;
        }
        if (options.whiteLaue) {
            SaveWhite(options, whiteLayout, result, threads);
        } else {
            Save(options, beamline, result, threads);
        }
    };
#ifdef TUNGSTEN_AU_WITH_VIS
    if (options.visualize) {
        if (scanning) {
            const auto nearest = std::min_element(options.scanAnglesDeg.begin(), options.scanAnglesDeg.end(),
                [](double first, double second) { return std::abs(first) < std::abs(second); });
            const double tilt = beamline.GetGoldAngleRad() + *nearest * deg;
            gold->SetRotation(tilt);
            std::cout << "Static rotation geometry: sample rotation " << *nearest
                      << " deg, Au film normal tilt " << tilt / deg << " deg." << std::endl;
        }
        const auto whitePaths = [&]() -> const std::vector<WhiteLaueRayPath>& {
            static const std::vector<WhiteLaueRayPath> empty;
            const auto* result = static_cast<const ResultRun*>(manager->GetCurrentRun());
            return result ? result->whitePaths : empty;
        };
        OpenViewer(beamline, run, whiteLayout, whitePaths, scanning ? gold.get() : nullptr);
        return;
    }
#endif

    run();
}

}
