# SPDX-License-Identifier: GPL-2.0-only
#
# Toontown-Rewritten-NX (unofficial) - one entry point for every build and test.
# Console and guest builds run in containers (docker/); see CLAUDE.md.

SHELL       := /bin/bash
.SHELLFLAGS := -eu -o pipefail -c
ROOT        := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
DOCKER      ?= docker
PYTHON      ?= python3.12
CI          ?=

# Image tags follow the Dockerfile's git blob id, so editing a Dockerfile
# builds a new image instead of reusing a stale one.
image_tag = $(shell git -C $(ROOT) hash-object docker/$(1)/Dockerfile | cut -c1-12)
DEVKIT_IMAGE := toontown-rewritten-nx/ounce-devkit:$(call image_tag,ounce-devkit)
BENCH_IMAGE  := toontown-rewritten-nx/bench-arm64:$(call image_tag,bench-arm64)
REF_IMAGE    := toontown-rewritten-nx/ref-amd64:$(call image_tag,ref-amd64)
# On top of the devkit: its tag follows both Dockerfiles.
LKLNX_IMAGE  := toontown-rewritten-nx/lkl-nx:$(call image_tag,lkl-nx)-$(call image_tag,ounce-devkit)
# On top of the bench: qemu-user, for the nx1-like mode (ADR 0032).
NX1_IMAGE    := toontown-rewritten-nx/bench-nx1:$(call image_tag,bench-nx1)-$(call image_tag,bench-arm64)

# Run as the invoking user so build output is not owned by root on Linux.
DOCKER_RUN = $(DOCKER) run --rm --user "$$(id -u):$$(id -g)" -v "$(ROOT):/work" -w /work

HELLO_DIR := tests/toolchain/hello

.PHONY: help doctor hooks reference images image-devkit image-bench image-ref \
        hello probe nro nro1 nros check-a57 bench test test-nx2like test-nx1like image-bench-nx1 \
        rootfs deploy logs logserver \
        guardrails lint clean venv fetch-game box64-bench recon-static recon-run human-run ref-services \
        rootfs-lock fixture fake-api-console deploy-python \
        adapter-console deploy-adapter gui-mac gui-mac-run gui-golden gui-console deploy-gui \
        box64-gx x86-tests box64-perf box64-verify box64-console deploy-box64 deploy-display frames deploy-play deploy-jitlimit bench-play shim-coverage

help:
	@echo "make doctor        check this machine (CI=1 for the CI variant)"
	@echo "make hooks         install the guard-rail pre-commit hook"
	@echo "make hello         build build/hello.nro in the devkit container"
	@echo "make probe         build build/probe.nro and build/probe-memory.nro (Phase 1)"
	@echo "make deploy        upload to the console (IP=.. PORT=.., or tools/console.local; SWITCH=1 for a Switch 1)"
	@echo "make logs          pull the app folder's logs into build/console-logs/ (IP=.. PORT=.., SWITCH=1 for a Switch 1)"
	@echo "make logserver     print the log the console streams to this Mac"
	@echo "make test          unit tests and launcher contract suite (macOS tier)"
	@echo "make fetch-game    download TTR's Linux files into ref/game (asks TTR's CDN)"
	@echo "make recon-static  ELF facts about ref/game into build/recon"
	@echo "make box64-bench   stock Box64 for the arm64 bench"
	@echo "make recon-run     TTREngine under Box64 + Xvfb, no login (RUN=name)"
	@echo "make lint          shellcheck and Python compile checks"
	@echo "make guardrails    game-file / launcher-pin / secret checks over the tree"
	@echo "make images        build all three containers"
	@echo "make reference     clone read-only upstream sources into third_party/reference"
	@echo "make gui-mac       the login UI on the Mac: build, render every screen (build/gui-mac/png)"
	@echo "make gui-mac-run   the login UI in a window against the real adapter and the fake API"
	@echo "make bench-play    the Phase 9 rehearsal: the real login and game on the bench, the game in a browser"
	@echo "make gui-golden    accept the rendered screens as host/gui/golden/ (after a deliberate change)"
	@echo "make box64-gx      Box64 for gx: v0.4.4 + box64/patches, recompiler on staged JIT (box64/build/)"
	@echo "make x86-tests     the x86-64 test programs (tests/guest/x86_64) in docker/ref-amd64"
	@echo "make box64-perf    the benchmark: native, stock Box64, ours on Linux and on gx (docs/perf/box64.md)"
	@echo "make box64-verify  the recompiler against the interpreter, and the ten-minute thread stress (Phase 10)"
	@echo "make nro           the Switch 2 NRO (kaiHEN): build/nx2/Toontown-Rewritten-NX2.nro and rootfs.ext4"
	@echo "make nro1          the Switch 1 NRO (Atmosphere): build/nx/..., checked for A57 instructions (ADR 0032)"
	@echo "make nros          both"
	@echo "make test-nx1like  the bench suites as the Switch 1: Cortex-A57 under qemu-user, its memory, 3 cores"
	@echo "make bench | test-nx2like | rootfs  (later phases)"

doctor:
	@tools/doctor.sh $(if $(CI),--ci,)

hooks:
	git -C $(ROOT) config core.hooksPath .githooks
	@echo "pre-commit hook installed (.githooks/pre-commit)"

