// PGMutagenWrapper without the .NET bridge, for test builds that never load plugins

#include "PGMutagenWrapper.hpp"

#include <stdexcept>

namespace {
[[noreturn]] void unavailable() { throw std::logic_error("PGMutagen is not built on this platform"); }
}

void PGMutagenWrapper::libInitialize(const int& /*gameType*/,
                                     const std::wstring& /*exePath*/,
                                     const std::wstring& /*dataPath*/,
                                     const std::vector<std::wstring>& /*loadOrder*/,
                                     const unsigned& /*lang*/)
{
    unavailable();
}
void PGMutagenWrapper::libPopulateObjs(const std::filesystem::path& /*existingModPath*/) { unavailable(); }
void PGMutagenWrapper::libResetPatchingState() { unavailable(); }
void PGMutagenWrapper::libFinalize(const std::filesystem::path& /*outputPath*/,
                                   int /*esmMode*/)
{
    unavailable();
}
void PGMutagenWrapper::libSaveStockRecords(const std::filesystem::path& /*filePath*/) { unavailable(); }
std::vector<PGMutagenWrapper::ModelUse> PGMutagenWrapper::libGetModelUses(const std::wstring& /*modelPath*/)
{
    unavailable();
}
void PGMutagenWrapper::libSetModelUses(const std::vector<ModelUse>& /*modelUses*/) { unavailable(); }
void PGMutagenWrapper::libSetObjectBounds(const std::vector<ObjectBoundsUpdate>& /*updates*/) { unavailable(); }
bool PGMutagenWrapper::libHasModifiedRecords() { unavailable(); }
