# Baywatch build tasks
# Needs: Docker, just (https://just.systems), uv (https://docs.astral.sh/uv/) for flashing.
#
#   just build                  # firmware, in the ESP-IDF Docker image
#   just test                   # host unit tests (GoogleTest; needs cmake + a C++ compiler)
#   just flash /dev/cu.usbserial-XXXX    # flash from the host with esptool
#   just monitor /dev/cu.usbserial-XXXX  # serial log
#   just go /dev/cu.usbserial-XXXX       # build + flash + monitor
#
# Baywatch Desk (apps/desk, a second ESP32; docs/desk.md):
#   just desk-build                      # default "lite" preset: BLE + web page
#   just desk-build oled                 # add presets (apps/desk/presets/*.conf)
#   just desk-build-matter               # Matter over Wi-Fi (esp-matter image)
#   just desk-flash /dev/cu.usbserial-XXXX [presets...]
#   just desk-monitor /dev/cu.usbserial-XXXX [presets...]
#   just desk-ota baywatch-desk.local [presets...]   # update over Wi-Fi
#   DESK_PROFILE=1 just desk-ota ...   # also time every step (Perfetto trace)
#
# Docker Desktop on macOS cannot pass USB devices into containers, so flashing
# and the monitor run on the host. Wi-Fi credentials go in sdkconfig.local
# (git-ignored); see sdkconfig.local.example.

set shell := ["sh", "-cu"]

idf_image := "espressif/idf:v5.3.2"
project_dir := justfile_directory()
defaults := if path_exists(project_dir / "sdkconfig.local") == "true" { "sdkconfig.defaults;sdkconfig.local" } else { "sdkconfig.defaults" }
# Desk: ESP-IDF v5.5.5 (what esp-matter release/v1.5 recommends) for both
# variants; the Matter image is pinned by digest (esp-matter 669d4a9).
desk_image := "espressif/idf:v5.5.5"
matter_image := "espressif/esp-matter@sha256:754b91c1b985793d58f2f750c73ed664180546c5ca9ee783ee3b0560552e169b"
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

# Web page maker: just ui build | test | layout | random | shots (apps/tools/ui_maker/README.md)
ui *args:
    uv run -q apps/tools/ui_maker/ui_maker.py {{args}}

# Remove build output (forces a full rebuild)
clean:
    rm -rf build build-host build-model docs/_build

# ------------------------------------------------------------ Baywatch Desk

# Build the desk firmware; presets: oled, matter (see apps/desk/presets/)
desk-build *presets:
    #!/usr/bin/env sh
    set -eu
    cd "{{project_dir}}/apps/desk"
    defaults="sdkconfig.defaults"; dir="build"; image="{{desk_image}}"; extra=""; docker_opts=""
    for p in {{presets}}; do
      case "$p" in
        matter) defaults="$defaults;sdkconfig.matter"; image="{{matter_image}}"; extra="-D DESK_MATTER=1"
                # the Matter C++ build needs ~1 GB per job: 4 jobs fit an 8 GB Docker VM
                docker_opts="--cpuset-cpus=0-3" ;;
        *) [ -f "presets/$p.conf" ] || { echo "unknown preset '$p' (apps/desk/presets/)"; exit 1; }
           defaults="$defaults;presets/$p.conf" ;;
      esac
      dir="$dir-$p"
    done
    # Wi-Fi: the desk's own sdkconfig.local, else the camera's (decision 0008)
    if [ -f sdkconfig.local ]; then defaults="$defaults;sdkconfig.local";
    elif [ -f ../../sdkconfig.local ]; then defaults="$defaults;../../sdkconfig.local"; fi
    # Matter owns Wi-Fi: hand it the same credentials as its default station
    # config, in a git-ignored file in the build directory
    case "$defaults" in *sdkconfig.matter*)
      mkdir -p "$dir"; : > "$dir/wifi.matter.new"
      for f in sdkconfig.local ../../sdkconfig.local; do
        [ -f "$f" ] || continue
        sed -nE -e 's/^CONFIG_(BAYWATCH|DESK)_STA_SSID=/CONFIG_DEFAULT_WIFI_SSID=/p' \
               -e 's/^CONFIG_(BAYWATCH|DESK)_STA_PASSWORD=/CONFIG_DEFAULT_WIFI_PASSWORD=/p' "$f" >> "$dir/wifi.matter.new"
        break
      done
      # only replace it when it changed, so it does not look newer every time
      if cmp -s "$dir/wifi.matter.new" "$dir/wifi.matter.conf"; then rm "$dir/wifi.matter.new";
      else mv "$dir/wifi.matter.new" "$dir/wifi.matter.conf"; fi
      defaults="$defaults;$dir/wifi.matter.conf" ;;
    esac
    # ESP-IDF keeps values from an existing sdkconfig: start it again when a
    # defaults or preset file changed, so the change is not silently ignored
    if [ -f "$dir/sdkconfig" ]; then
      old_ifs=$IFS; IFS=';'
      for f in $defaults; do
        if [ -f "$f" ] && [ "$f" -nt "$dir/sdkconfig" ]; then
          echo "$f changed: regenerating $dir/sdkconfig"; rm -f "$dir/sdkconfig"; break
        fi
      done
      IFS=$old_ifs
    fi
    # one build per build directory: two at once corrupt each other's files
    mkdir -p "$dir"
    if ! mkdir "$dir/.lock" 2>/dev/null; then
      echo "another build is using $dir (remove $dir/.lock if none is running)"; exit 1
    fi
    trap 'rmdir "$dir/.lock" 2>/dev/null' EXIT INT TERM
    echo "desk build: $dir ($defaults)"
    # HOME (component and pip caches) in the build directory on the host,
    # not in the Docker VM's disk
    mkdir -p "$dir/.home"
    # ccache (tools/ccache, cache in apps/desk/.ccache on the host): a changed
    # setting rewrites sdkconfig.h and touches nearly every file; ccache
    # recompiles only what really changed, Matter SDK included
    # DESK_PROFILE=1: CMake profiler on the configure step, always
    # reconfigure, and a Perfetto trace + summary at the end
    # (tools/build-trace.py -> $dir/build-trace.json)
    toolpath=/project/apps/desk/tools/ccache; actions=build; trace=""
    if [ "${DESK_PROFILE:-}" = 1 ]; then
      toolpath="/project/apps/desk/tools/profile:$toolpath"; actions="reconfigure build"
      trace="/project/apps/desk/$dir/cmake-trace.json"; : > "$dir/phases.txt"
    fi
    now() { python3 -c 'import time; print(time.time())'; }
    t_start=$(now)
    docker run --rm -i $docker_opts -v "{{project_dir}}:/project" -w /project/apps/desk -u $(id -u):$(id -g) \
      -e HOME="/project/apps/desk/$dir/.home" -e DESK_CMAKE_TRACE="$trace" \
      -e CCACHE_DIR=/project/apps/desk/.ccache -e CCACHE_BASEDIR=/project -e CCACHE_MAXSIZE=6G \
      "$image" sh -c 'PATH='"$toolpath"':$PATH exec idf.py "$@"' idf.py \
      -C /project/apps/desk -B "/project/apps/desk/$dir" -D SDKCONFIG="/project/apps/desk/$dir/sdkconfig" -D SDKCONFIG_DEFAULTS="$defaults" $extra $actions
    if [ "${DESK_PROFILE:-}" = 1 ]; then
      echo "build $t_start $(now)" >> "$dir/phases.txt"
      python3 tools/build-trace.py "$dir" "$dir/phases.txt"
    fi