reference:
	tools/fetch-reference.sh

# --- containers ---------------------------------------------------------------
images: image-devkit image-bench image-ref

image-devkit:
	@$(DOCKER) image inspect $(DEVKIT_IMAGE) >/dev/null 2>&1 || \
	  $(DOCKER) build -t $(DEVKIT_IMAGE) docker/ounce-devkit

image-bench:
	@$(DOCKER) image inspect $(BENCH_IMAGE) >/dev/null 2>&1 || \
	  $(DOCKER) build --platform linux/arm64 -t $(BENCH_IMAGE) docker/bench-arm64

image-bench-nx1: image-bench
	@$(DOCKER) image inspect $(NX1_IMAGE) >/dev/null 2>&1 || \
	  $(DOCKER) build --platform linux/arm64 --build-arg BASE=$(BENCH_IMAGE) -t $(NX1_IMAGE) docker/bench-nx1

image-ref:
	@$(DOCKER) image inspect $(REF_IMAGE) >/dev/null 2>&1 || \
	  $(DOCKER) build --platform linux/amd64 -t $(REF_IMAGE) docker/ref-amd64

# --- builds -------------------------------------------------------------------
hello: image-devkit
	@$(DOCKER_RUN) $(DEVKIT_IMAGE) test -f $(HELLO_DIR)/Makefile || \
	  { echo "hello: $(ROOT) is not visible in the container; share it with the container VM (docs/dev-setup-macos.md)" >&2; exit 1; }
	$(DOCKER_RUN) -w /work/$(HELLO_DIR) $(DEVKIT_IMAGE) make
	@mkdir -p build
	cp $(HELLO_DIR)/hello.nro build/hello.nro
	@xxd -s 0x10 -l 16 build/hello.nro
	@[ "$$(dd if=build/hello.nro bs=1 skip=16 count=4 2>/dev/null)" = NRO0 ] || \
	  { echo "hello: build/hello.nro has no NRO0 magic at 0x10" >&2; exit 1; }
	@echo "hello: build/hello.nro OK"

# Phase 1 hardware probe (host/probe/): two variants from one source.
# The commit is compiled in (no build date: same commit, same bytes); a
# clean build each time, so the objects never carry an older commit.
PROBE_DIR := host/probe
PROBE_COMMIT = $(shell git -C $(ROOT) describe --always --dirty=-dirty --abbrev=12 --match=NeVeR)
probe: image-devkit
	$(DOCKER_RUN) -w /work/$(PROBE_DIR) $(DEVKIT_IMAGE) \
	  sh -c 'make clean >/dev/null && make COMMIT=$(PROBE_COMMIT) && \
	         make VARIANT=memory clean >/dev/null && make VARIANT=memory COMMIT=$(PROBE_COMMIT)'
	@mkdir -p build
	cp $(PROBE_DIR)/probe.nro $(PROBE_DIR)/probe-memory.nro build/
	@for f in build/probe.nro build/probe-memory.nro; do \
	  [ "$$(dd if=$$f bs=1 skip=16 count=4 2>/dev/null)" = NRO0 ] || \
	    { echo "probe: $$f has no NRO0 magic at 0x10" >&2; exit 1; }; \
	  echo "probe: $$f OK ($$(wc -c <$$f | tr -d ' ') bytes)"; done

# --- the console (Phase 1): FTP to the console (Sphaira), under the app's folder only (NX2 on a Switch 2, NX on a Switch 1) ---
# IP and PORT (default 21) override tools/console.local. Uploading is
# outward-facing: only when the console's owner asked for it.
deploy:
	CONSOLE_IP="$(IP)" CONSOLE_PORT="$(PORT)" SWITCH="$(SWITCH)" tools/deploy.sh $(FILES)

logs:
	CONSOLE_IP="$(IP)" CONSOLE_PORT="$(PORT)" SWITCH="$(SWITCH)" tools/pull-logs.sh

logserver:
	python3 tools/logserver.py --out build/console-logs/stream.log

# --- Phase 4 on the console (docs/hardware/phase-04-checklist.md) --------------
# 1. `make fake-api-console` in one terminal: the fake TTR API on this Mac's
#    network address (ADVERTISE, default the Wi-Fi's), port 28780 and 28781,
#    writing the guest's config, CA and fixture into build/console-stage/.
#    TTR_LIVE=1 lets the console's run make its one request to TTR (rule 5).
# 2. `make deploy-python` in another: the NRO, the root and those files.
# Both only when the console's owner asked for the run (uploads are theirs).
CONSOLE_STAGE := build/console-stage
ADVERTISE ?= $(shell ipconfig getifaddr en0 2>/dev/null)
fake-api-console: venv fixture
	@[ -n "$(ADVERTISE)" ] || { echo "fake-api-console: no address; ADVERTISE=<this Mac's IP>" >&2; exit 1; }
	$(VENV)/bin/python -m tools.fake_ttr_api.guest --data $(CONSOLE_STAGE)/data --cache $(CONSOLE_STAGE)/cache \
	  --advertise $(ADVERTISE) --bind 0.0.0.0 --port 28780 --fixture build/fixtures/nx2-fixture.bz2 \
	  $(if $(TTR_LIVE),--live)

