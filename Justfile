# Baywatch build tasks
# Needs: Docker, just (https://just.systems), uv (https://docs.astral.sh/uv/) for flashing.
#
#   just build                  # firmware, in the ESP-IDF Docker image
#   just test                   # host unit tests (GoogleTest; needs cmake + a C++ compiler)
#   just flash /dev/cu.usbserial-XXXX    # flash from the host with esptool
#   just monitor /dev/cu.usbserial-XXXX  # serial log
#   just go /dev/cu.usbserial-XXXX       # build + flash + monitor
#
# Docker Desktop on macOS cannot pass USB devices into containers, so flashing
# and the monitor run on the host. Wi-Fi credentials go in sdkconfig.local
# (git-ignored); see sdkconfig.local.example.

set shell := ["sh", "-cu"]

idf_image := "espressif/idf:v5.3.2"
project_dir := justfile_directory()
defaults := if path_exists(project_dir / "sdkconfig.local") == "true" { "sdkconfig.defaults;sdkconfig.local" } else { "sdkconfig.defaults" }
idf := "docker run --rm -i -v \"" + project_dir + ":/project\" -w /project -u $(id -u):$(id -g) -e HOME=/tmp " + idf_image

default:
    @just --list

# Pull the ESP-IDF image and check Docker is up
check:
    docker info > /dev/null
    docker pull {{idf_image}}

# Build the firmware (incremental)
build:
    {{idf}} idf.py -D SDKCONFIG_DEFAULTS="{{defaults}}" build

# Build for PSRAM boards (M5Camera A/B) into build-psram/
build-psram:
    {{idf}} idf.py -B build-psram -D SDKCONFIG=build-psram/sdkconfig -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;ci/sdkconfig.psram" build

# Firmware size report
size:
    {{idf}} idf.py size

# Open menuconfig in the container
menuconfig:
    docker run --rm -it -v "{{project_dir}}:/project" -w /project -u $(id -u):$(id -g) -e HOME=/tmp {{idf_image}} idf.py menuconfig

# Host unit tests (motion detector, pin maps)
test:
    cmake -S tests/host -B build-host
    cmake --build build-host
    ctest --test-dir build-host --output-on-failure

# Flash from the host (esptool via uv)
flash port:
    cd build && uvx esptool --chip esp32 -p {{port}} -b 460800 write-flash "@flash_args"

# Serial monitor with backtrace decoding (Ctrl-] to quit)
monitor port:
    uvx --from esp-idf-monitor python -m esp_idf_monitor -p {{port}} build/baywatch.elf

# Build, flash and watch the log
go port: build (flash port) (monitor port)

# Check the SysML v2 model and redraw docs/model/svg (needs Java 21+ and Graphviz)
model:
    uv run --no-project --python 3.15 --with-requirements docs/model/requirements.txt python docs/model/render.py

# Build the docs (Sphinx, Python 3.15, warnings are errors) into docs/_build/html
docs:
    uv run --no-project --python 3.15 --with-requirements docs/requirements.txt sphinx-build -W --keep-going -b html docs docs/_build/html

# Build the docs and serve them on http://localhost:8000
docs-serve: docs
    uv run --no-project --python 3.15 python -m http.server 8000 -d docs/_build/html

# Web page maker: just ui build | test | shots (apps/tools/ui_maker/README.md)
ui *args:
    uv run -q apps/tools/ui_maker/ui_maker.py {{args}}

# Remove build output (forces a full rebuild)
clean:
    rm -rf build build-host build-model docs/_build
