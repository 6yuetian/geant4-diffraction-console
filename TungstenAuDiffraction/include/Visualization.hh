#pragma once

#include <functional>
#include <vector>

namespace diffraction {

class Beamline;
class GoldOptics;
struct WhiteLaueLayout;
struct WhiteLaueRayPath;

void OpenViewer(const Beamline& beamline, const std::function<void()>& runPreview,
                const WhiteLaueLayout& whiteLayout,
                const std::function<const std::vector<WhiteLaueRayPath>&()>& whitePaths,
                const GoldOptics* scanGold);

}