deploy-python:
	@[ -e $(CONSOLE_STAGE)/data/nx2-test/config.json ] || \
	  { echo "deploy-python: start make fake-api-console first" >&2; exit 1; }
	$(MAKE) deploy FILES="build/nx2/Toontown-Rewritten-NX2.nro build/nx2/rootfs.ext4 \
	  $(CONSOLE_STAGE)/data/nx2-test/config.json:data/nx2-test/config.json \
	  $(CONSOLE_STAGE)/data/nx2-test/ca.pem:data/nx2-test/ca.pem \
	  $(CONSOLE_STAGE)/cache/nx2-fixture.bz2:cache/nx2-fixture.bz2"

# --- Phase 5 on the console (docs/hardware/phase-05-checklist.md) --------------
# 1. `make adapter-console` in one terminal: the fake TTR API on this Mac with
#    the 200 MB fixture (made once, build/fixtures/), writing the guest's
#    redirect, CA and flow script into build/console-stage-05/data/nx2-test/.
# 2. `make deploy-adapter` in another: the NRO, the root and those files.
# Both only when the console's owner asked for the run (uploads are theirs).
CONSOLE_STAGE5 := build/console-stage-05
adapter-console: venv
	@[ -n "$(ADVERTISE)" ] || { echo "adapter-console: no address; ADVERTISE=<this Mac's IP>" >&2; exit 1; }
	$(VENV)/bin/python tools/drive.py serve --advertise $(ADVERTISE) --bind 0.0.0.0 --port 28790 \
	  --stage $(CONSOLE_STAGE5) --big-mb $(or $(BIG_MB),200)

deploy-adapter:
	@[ -e $(CONSOLE_STAGE5)/data/nx2-test/adapter-flow.script ] || \
	  { echo "deploy-adapter: start make adapter-console first" >&2; exit 1; }
	$(MAKE) deploy FILES="build/nx2/Toontown-Rewritten-NX2.nro build/nx2/rootfs.ext4 \
	  $(CONSOLE_STAGE5)/data/nx2-test/redirect.json:data/nx2-test/redirect.json \
	  $(CONSOLE_STAGE5)/data/nx2-test/ca.pem:data/nx2-test/ca.pem \
	  $(CONSOLE_STAGE5)/data/nx2-test/adapter-flow.script:data/nx2-test/adapter-flow.script"

