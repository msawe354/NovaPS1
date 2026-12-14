#include "CDROMLoader.hpp"
#include <fstream>
#include <iostream>
#include <sstream>

namespace nova::ps1 {

CDROMLoader::CDROMLoader() {
}

uint32_t CDROMLoader::Read32LE(const uint8_t* data) const {
    return static_cast<uint32_t>(data[0])
         | (static_cast<uint32_t>(data[1]) << 8)
         | (static_cast<uint32_t>(data[2]) << 16)
         | (static_cast<uint32_t>(data[3]) << 24);
}

uint16_t CDROMLoader::Read16LE(const uint8_t* data) const {
    return static_cast<uint16_t>(data[0] | (data[1] << 8));
}

bool CDROMLoader::LoadISO(const std::string& path, std::vector<uint8_t>& outData) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        std::cerr << "[CDROMLoader] Cannot open ISO: " << path << std::endl;
        return false;
    }

    std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);

    outData.resize(static_cast<size_t>(size));
    file.read(reinterpret_cast<char*>(outData.data()), size);
    file.close();

    std::cout << "[CDROMLoader] ISO loaded: " << path << " (" << size << " bytes)" << std::endl;
    return true;
}

bool CDROMLoader::LoadBIN(const std::string& path, std::vector<uint8_t>& outData) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        std::cerr << "[CDROMLoader] Cannot open BIN: " << path << std::endl;
        return false;
    }

    std::streamsize size = file.tellg();
    if (size <= 0 || size % SECTOR_SIZE != 0) {
        std::cerr << "[CDROMLoader] BIN must contain complete 2352-byte sectors: " << path << std::endl;
        return false;
    }
    file.seekg(0, std::ios::beg);

    outData.resize(static_cast<size_t>(size));
    if (!file.read(reinterpret_cast<char*>(outData.data()), size)) {
        std::cerr << "[CDROMLoader] Failed to read BIN: " << path << std::endl;
        return false;
    }

    std::cout << "[CDROMLoader] BIN loaded: " << path << " (" << size << " bytes)" << std::endl;
    return true;
}

bool CDROMLoader::LoadCUE(const std::string& path, std::vector<uint8_t>& outData,
                          std::vector<Track>& tracks, uint32_t& leadOut) {
    std::ifstream cue(path);
    if (!cue.is_open()) {
        std::cerr << "[CDROMLoader] Cannot open CUE: " << path << std::endl;
        return false;
    }

    std::string line;
    std::string binPath;

    struct CueTrack {
        uint32_t fileSector = 0;
        uint32_t pregap = 0;
        bool audio = false;
        bool hasIndex = false;
    };
    std::vector<CueTrack> cueTracks;
    auto parseTime = [](const std::string& value, uint32_t& sectors) {
        std::istringstream time(value);
        unsigned minutes, seconds, frames;
        char first, second, extra;
        if (!(time >> minutes >> first >> seconds >> second >> frames) ||
            first != ':' || second != ':' || minutes > 99 || seconds >= 60 || frames >= 75 ||
            (time >> extra)) return false;
        sectors = (minutes * 60 + seconds) * 75 + frames;
        return true;
    };
    while (std::getline(cue, line)) {
        std::istringstream input(line);
        std::string keyword;
        input >> keyword;
        if (keyword == "FILE") {
            size_t first = line.find('"');
            size_t last = first == std::string::npos ? std::string::npos : line.find('"', first + 1);
            if (!binPath.empty() || first == std::string::npos || last == std::string::npos) {
                std::cerr << "[CDROMLoader] Only single-file CUE images with quoted filenames are supported" << std::endl;
                return false;
            }
            binPath = line.substr(first + 1, last - first - 1);
        } else if (keyword == "TRACK") {
            std::string track, mode;
            input >> track >> mode;
            unsigned number = 0;
            std::istringstream trackNumber(track);
            char extra;
            if (!(trackNumber >> number) || (trackNumber >> extra) ||
                number != cueTracks.size() + 1 || number > 99 ||
                (number == 1 ? mode != "MODE2/2352" : mode != "AUDIO")) {
                std::cerr << "[CDROMLoader] Unsupported or non-sequential CUE track" << std::endl;
                return false;
            }
            cueTracks.push_back(CueTrack{});
            cueTracks.back().audio = mode == "AUDIO";
        } else if (keyword == "PREGAP") {
            std::string value;
            input >> value;
            if (cueTracks.empty() || cueTracks.back().hasIndex ||
                cueTracks.back().pregap != 0 || !parseTime(value, cueTracks.back().pregap)) {
                std::cerr << "[CDROMLoader] Invalid CUE pregap" << std::endl;
                return false;
            }
        } else if (keyword == "INDEX") {
            std::string index, value;
            input >> index >> value;
            uint32_t sector = 0;
            if (cueTracks.empty() || !parseTime(value, sector) || (index != "00" && index != "01") ||
                (index == "01" && cueTracks.back().hasIndex)) {
                std::cerr << "[CDROMLoader] Invalid CUE index" << std::endl;
                return false;
            }
            if (index == "01") {
                cueTracks.back().fileSector = sector;
                cueTracks.back().hasIndex = true;
            }
        }
    }

    cue.close();

    if (binPath.empty() || cueTracks.empty()) {
        std::cerr << "[CDROMLoader] No supported data track found in CUE" << std::endl;
        return false;
    }

    bool absolute = binPath.size() >= 2 && binPath[1] == ':';
    absolute = absolute || (!binPath.empty() && (binPath[0] == '\\' || binPath[0] == '/'));
    size_t slash = path.find_last_of("/\\");
    std::string directory = slash == std::string::npos ? "" : path.substr(0, slash + 1);
    if (!LoadBIN(absolute ? binPath : directory + binPath, outData)) return false;
    uint32_t fileSectors = static_cast<uint32_t>(outData.size() / SECTOR_SIZE);
    uint32_t totalPregap = 0;
    std::vector<Track> parsed;
    for (size_t i = 0; i < cueTracks.size(); ++i) {
        const auto& track = cueTracks[i];
        if (!track.hasIndex || track.fileSector >= fileSectors ||
            (i == 0 && (track.fileSector != 0 || track.pregap != 0)) ||
            (i != 0 && track.fileSector <= cueTracks[i - 1].fileSector)) {
            std::cerr << "[CDROMLoader] Invalid or unsupported CUE track layout" << std::endl;
            return false;
        }
        totalPregap += track.pregap;
        parsed.push_back({track.fileSector + totalPregap, track.audio, track.pregap});
    }
    leadOut = fileSectors + totalPregap;
    tracks = std::move(parsed);
    return true;
}

}