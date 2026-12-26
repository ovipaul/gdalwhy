# gdalwhy

Finds out why your GDAL setup is broken.

Most GDAL errors come from pieces that do not match: several copies of GDAL or PROJ on one
machine, an environment variable left over from an old install, or a Python package built for a
different library version. `gdalwhy` lists what is installed, shows what is in use and says what
is wrong.

It does not link against GDAL, so it runs even when GDAL does not.

## Download

Ready-built programs for Linux (x86_64), macOS (Intel and Apple silicon) and Windows (x86_64) are
on the [releases page](https://github.com/ovipaul/gdalwhy/releases/latest). Unpack the archive and
run `gdalwhy`.

The programs are not code-signed. On macOS, remove the quarantine flag before the first run:

```bash
xattr -d com.apple.quarantine gdalwhy
```

On Windows, if SmartScreen blocks the program, choose **More info**, then **Run anyway**.

## Build

You need CMake 3.16 or newer and a C++17 compiler.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

The program is `build/gdalwhy` (`build\Release\gdalwhy.exe` with Visual Studio).

## Use

```bash
gdalwhy
gdalwhy --python /path/to/env/bin/python
gdalwhy --path /opt/gdal
gdalwhy --file data.nc
gdalwhy --formats
```

`--python` chooses which interpreter to check. `--path` adds a directory or installation prefix
to the search. `--file` explains why GDAL cannot open a file, and `--formats` lists the drivers
it has.

Output from a conda environment with `PROJ_DATA` set to a directory that does not exist
(paths shortened):

```text
GDAL libraries
  3.12.3  ~/envs/geo/lib/libgdal.38.3.12.3.dylib  [loaded by Python]

PROJ libraries
  9.7.1  ~/envs/geo/lib/libproj.25.9.7.1.dylib  [loaded by Python]

...

ERROR: PROJ_DATA points to /nope, which does not exist.
  Fix: Unset PROJ_DATA, or point it at the matching directory.
```

The exit status is 0 when there are no errors, 1 when there are, and 2 for bad arguments.

## What it checks

- Every GDAL and PROJ library in the usual places, on the search paths and in Python wheels,
  with the version each one reports
- Which libraries `osgeo`, `rasterio`, `fiona`, `pyogrio` and `pyproj` load
- Modules that fail to import, and for loader errors such as `DLL load failed`, which GDAL copy
  is getting in the way
- `osgeo.gdal_array` failing because the bindings were built without NumPy or against another
  major version
- A GDAL Python package that does not match the GDAL library it loads
- `GDAL_DATA`, `GDAL_DRIVER_PATH`, `PROJ_DATA` and `PROJ_LIB` pointing to the wrong place
- A `proj.db` older than the one that ships with the PROJ library in use
- Several versions on your search paths
- GDAL plugins that are installed but cannot be loaded
- With `--file`, whether GDAL has a driver for the file and what it reports when opening it

## Limits

- It only finds libraries in the places above. Use `--path` for anything else.
- Loading a library to ask its version runs that library's startup code. Each one is loaded in a
  separate process, so a crash does not stop the report.
- The driver and plugin checks need `osgeo` in the interpreter being checked.
- `--file` recognizes formats by file extension.
- It suggests fixes but never changes your system.

## Tests

```bash
ctest --test-dir build -C Release --output-on-failure
```

The tests need Python 3 to generate their `proj.db` files. CI also runs `gdalwhy` against GDAL from
Ubuntu packages and, on Windows, from conda-forge, and against an older GDAL Python package built
with a newer system library. It also breaks NumPy support in two ways and confirms that the
suggested fix repairs it, and it removes and breaks a real format plugin. On Windows it causes a `DLL load failed` error with
an older `gdal.dll`.

## License

MIT. See [LICENSE](https://github.com/ovipaul/gdalwhy/blob/main/LICENSE).
