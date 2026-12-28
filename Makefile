# spark in fire and everything next to it, without .NET (docs/BUILDING.md "Building with make"): Linux and macOS; on Windows build.bat does the same.
#
#   make                    everything into out/spark/ (the layout setup-fire.iss packs)
#   make QUICK=1            spark built with --quick (-O0: quicker, for trying it out)
#   make OUT=/some/folder   another output folder (its work files go to /some/folder.build)
#   make CC=clang           the C compiler of forge-c (forge itself finds its compilers for the VM, Prebuilt/ and spark: gcc or clang on the PATH)
#   make forge-c | dist | ember | spark | clean
#   make setup              everything, and the installer of it: tools/setup/pub/spark-<version>-<system>-setup (only from out/spark/)
#
# The steps:
#   forge-c   native/forge/forge.c compiled with CC                                         -> $(BUILD)/forge-c
#   dist      forge-c package-dist $(OUT): forge, fire and its variants, native/, Source/, Templates/, Samples/, Prebuilt/, libforge/libfirevm
#   ember     $(OUT)/forge build tools/ember/ember.fireproj                                  -> $(OUT)/ember
#   spark     $(OUT)/forge build tools/spark/app/spark.fireproj --engine native [--quick]   -> $(OUT)/spark
#   files     tools/spark/ext and tools/spark/api (the extensions as sources, without bin/obj/out/testing), docs/ (without ROADMAP*.md),
#             tools/assistant/assistant.fire                                                -> $(OUT)/ext, api, docs, Assistant
# Each step runs again only when what it is made of changed. FIRE_BUILD_JOBS (the parallel compiles of forge) is passed through as it is.

OUT ?= out/spark
QUICK ?=
BUILD ?= $(OUT).build

REPO := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))
O := $(abspath $(OUT))
B := $(abspath $(BUILD))

ifneq (,$(findstring MINGW,$(shell uname -s))$(findstring MSYS,$(shell uname -s)))
EXE := .exe
CCLIBS := -static
else
EXE :=
CCLIBS := -lm -lpthread
endif

FORGE := $(O)/forge$(EXE)
SPARK_ARGS := --engine native$(if $(filter-out 0,$(QUICK)), --quick,)
# the store of the standard packages forge installs on the way (not the user's)
PKGENV := FIRE_PACKAGES="$(B)/Packages"

.PHONY: all forge-c dist ember spark files setup clean FORCE
.DELETE_ON_ERROR:

all: spark ember files
	@echo "spark -> $(O)"

forge-c: $(B)/forge-c$(EXE)
dist: $(B)/dist.stamp
ember: $(O)/ember$(EXE)
spark: $(O)/spark$(EXE)
files: $(B)/files.stamp

# the installer (tools/setup, docs/BUILDING.md "The installer"). Its scripts lie in this repository like this file: --trust allows exactly them, without a question
SETUP := $(REPO)/tools/setup/setup.firesln
setup: all
	@[ "$(O)" = "$(REPO)/out/spark" ] || { echo "make setup packs out/spark: build it without OUT."; exit 1; }
	@echo "setup: forge publish tools/setup/setup.firesln"
	$(PKGENV) "$(FORGE)" publish "$(SETUP)" --trust "$$("$(FORGE)" trust --show "$(SETUP)" | head -n 1)"

# ---- changes: <name>.inputs is touched when a file below its folders is newer (folder names with spaces - the samples - are fine this way)
define newer
	@mkdir -p "$(B)"
	@if [ ! -f "$@" ] || [ -n "$$(cd "$(REPO)" && find $(1) -type f -newer "$@" -not -path '*/bin/*' -not -path '*/obj/*' -not -path '*/out/*' 2>/dev/null | head -n 1)" ]; then touch "$@"; fi
endef

$(B)/forge-c.inputs: FORCE
	$(call newer,native/forge native/tables native/base native/abi packages/compression/native)
$(B)/dist.inputs: FORCE
	$(call newer,native packages templates samples)
$(B)/ember.inputs: FORCE
	$(call newer,tools/ember)
$(B)/spark.inputs: FORCE
	$(call newer,tools/spark)
$(B)/files.inputs: FORCE
	$(call newer,tools/spark/ext tools/spark/api docs tools/assistant)
# the options of the spark build: a different QUICK builds it again
$(B)/spark.args: FORCE
	@mkdir -p "$(B)"
	@echo '$(SPARK_ARGS)' | cmp -s - "$@" || echo '$(SPARK_ARGS)' > "$@"

# ---- forge-c (-fwrapv: forge's C counts on signed overflow wrapping around, docs/BUILDING.md)
$(B)/forge-c$(EXE): $(B)/forge-c.inputs
	@command -v $(firstword $(CC)) >/dev/null 2>&1 || { echo "No C compiler '$(CC)': install gcc or clang (e.g. apt install gcc), or name one with make CC=<compiler>."; exit 1; }
	@echo "forge-c: $(CC) native/forge/forge.c"
	$(CC) -O2 -fwrapv "$(REPO)/native/forge/forge.c" -o "$@" $(CCLIBS)

# ---- the folder of forge (package-dist): forge-c reads the tables and native/ of this repository, the standard packages it installs go to $(B)/Packages
$(B)/dist.stamp: $(B)/forge-c$(EXE) $(B)/dist.inputs
	@echo "dist: forge-c package-dist $(O)"
	@mkdir -p "$(O)"
	FIRE_TABLES="$(REPO)/native/tables" FIRE_NATIVE_ROOT="$(REPO)/native" $(PKGENV) "$(B)/forge-c$(EXE)" package-dist "$(O)"
	@touch "$@"

$(O)/ember$(EXE): $(B)/dist.stamp $(B)/ember.inputs
	@echo "ember: forge build tools/ember/ember.fireproj"
	$(PKGENV) "$(FORGE)" build "$(REPO)/tools/ember/ember.fireproj" -o "$@"

$(O)/spark$(EXE): $(B)/dist.stamp $(B)/spark.inputs $(B)/spark.args
	@echo "spark: forge build tools/spark/app/spark.fireproj $(SPARK_ARGS) (the long step: minutes to most of an hour)"
	$(PKGENV) "$(FORGE)" build "$(REPO)/tools/spark/app/spark.fireproj" $(SPARK_ARGS) -o "$@"

# ---- the files spark reads at run time, as sources (copied fresh: nothing of an older copy stays)
$(B)/files.stamp: $(B)/files.inputs
	@echo "files: ext/ api/ docs/ Assistant/"
	@mkdir -p "$(O)"
	rm -rf "$(O)/ext" "$(O)/api" "$(O)/docs" "$(O)/Assistant"
	mkdir -p "$(O)/ext" "$(O)/api" "$(O)/docs" "$(O)/Assistant"
	(cd "$(REPO)/tools/spark/ext" && tar cf - --exclude=bin --exclude=obj --exclude=out --exclude=testing .) | (cd "$(O)/ext" && tar xf -)
	(cd "$(REPO)/tools/spark/api" && tar cf - --exclude=bin --exclude=obj --exclude=out --exclude=testing .) | (cd "$(O)/api" && tar xf -)
	(cd "$(REPO)/docs" && tar cf - --exclude='ROADMAP*.md' .) | (cd "$(O)/docs" && tar xf -)
	cp "$(REPO)/tools/assistant/assistant.fire" "$(O)/Assistant/"
	@touch "$@"

clean:
	rm -rf "$(O)" "$(B)"
