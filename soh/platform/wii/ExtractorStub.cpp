// En Wii no se extraen ROMs: oot.o2r / oot-mq.o2r se generan en la PC y se copian a la SD.
// soh/Extractor/Extract.cpp no se compila, pero OTRGlobals.cpp sigue nombrando estos metodos, asi que
// aqui estan sus versiones para Wii. Todas indican que no se pudo.
#include "soh/Extractor/Extract.h"

#include <spdlog/spdlog.h>

void Extractor::ShowErrorBox(const char* title, const char* text) {
    SPDLOG_ERROR("{}: {}", title, text);
}

bool Extractor::IsMasterQuest() const {
    return false;
}

bool Extractor::ManuallySearchForRomMatchingType(RomSearchMode searchMode) {
    return false;
}

void Extractor::SetSearchPath(const std::string& path) {
}

void Extractor::GetRoms(std::vector<std::string>& roms) {
}

bool Extractor::RunFileStandalone(std::string file) {
    return false;
}

bool Extractor::CallTorch(std::string installPath, std::string exportdir, std::atomic<size_t>* extractCount,
                          std::atomic<size_t>* totalExtract) {
    return false;
}