# Build, then update the desk hub over Wi-Fi (no USB). Same presets as
# desk-build: just desk-ota baywatch-desk.local matter led
desk-ota host *presets:
    #!/usr/bin/env sh
    set -eu
    just desk-build {{presets}}
    cd "{{project_dir}}/apps/desk"
    dir="build"; for p in {{presets}}; do dir="$dir-$p"; done
    pw=""
    for f in sdkconfig.local ../../sdkconfig.local; do
      [ -f "$f" ] && pw=$(sed -n 's/^CONFIG_DESK_OTA_PASSWORD="\(.*\)"/\1/p' "$f") && [ -n "$pw" ] && break
    done
    [ -n "$pw" ] || { echo "set CONFIG_DESK_OTA_PASSWORD in sdkconfig.local"; exit 1; }
    ip=$(python3 -c 'import socket,sys; print(socket.gethostbyname(sys.argv[1]))' "{{host}}")
    # password in a header file in the git-ignored build dir, not on the command line
    hdr="$dir/.ota-header"; umask 077; printf 'X-OTA-Password: %s\n' "$pw" > "$hdr"
    trap 'rm -f "$hdr"' EXIT
    echo "uploading $dir/baywatch-desk.bin to {{host}} ($ip)..."
    t_up=$(python3 -c 'import time; print(time.time())')
    send() { curl -sS --fail-with-body -m 300 -H "@$1" -H "Content-Type: application/octet-stream" \
                  --data-binary "@$2" "http://$ip/update"; }
    if ! send "$hdr" "$dir/baywatch-desk.bin"; then
      # macOS Local Network privacy can block the terminal: try from Docker
      echo; echo "direct upload failed; retrying from a Docker container"
      docker run --rm -v "$PWD/$dir:/b:ro" curlimages/curl:latest -sS --fail-with-body -m 300 \
        -H @/b/.ota-header -H "Content-Type: application/octet-stream" \
        --data-binary @/b/baywatch-desk.bin "http://$ip/update"
    fi
    if [ "${DESK_PROFILE:-}" = 1 ]; then
      echo "upload $t_up $(python3 -c 'import time; print(time.time())')" >> "$dir/phases.txt"
      echo; python3 tools/build-trace.py "$dir" "$dir/phases.txt" | sed -n '/Outer phases/,/^$/p'
    fi
    echo; echo "rebooting; check http://{{host}}/status (firmware.slot) in ~20 s"

# Build the Matter variant (needs the ~7 GB esp-matter image)
desk-build-matter: (desk-build "matter")

# Flash the desk firmware from the host (same presets as desk-build)
desk-flash port *presets:
    #!/usr/bin/env sh
    set -eu
    dir="build"; for p in {{presets}}; do dir="$dir-$p"; done
    cd "{{project_dir}}/apps/desk/$dir" && uvx esptool --chip esp32 -p {{port}} -b 460800 write-flash "@flash_args"

# Desk serial log (Ctrl-] to quit)
desk-monitor port *presets:
    #!/usr/bin/env sh
    set -eu
    dir="build"; for p in {{presets}}; do dir="$dir-$p"; done
    uvx --from esp-idf-monitor python -m esp_idf_monitor -p {{port}} "{{project_dir}}/apps/desk/$dir/baywatch-desk.elf"

# Remove desk build output
desk-clean:
    rm -rf apps/desk/build apps/desk/build-* apps/desk/sdkconfig
