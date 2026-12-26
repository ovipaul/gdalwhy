#include "library.hpp"

#include <iostream>
#include <regex>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace gdalwhy {

namespace {

// Layout of PJ_INFO from proj.h.
struct ProjInfo {
    int major;
    int minor;
    int patch;
    const char* release;
    const char* version;
    const char* searchpath;
    const char* const* paths;
    std::size_t pathCount;
};

#ifdef _WIN32
using GdalVersionInfo = const char*(__stdcall*)(const char*);
#else
using GdalVersionInfo = const char* (*)(const char*);
#endif

}

std::optional<Kind> classifyLibrary(const std::string& fileName) {
    // The optional hex suffix is added by auditwheel and delvewheel to bundled libraries.
#if defined(_WIN32)
    static const std::regex gdal(R"(gdal[0-9]*(-[0-9a-f]{8,})?\.dll)", std::regex::icase);
    static const std::regex proj(R"(proj(_[0-9]+)*(-[0-9a-f]{8,})?\.dll)", std::regex::icase);
#elif defined(__APPLE__)
    static const std::regex gdal(R"(libgdal(\.[0-9]+)*\.dylib)");
    static const std::regex proj(R"(libproj(\.[0-9]+)*\.dylib)");
#else
    static const std::regex gdal(R"(libgdal(-[0-9a-f]{8,})?\.so(\.[0-9]+)*)");
    static const std::regex proj(R"(libproj(-[0-9a-f]{8,})?\.so(\.[0-9]+)*)");
#endif
    if (std::regex_match(fileName, gdal)) {
        return Kind::Gdal;
    }
    if (std::regex_match(fileName, proj)) {
        return Kind::Proj;
    }
    return std::nullopt;
}

const char* kindName(Kind kind) {
    return kind == Kind::Gdal ? "gdal" : "proj";
}

int probeLibrary(Kind kind, const std::filesystem::path& file) {
    const char* symbol = kind == Kind::Gdal ? "GDALVersionInfo" : "proj_info";

#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS);
    HMODULE handle = LoadLibraryExW(
        file.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (handle == nullptr) {
        std::cout << "error=Windows error " << GetLastError() << " while loading\n";
        return 1;
    }
    void* address = reinterpret_cast<void*>(GetProcAddress(handle, symbol));
#else
    void* handle = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        const char* message = dlerror();
        std::cout << "error=" << (message != nullptr ? message : "could not load") << "\n";
        return 1;
    }
    void* address = dlsym(handle, symbol);
#endif
    if (address == nullptr) {
        std::cout << "error=missing symbol " << symbol << "\n";
        return 1;
    }

    if (kind == Kind::Gdal) {
        auto versionInfo = reinterpret_cast<GdalVersionInfo>(address);
        std::cout << "version=" << versionInfo("RELEASE_NAME") << "\n";
    } else {
        auto info = reinterpret_cast<ProjInfo (*)()>(address)();
        std::cout << "version=" << info.major << "." << info.minor << "." << info.patch << "\n";
    }
    return 0;
}

}
