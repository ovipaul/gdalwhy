# gdalwhy

[![CI](https://github.com/ovipaul/gdalwhy/actions/workflows/ci.yml/badge.svg)](https://github.com/ovipaul/gdalwhy/actions/workflows/ci.yml)

Finds out why your GDAL setup is broken.

Most GDAL errors come from pieces that do not match: several copies of GDAL or PROJ on one
machine, an environment variable left over from an old install, or a Python package built for a
different library version. `gdalwhy` lists what is installed, shows what is in use and says what
is wrong.

It does not link against GDAL, so it runs even when GDAL does not.

![gdalwhy reporting that PROJ_DATA points to a missing directory, then finding no problems once it is unset](docs/demo.svg)

The recording shows real output from a conda environment on macOS, with paths shortened.

## Breakages it explains

CI creates each of these and checks that `gdalwhy` reports it.

| What is broken | What `gdalwhy` reports | Suggested fix |
| --- | --- | --- |
| `PROJ_DATA` names a directory that does not exist | `PROJ_DATA points to <dir>, which does not exist.` | Unset it, or point it at the matching directory |
| `PROJ_DATA` selects a `proj.db` from an older PROJ | `... PROJ will reject the older database.` | Unset it, or point it at the matching directory |
| The GDAL Python package was built for another GDAL | `The GDAL Python package is 3.6.4 but it loads GDAL <version> from <path>.` | `pip install --force-reinstall` the matching `gdal` version |
| The bindings were built without NumPy, or against NumPy 1 | `osgeo.gdal_array cannot be imported with NumPy <version>: ...` | Rebuild the bindings against the installed NumPy |
| On Windows, an old `gdal.dll` causes `DLL load failed` | `<path> sits inside the osgeo package, so it is loaded in place of the GDAL the package was installed with.` | Move or delete the file, or reinstall the package |
| A format plugin is missing one of its libraries | `GDAL plugin <path> cannot be loaded: <error>` | Reinstall the package that provides the plugin |
| The driver for a file is not installed (`--file data.nc`) | `This GDAL has no netCDF driver, which data.nc needs.` | Install the package with that driver, such as `libgdal-netcdf` from conda-forge |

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
gdalwhy --pip
gdalwhy --fix
```

`--python` chooses which interpreter to check. `--path` adds a directory or installation prefix
to the search. `--file` explains why GDAL cannot open a file, and `--formats` lists the drivers
it has.

### Before installing with pip

`--pip` checks what `pip install gdal` needs when the package is missing or does not import: pip,
an interpreter the system does not manage, the GDAL development files, a C++ compiler and the
Python headers. When nothing is missing, it gives the command for the `gdal` version that matches
your library, and `--pip --fix` can run it. On Windows it points you to conda, because the `gdal`
package on PyPI has no ready-built version there.

### Applying fixes

`--fix` shows the steps for each problem it can repair and asks before running them. Anything other
than `y` skips the problem. It then checks again and reports what is left.

| Problem | What `--fix` does | When it is offered |
| --- | --- | --- |
| GDAL Python package built for another GDAL, or broken NumPy support | Rebuilds the `gdal` package with `pip` | In a virtual environment, or a conda environment without conda's own `gdal` package |
| Missing driver (with `--file`) | Installs the plugin package with `conda` | In a conda environment with GDAL from conda-forge |
| Plugin that cannot load | Reinstalls its package with `conda`, plus any dependency conda no longer has | In a conda environment with GDAL from conda-forge |
| Stray `gdal.dll` inside `osgeo` | Renames it to `gdal.dll.disabled` | Always |

Rebuilding with `pip` compiles the bindings, so it needs a C++ compiler and the GDAL headers.
Environment variables are not changed, because a program cannot change the shell that started it.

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
- It changes nothing unless you run it with `--fix` and answer `y`.

## Tests

```bash
ctest --test-dir build -C Release --output-on-failure
```

The tests need Python 3 to generate their `proj.db` files. CI runs them on Linux, macOS and
Windows, and runs `gdalwhy` against GDAL from Ubuntu packages and from conda-forge. It also breaks
setups in the ways listed above and checks that each `--fix` repairs them.

## License

MIT. See [LICENSE](https://github.com/ovipaul/gdalwhy/blob/main/LICENSE).