# --- Phase 6: the login UI (host/gui/, docs/ui.md, ADR 0013) -------------------
# The Mac mock: the headless runner and the window (SDL2, Homebrew), then
# every scenario of host/gui/scenarios rendered to build/gui-mac/png/ and
# compared with host/gui/golden/ (tests/gui, also in make test and CI).
GUI_OUT := build/gui-mac
gui-mac: venv
	host/gui/build-mock.sh $(GUI_OUT) sdl
	@mkdir -p $(GUI_OUT)/png && find $(GUI_OUT)/png -name '*.png' -delete
	$(GUI_OUT)/gui-scenario --out $(GUI_OUT)/png --log $(GUI_OUT)/scenarios.log host/gui/scenarios/*.scn
	$(VENV)/bin/python -m pytest -p no:cacheprovider -q tests/gui
	@echo "gui-mac: $$(ls $(GUI_OUT)/png | wc -l | tr -d ' ') screens in $(GUI_OUT)/png"

# The window against the real adapter (this Mac's Python) and the fake API.
gui-mac-run: venv
	host/gui/build-mock.sh $(GUI_OUT) sdl
	$(VENV)/bin/python tools/gui_session.py --ui $(GUI_OUT)/Toontown-Rewritten-NX-gui $(if $(SCENARIO),--scenario $(SCENARIO))

# Phase 9 rehearsal (docs/hardware/phase-09-bench-run.md): the login UI on the
# Mac, the runtime and the real game in docker/bench-arm64, the game's window
# in a browser at http://127.0.0.1:8099/. The person logs in with their own
# account; the game stays in the Docker volume GAME (never in the repo).
# MODE=plain drops the console's limits; BOX64=interpreter turns the recompiler off.
bench-play: venv image-bench
	host/gui/build-mock.sh $(GUI_OUT) sdl
	$(VENV)/bin/python tools/bench_play.py --image $(BENCH_IMAGE) --ui $(GUI_OUT)/Toontown-Rewritten-NX-gui \
	  --mode $(or $(MODE),nx2like) $(if $(GAME),--game $(GAME)) $(if $(BOX64),--box64 $(BOX64))

# The console (docs/hardware/phase-06-checklist.md): `make gui-console` in one
# terminal (the fake TTR API on this Mac, scenario "tour" with the first three
# connections refused, 200 MB fixture; SCENARIO=success REFUSE=0 for the
# touch-only run), then `make deploy-gui` in another (the NRO, the root, the
# redirect and its CA). Both only when the console's owner asked for the run.
CONSOLE_STAGE6 := build/console-stage-06
gui-console: venv
	@[ -n "$(ADVERTISE)" ] || { echo "gui-console: no address; ADVERTISE=<this Mac's IP>" >&2; exit 1; }
	$(VENV)/bin/python tools/drive.py serve --advertise $(ADVERTISE) --bind 0.0.0.0 --port 28790 \
	  --stage $(CONSOLE_STAGE6) --big-mb $(or $(BIG_MB),200) --scenario $(or $(SCENARIO),tour) \
	  --refuse-first $(or $(REFUSE),3) $(if $(BIG_FILES),--big-files $(BIG_FILES))

# Phase 9 (docs/hardware/phase-09-20261202-handheld.md): the real download's
# shape against the fake API, without a TTR account: one login (any name and
# password), then 500 MB in 21 files, downloaded four at a time by the
# launcher into cache/nx2-test/game. Upload with make deploy-gui.
download-console:
	$(MAKE) gui-console BIG_MB=$(or $(BIG_MB),500) BIG_FILES=$(or $(BIG_FILES),21) SCENARIO=success REFUSE=0

deploy-gui:
	@[ -e $(CONSOLE_STAGE6)/data/nx2-test/redirect.json ] || \
	  { echo "deploy-gui: start make gui-console first" >&2; exit 1; }
	@echo gui >$(CONSOLE_STAGE6)/data/nx2-test/list.txt
	$(MAKE) deploy FILES="build/nx2/Toontown-Rewritten-NX2.nro build/nx2/rootfs.ext4 \
	  $(CONSOLE_STAGE6)/data/nx2-test/redirect.json:data/nx2-test/redirect.json \
	  $(CONSOLE_STAGE6)/data/nx2-test/ca.pem:data/nx2-test/ca.pem \
	  $(CONSOLE_STAGE6)/data/nx2-test/list.txt:data/nx2-test/list.txt"

gui-golden: venv
	NX2_GUI_UPDATE=1 $(VENV)/bin/python -m pytest -p no:cacheprovider -q tests/gui/test_scenarios.py -k goldens
	@git -C $(ROOT) status --short host/gui/golden

# --- tests --------------------------------------------------------------------
# Python 3.12 venv with the launcher's packages and pytest, pinned in
# tests/requirements.txt. Rebuilt when that file changes.
VENV := .venv
$(VENV)/.stamp: tests/requirements.txt
	$(PYTHON) -m venv $(VENV)
	$(VENV)/bin/python -m pip install -q --upgrade pip
	$(VENV)/bin/python -m pip install -q -r tests/requirements.txt
	@touch $@
venv: $(VENV)/.stamp

# Unit tests and the launcher contract suite (tests/launcher, Phase 2), then
# proof that the run left the launcher submodule untouched (rule 3).
test: venv
	$(VENV)/bin/python tools/check_sttrl_contract.py --pin
	$(VENV)/bin/python -m pytest -p no:cacheprovider tests/unit tests/launcher tests/adapter tests/gui
	@git -C third_party/Simple-TTR-Launcher status --porcelain | \
	  { ! grep . ; } || { echo "test: launcher submodule is not clean" >&2; exit 1; }
	@echo "test: third_party/Simple-TTR-Launcher clean after the run"

guardrails:
	python3 tools/guardrails/check.py --all
	gitleaks git --redact --no-banner --config .gitleaks.toml .

lint:
	shellcheck -x tools/*.sh tools/github/*.sh tools/ref/*.sh .githooks/pre-commit \
	  runtime/*.sh runtime/lkl/build.sh tests/bench/*.sh rootfs/*.sh host/gui/build-mock.sh \
	  box64/*.sh tests/guest/x86_64/build.sh guest/shims/build.sh
	$(PYTHON) -m py_compile tools/guardrails/check.py tests/unit/*.py \
	  tests/launcher/*.py tools/fake_ttr_api/*.py tools/fetch_game_files.py \
	  tools/ref/*.py tools/logserver.py tools/probe_report.py tools/echo_server.py tests/bench/lib/*.py \
	  tools/make_fixture.py rootfs/check_installed.py guest/adapter/*.py tests/guest/python/*.py \
	  tools/drive.py tools/check_sttrl_contract.py tools/stage_adapter.py tools/check_a57.py tests/adapter/*.py \
	  tools/gui_session.py tests/gui/*.py host/gui/tools/embed.py guest/shims/gl/gen_list.py \
	  tools/shim_coverage.py tools/bench_play.py tools/scan_logs.py tests/engine/*.py
	@cmp -s tests/requirements.txt docker/bench-arm64/requirements.txt || \
	  { echo "lint: docker/bench-arm64/requirements.txt differs from tests/requirements.txt" >&2; exit 1; }

# --- Phase 2: reference baselines (docs/recon/) --------------------------------
# Downloads TTR's Linux files into ref/game/ (git-ignored) with the launcher's
# own patcher. Talks to TTR's servers: run rarely (CLAUDE.md rule 5).
fetch-game: image-bench
	$(DOCKER_RUN) $(BENCH_IMAGE) python3.12 tools/fetch_game_files.py --dest ref/game

# Stock Box64 at the pinned tag, generic ARM64, into build/box64-bench/.
box64-bench: image-bench
	$(DOCKER_RUN) $(BENCH_IMAGE) tools/ref/build-box64.sh

# Static facts about TTREngine and its libraries (x86-64 binutils).
recon-static: image-ref
	$(DOCKER_RUN) $(REF_IMAGE) tools/ref/recon-static.sh ref/game build/recon

# TTREngine under stock Box64 with Xvfb, no credentials, network off
# (RUN=name; knobs RUN_SECONDS STRACE TRACEME_OK APITRACE PANDA_DEBUG DLSYM_LOG
# GLVER ALSOFT_LOGLEVEL DYNAREC
# FAKE_SERVER HUD BOX64_LOG,
# see tools/ref/run-engine.sh).
RECON_ENV := $(foreach v,RUN_SECONDS STRACE TRACEME_OK APITRACE PANDA_DEBUG DLSYM_LOG GLVER ALSOFT_LOGLEVEL DYNAREC FAKE_SERVER HUD BOX64_LOG,$(if $($(v)),-e $(v)=$($(v))))
recon-run: image-bench box64-bench
	$(DOCKER_RUN) --network none $(RECON_ENV) $(BENCH_IMAGE) tools/ref/run-engine.sh $(or $(RUN),nologin)

# The human's logged-in run (docs/recon/human-run.md): interactive, network
# on, VNC on the Mac's loopback. MODE=dynarec|interp. BOX64=ours runs our
# patched Box64 (make box64-gx) instead of stock; ENGINE_ENV=nx2 gives the
# engine the environment gx gives it. NTP=on gives the container the image's
# /etc/services (netbase), so the engine's own time sync resolves "ntp" as
# it does under gx. DMI=off hides the container's firmware identity
# (/sys/class/dmi/id, an empty folder over it), as under gx, where LKL has
# none. (No strace: the engine exits under a tracer; see
# docs/recon/human-run.md.)
human-run: image-bench box64-bench $(if $(filter ours,$(BOX64)),box64-gx) $(if $(filter on,$(NTP)),ref-services)
	@mkdir -p build/ref-etc/empty
	$(DOCKER) run --rm -it --user "$$(id -u):$$(id -g)" -v "$(ROOT):/work" -w /work \
	  $(if $(filter on,$(NTP)),-v "$(ROOT)/$(REF_SERVICES):/etc/services:ro") \
	  $(if $(filter off,$(DMI)),-v "$(ROOT)/build/ref-etc/empty:/sys/class/dmi/id:ro") \
	  -p 127.0.0.1:5900:5900 $(BENCH_IMAGE) \
	  tools/ref/human-run.sh $(or $(MODE),dynarec) $(if $(STRACE),--strace) \
	  $(if $(BOX64),--box64 $(BOX64)) $(if $(ENGINE_ENV),--env $(ENGINE_ENV)) \
	  $(if $(filter on,$(NTP)),--ntp) $(if $(filter off,$(DMI)),--no-dmi)

# The image's /etc/services (from netbase, rootfs/debian-packages.txt), read
# out of build/rootfs/rootfs.ext4 (make rootfs) for human-run's NTP=on.
REF_SERVICES := build/ref-etc/services
ref-services: image-bench
	@test -f build/rootfs/rootfs.ext4 || { echo "ref-services: no build/rootfs/rootfs.ext4 (make rootfs)" >&2; exit 1; }
	@mkdir -p $(dir $(REF_SERVICES))
	$(DOCKER_RUN) $(BENCH_IMAGE) sh -c 'debugfs -R "cat /etc/services" build/rootfs/rootfs.ext4 2>/dev/null >$(REF_SERVICES).tmp && grep -q "^ntp[[:space:]]" $(REF_SERVICES).tmp && mv $(REF_SERVICES).tmp $(REF_SERVICES)'

# --- Phase 3: the gx runtime (runtime/, docs/runtime-notes.md) -----------------
# LKL at the pinned commit (runtime/lkl/pin.env) with the recorded config. The
# kernel trees live in a Docker volume (fast, and off the Mac's shared folder);
# the results land in build/lkl-<target>/. Runs as root in the container for
# the volume, then gives the results back to this user.
LKL_VOLUME := Toontown-Rewritten-NX-lkl
LKL_COMMIT := $(shell sed -n 's/^LKL_COMMIT=//p' $(ROOT)/runtime/lkl/pin.env)
# What the kernel is built from besides the commit: a change rebuilds it.
LKL_INPUTS := $(shell cat $(ROOT)/runtime/lkl/build.sh $(ROOT)/runtime/lkl/pin.env $(ROOT)/runtime/lkl/*.patch \
                $(ROOT)/runtime/lkl/hostfs/* $(ROOT)/runtime/lkl/dmi/* | git hash-object --stdin | cut -c1-12)
LKL_RUN = $(DOCKER) run --rm -v $(LKL_VOLUME):/lkl -v "$(ROOT):/work" -w /work
USER_IDS := $(shell id -u):$(shell id -g)

lkl-bench: image-bench
	@# build/ made by this user first: the container runs as root, and on a
	@# Linux host a build/ it made would be root's for the steps after.
	@mkdir -p build
	@grep -qs "INPUTS=$(LKL_INPUTS)" build/lkl-bench/STAMP || \
	  $(LKL_RUN) -e LKL_INPUTS=$(LKL_INPUTS) $(if $(CONFIG_CHECK),-e CONFIG_CHECK=$(CONFIG_CHECK)) $(BENCH_IMAGE) bash -c 'runtime/lkl/build.sh bench /work/build/lkl-bench; rc=$$?; \
	    chown -R $(USER_IDS) /work/build/lkl-bench /work/runtime/lkl; exit $$rc'

image-lkl-nx: image-devkit
	@$(DOCKER) image inspect $(LKLNX_IMAGE) >/dev/null 2>&1 || \
	  $(DOCKER) build --build-arg BASE=$(DEVKIT_IMAGE) -t $(LKLNX_IMAGE) docker/lkl-nx

# LKL for the console (lkl-nro.o and the host library sources gx compiles in).
lkl-nx: image-lkl-nx
	@# build/ made by this user first: the container runs as root, and on a
	@# Linux host a build/ it made would be root's for the steps after.
	@mkdir -p build
	@grep -qs "INPUTS=$(LKL_INPUTS)" build/lkl-nx/STAMP || \
	  $(LKL_RUN) -e LKL_INPUTS=$(LKL_INPUTS) $(if $(CONFIG_CHECK),-e CONFIG_CHECK=$(CONFIG_CHECK)) $(LKLNX_IMAGE) bash -c 'runtime/lkl/build.sh nx /work/build/lkl-nx; rc=$$?; \
	    chown -R $(USER_IDS) /work/build/lkl-nx /work/runtime/lkl; exit $$rc'

# gx with the bench host, the guest test programs, test-rootfs.ext4.
bench-build: image-bench lkl-bench
	$(DOCKER_RUN) $(BENCH_IMAGE) runtime/build-bench.sh

# Upstream's five tests and ours, natively in the arm64 container (no
# qemu-user); the network tests need the container's network. Then the
# guest's Python tests (Phase 4) on the real root (make rootfs). TTR_LIVE=1
# allows their one request to TTR's real servers (rule 5); off, it is a SKIP.
PY_ENV = -e HOME=/tmp $(if $(TTR_LIVE),-e TTR_LIVE=1)
# Then the launcher adapter (Phase 5): its scenarios, driven from the
# container, and the console's list with the C driver. A 2 MB tmpfs is the
# disk-full scenario's small file system.
ADAPTER_ENV = $(PY_ENV) --tmpfs /nx2-small:rw,size=2m,mode=1777 -e NX2_SMALL_FS=/nx2-small
# Then Box64 (Phase 7): the x86-64 programs one per process, their list in
# one process as the console runs it, and Box64's own test suite. Then the
# display, input and audio shims (Phase 8): frames against golden images, the
# scripted input, the sound read back.
bench: bench-build rootfs
	$(DOCKER_RUN) $(BENCH_IMAGE) tests/bench/run.sh plain
	$(DOCKER_RUN) $(PY_ENV) $(BENCH_IMAGE) tests/bench/python.sh plain
	$(DOCKER_RUN) $(ADAPTER_ENV) $(BENCH_IMAGE) tests/bench/adapter.sh plain
	$(DOCKER_RUN) $(BENCH_IMAGE) tests/bench/box64.sh plain
	$(DOCKER_RUN) $(BENCH_IMAGE) tests/bench/display.sh plain
	$(DOCKER_RUN) $(PY_ENV) $(BENCH_IMAGE) tests/bench/engine.sh plain

# The same under the console's constraints (ADR 0010), plus a deliberate
# violation of each of C1-C4 and C6.
test-nx2like: bench-build rootfs
	$(DOCKER_RUN) $(BENCH_IMAGE) tests/bench/run.sh nx2like
	$(DOCKER_RUN) $(PY_ENV) $(BENCH_IMAGE) tests/bench/python.sh nx2like
	$(DOCKER_RUN) $(ADAPTER_ENV) $(BENCH_IMAGE) tests/bench/adapter.sh nx2like
	$(DOCKER_RUN) $(BENCH_IMAGE) tests/bench/box64.sh nx2like
	$(DOCKER_RUN) -e PROFILE=interpreter $(BENCH_IMAGE) tests/bench/box64.sh nx2like
	$(DOCKER_RUN) $(BENCH_IMAGE) tests/bench/display.sh nx2like
	$(DOCKER_RUN) $(PY_ENV) $(BENCH_IMAGE) tests/bench/engine.sh nx2like

# The same suites as the Switch 1 would run them (ADR 0032): nx2-like, under
# qemu-user as a Cortex-A57 (an instruction the A57 lacks is SIGILL), with the
# Switch 1's memory and three cores (tests/bench/gx-a57.sh). Slower than
# native: the timeouts are four times as long. Box64 with its recompiler
# only, the profile the console runs: in the interpreter profile, x64-bench
# makes qemu itself hold more than a 6 GB VM has (ADR 0032).
test-nx1like: bench-build rootfs image-bench-nx1
	$(DOCKER_RUN) --cpus 3 $(NX1_IMAGE) tests/bench/run.sh nx1like
	$(DOCKER_RUN) --cpus 3 $(PY_ENV) $(NX1_IMAGE) tests/bench/python.sh nx1like
	$(DOCKER_RUN) --cpus 3 $(NX1_IMAGE) tests/bench/box64.sh nx1like

# Phase 10's verification of the recompiler (docs/jit-design.md §12), in
# nx2-like mode: every x86 instruction of the list and the suite run by the
# recompiler and the interpreter and compared (BOX64_DYNAREC_TEST), then the
# ten-minute thread stress.
box64-verify: bench-build rootfs
	$(DOCKER_RUN) -e TIMEOUT=1800 -e DYNAREC_TEST=1 $(BENCH_IMAGE) tests/bench/box64.sh nx2like
	$(DOCKER_RUN) -e STRESS=600 $(BENCH_IMAGE) tests/bench/box64.sh nx2like

# The 100 MB patch fixture of the guest's tests (build/fixtures/).
fixture:
	python3 tools/make_fixture.py build/fixtures/nx2-fixture.bz2

# The patch series apply cleanly to the pinned Chromium NX (ADR 0008) and
# the pinned Box64 (box64/patches, Phase 7).
series-check:
	runtime/series.sh check
	box64/series.sh check

# The console test build: build/nx2/Toontown-Rewritten-NX2.nro and rootfs.ext4 (the guest's
# root, make rootfs; it runs /etc/console.txt, Phase 4's Python tests).
# Deploy with `make deploy-python` (docs/hardware/phase-04-checklist.md).
NRO_COMMIT = $(shell git -C $(ROOT) describe --always --dirty=-dirty --abbrev=12 --match=NeVeR)
nro: lkl-nx rootfs
	$(DOCKER_RUN) -e COMMIT=$(NRO_COMMIT) $(LKLNX_IMAGE) runtime/build-nx.sh
	@[ "$$(dd if=build/nx2/Toontown-Rewritten-NX2.nro bs=1 skip=16 count=4 2>/dev/null)" = NRO0 ] || \
	  { echo "nro: build/nx2/Toontown-Rewritten-NX2.nro has no NRO0 magic at 0x10" >&2; exit 1; }

# The Switch 1 build (ADR 0032): the same host, LKL and root, built with libnx
# and devkitPro's Mesa for the Cortex-A57 under Atmosphere, in build/nx/.
# Not run on a console: Mac and bench tests only (make test-nx1like).
nro1: lkl-nx rootfs
	$(DOCKER_RUN) -e SWITCH=1 -e COMMIT=$(NRO_COMMIT) $(LKLNX_IMAGE) runtime/build-nx.sh
	@[ "$$(dd if=build/nx/Toontown-Rewritten-NX.nro bs=1 skip=16 count=4 2>/dev/null)" = NRO0 ] || \
	  { echo "nro1: build/nx/Toontown-Rewritten-NX.nro has no NRO0 magic at 0x10" >&2; exit 1; }
	@$(MAKE) --no-print-directory check-a57

nros: nro nro1

# Nothing in the Switch 1 program, or the kernel it links, that the A57 lacks.
check-a57:
	$(DOCKER_RUN) -e PATH=/opt/devkitpro/devkitA64/bin:/usr/local/bin:/usr/bin:/bin $(LKLNX_IMAGE) \
	  python3 tools/check_a57.py build/nx/Toontown-Rewritten-NX.elf build/lkl-nx/lkl-nro.o

# --- Phase 4: the guest's root file system (rootfs/, docs/perf/python.md) ------
# build/rootfs/rootfs.ext4: Debian 12 arm64 base, CPython 3.12, the launcher's
# wheels, our adapter and the guest tests. As root in the container
# (mmdebstrap, chroot), then given back to this user. Asks snapshot.debian.org,
# GitHub (python-build-standalone) and PyPI; the downloads are hash-checked and
# kept in build/rootfs-downloads/. UPDATE_LOCK=1 accepts a changed Debian set.
rootfs: image-bench box64-gx x86-tests
	@mkdir -p build
	$(DOCKER) run --rm -v "$(ROOT):/work" -w /work $(if $(UPDATE_LOCK),-e UPDATE_LOCK=1) $(BENCH_IMAGE) \
	  bash -c 'rootfs/build.sh; rc=$$?; chown -R $(USER_IDS) build/rootfs build/rootfs-downloads rootfs; exit $$rc'

# --- Phase 7: Box64 on gx (box64/, docs/box64-notes.md, docs/perf/box64.md) ---
# Box64 v0.4.4 with box64/patches, generic ARM64, the recompiler on staged JIT
# regions (BOX64_DYNAREC=0: the interpreter profile), PIE, in
# box64/build/ (incremental: the series is applied again only when it
# changes).
box64-gx: image-bench
	$(DOCKER_RUN) $(BENCH_IMAGE) box64/build.sh

# The x86-64 test programs, in docker/ref-amd64 (x86-64; on an arm64 machine
# without x86-64 emulation, CI hands them over from its x86-64 job).
X86_SRC := $(wildcard tests/guest/x86_64/*.c tests/guest/x86_64/*.cpp tests/guest/x86_64/*.h \
             tests/guest/x86_64/display/*.c tests/guest/x86_64/display/*.h) \
           tests/guest/x86_64/build.sh
build/x86_64/.stamp: $(X86_SRC)
	@$(MAKE) --no-print-directory image-ref
	rm -rf build/x86_64 && mkdir -p build/x86_64
	$(DOCKER_RUN) --platform linux/amd64 $(REF_IMAGE) tests/guest/x86_64/build.sh build/x86_64
	@touch $@
x86-tests: build/x86_64/.stamp

# The benchmark (tests/guest/x86_64/bench.c) five ways in the bench
# container: natively (aarch64 build), stock Box64 with and without its
# recompiler, our build on Linux, our build on gx (plain and nx2-like).
box64-perf: image-bench box64-bench box64-gx x86-tests bench-build rootfs
	$(DOCKER_RUN) $(BENCH_IMAGE) tests/bench/box64-perf.sh

# The console (docs/hardware/phase-07-checklist.md): `make box64-console` in
# one terminal (the echo server on this Mac, writing the list choice and the
# echo address into build/console-stage-07/), then `make deploy-box64` in
# another. Both only when the console's owner asked for the run.
CONSOLE_STAGE7 := build/console-stage-07
box64-console:
	@[ -n "$(ADVERTISE)" ] || { echo "box64-console: no address; ADVERTISE=<this Mac's IP>" >&2; exit 1; }
	python3 tools/echo_server.py --bind 0.0.0.0 --port 28795 --advertise $(ADVERTISE) \
	  --stage $(CONSOLE_STAGE7) --list x86_64

deploy-box64:
	@[ -e $(CONSOLE_STAGE7)/data/nx2-test/echo.txt ] || \
	  { echo "deploy-box64: start make box64-console first" >&2; exit 1; }
	$(MAKE) deploy FILES="build/nx2/Toontown-Rewritten-NX2.nro build/nx2/rootfs.ext4 \
	  $(CONSOLE_STAGE7)/data/nx2-test/list.txt:data/nx2-test/list.txt \
	  $(CONSOLE_STAGE7)/data/nx2-test/echo.txt:data/nx2-test/echo.txt"

# --- Phase 8 on the console (docs/hardware/phase-08-checklist.md) ------------
# `make deploy-display`: the NRO, the root, and data/nx2-test/list.txt saying
# "display" (the display list, no login). DISPLAY=1920x1080 or auto writes
# that into data/display.json (1280x720 otherwise). `make frames` pulls the
# frame captures afterwards. Uploads only when the console's owner asked.
CONSOLE_STAGE8 := build/console-stage-08
deploy-display:
	@mkdir -p $(CONSOLE_STAGE8)/data/nx2-test
	@echo display >$(CONSOLE_STAGE8)/data/nx2-test/list.txt
	@printf '{"resolution": "%s"}\n' "$(or $(DISPLAY),1280x720)" >$(CONSOLE_STAGE8)/data/display.json
	$(MAKE) deploy FILES="build/nx2/Toontown-Rewritten-NX2.nro build/nx2/rootfs.ext4 \
	  $(CONSOLE_STAGE8)/data/nx2-test/list.txt:data/nx2-test/list.txt \
	  $(CONSOLE_STAGE8)/data/display.json:data/display.json"

frames:
	CONSOLE_IP="$(IP)" CONSOLE_PORT="$(PORT)" SWITCH="$(SWITCH)" tools/pull-logs.sh data/nx2-test/frames

# Phase 9 (docs/hardware/phase-09-checklist.md): the NRO, the root, and
# data/nx2-test/list.txt saying "play" (the game's list, over an earlier
# phase's choice). Only when the console's owner asked for the run.
CONSOLE_STAGE9 := build/console-stage-09
deploy-play:
	@mkdir -p $(CONSOLE_STAGE9)/data/nx2-test
	@echo play >$(CONSOLE_STAGE9)/data/nx2-test/list.txt
	$(MAKE) deploy FILES="build/nx2/Toontown-Rewritten-NX2.nro build/nx2/rootfs.ext4 \
	  $(CONSOLE_STAGE9)/data/nx2-test/list.txt:data/nx2-test/list.txt"

# After a kaiHEN update (docs/hardware/kaihen-20261201-checklist.md, ADR
# 0027): the NRO, the root, and data/nx2-test/list.txt saying "jitlimit"
# (how many code mappings RO lets gx make). `make deploy-play` puts the
# game's list back. Only when the console's owner asked for the run.
CONSOLE_STAGE_JIT := build/console-stage-jitlimit
deploy-jitlimit:
	@mkdir -p $(CONSOLE_STAGE_JIT)/data/nx2-test
	@echo jitlimit >$(CONSOLE_STAGE_JIT)/data/nx2-test/list.txt
	$(MAKE) deploy FILES="build/nx2/Toontown-Rewritten-NX2.nro build/nx2/rootfs.ext4 \
	  $(CONSOLE_STAGE_JIT)/data/nx2-test/list.txt:data/nx2-test/list.txt"

# The symbol coverage report (tools/shim_coverage.py): every X11, GL, GLX and
# audio import of the engine exported by what the guest gives Box64.
shim-coverage: image-bench
	$(DOCKER_RUN) $(BENCH_IMAGE) bash -c 'out=$$(mktemp -d) && guest/shims/build.sh $$out >/dev/null && \
	  python3 tools/shim_coverage.py docs/recon/engine-91bff107-imports.txt $$out/usr/lib/aarch64-linux-gnu \
	  /usr/lib/aarch64-linux-gnu/libopenal.so.1 /usr/lib/aarch64-linux-gnu/libsndio.so.7 guest/shims'

# Re-resolve rootfs/requirements.lock (asks PyPI): when a pin moves.
rootfs-lock: image-bench
	$(DOCKER_RUN) -e HOME=/tmp $(BENCH_IMAGE) rootfs/lock.sh

clean:
	rm -rf build $(HELLO_DIR)/build $(PROBE_DIR)/build $(PROBE_DIR)/build-memory
	rm -f $(HELLO_DIR)/hello.nro $(HELLO_DIR)/hello.nacp $(HELLO_DIR)/hello.elf
	rm -f $(PROBE_DIR)/*.nro $(PROBE_DIR)/*.nacp $(PROBE_DIR)/*.elf
