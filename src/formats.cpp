#include "formats.hpp"

#include <cctype>
#include <map>

namespace gdalwhy {

namespace {

std::string plugin(const std::string& package) {
    return "With conda: conda install -c conda-forge " + package +
           ". Otherwise install a GDAL build that includes this driver.";
}

const std::string builtIn =
    "This driver is normally built in. Install a complete GDAL build.";

}

std::optional<Format> formatFor(const std::filesystem::path& file) {
    static const std::map<std::string, Format> formats = {
        {".nc", {"netCDF", {"netCDF"}, plugin("libgdal-netcdf")}},
        {".h5", {"HDF5", {"HDF5"}, plugin("libgdal-hdf5")}},
        {".hdf5", {"HDF5", {"HDF5"}, plugin("libgdal-hdf5")}},
        {".hdf", {"HDF4", {"HDF4"}, plugin("libgdal-hdf4")}},
        {".jp2", {"JPEG 2000", {"JP2OpenJPEG", "JP2KAK", "JP2ECW", "JP2MrSID"},
                  plugin("libgdal-jp2openjpeg")}},
        {".pdf", {"PDF", {"PDF"}, plugin("libgdal-pdf")}},
        {".parquet", {"Parquet", {"Parquet"}, plugin("libgdal-arrow-parquet")}},
        {".fits", {"FITS", {"FITS"}, plugin("libgdal-fits")}},
        {".kea", {"KEA", {"KEA"}, plugin("libgdal-kea")}},
        {".xls", {"Excel XLS", {"XLS"}, plugin("libgdal-xls")}},
        {".grib", {"GRIB", {"GRIB"}, plugin("libgdal-grib")}},
        {".grb", {"GRIB", {"GRIB"}, plugin("libgdal-grib")}},
        {".grib2", {"GRIB", {"GRIB"}, plugin("libgdal-grib")}},
        {".ecw", {"ECW", {"ECW"},
                  "ECW needs a GDAL build made with the proprietary ERDAS ECW SDK."}},
        {".sid", {"MrSID", {"MrSID"},
                  "MrSID needs a GDAL build made with the proprietary MrSID SDK."}},
        {".tif", {"GeoTIFF", {"GTiff"}, builtIn}},
        {".tiff", {"GeoTIFF", {"GTiff"}, builtIn}},
        {".shp", {"Shapefile", {"ESRI Shapefile"}, builtIn}},
        {".gpkg", {"GeoPackage", {"GPKG"}, builtIn}},
        {".geojson", {"GeoJSON", {"GeoJSON"}, builtIn}},
    };

    std::string extension = file.extension().string();
    for (char& c : extension) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    const auto found = formats.find(extension);
    if (found == formats.end()) {
        return std::nullopt;
    }
    return found->second;
}

}
