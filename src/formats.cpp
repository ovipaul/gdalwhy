#include "formats.hpp"

#include <cctype>
#include <map>

namespace gdalwhy {

namespace {

Format plugin(const std::string& name, const std::vector<std::string>& drivers,
              const std::string& package) {
    return {name, drivers,
            "With conda: conda install -c conda-forge " + package +
                ". Otherwise install a GDAL build that includes this driver.",
            package};
}

const std::string builtIn =
    "This driver is normally built in. Install a complete GDAL build.";

}

std::optional<Format> formatFor(const std::filesystem::path& file) {
    static const std::map<std::string, Format> formats = {
        {".nc", plugin("netCDF", {"netCDF"}, "libgdal-netcdf")},
        {".h5", plugin("HDF5", {"HDF5"}, "libgdal-hdf5")},
        {".hdf5", plugin("HDF5", {"HDF5"}, "libgdal-hdf5")},
        {".hdf", plugin("HDF4", {"HDF4"}, "libgdal-hdf4")},
        {".jp2", plugin("JPEG 2000", {"JP2OpenJPEG", "JP2KAK", "JP2ECW", "JP2MrSID"}, "libgdal-jp2openjpeg")},
        {".pdf", plugin("PDF", {"PDF"}, "libgdal-pdf")},
        {".parquet", plugin("Parquet", {"Parquet"}, "libgdal-arrow-parquet")},
        {".fits", plugin("FITS", {"FITS"}, "libgdal-fits")},
        {".kea", plugin("KEA", {"KEA"}, "libgdal-kea")},
        {".xls", plugin("Excel XLS", {"XLS"}, "libgdal-xls")},
        {".grib", plugin("GRIB", {"GRIB"}, "libgdal-grib")},
        {".grb", plugin("GRIB", {"GRIB"}, "libgdal-grib")},
        {".grib2", plugin("GRIB", {"GRIB"}, "libgdal-grib")},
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
