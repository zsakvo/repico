PYTHON ?= python3
IDF_PY ?= $(if $(IDF_PATH),$(PYTHON) "$(IDF_PATH)/tools/idf.py",idf.py)

.PHONY: help firmware apps plugin-kit test test-full preview icons inspect
help:
	@echo 'make firmware    Build the Pico firmware for the Lumi partition layout'
	@echo 'make apps        Package all bundled SD applications'
	@echo 'make plugin-kit  Export the standalone TypeScript project generator'
	@echo 'make test        Run the host regression suite'
	@echo 'make test-full   Include device simulations and the optional full font'
	@echo 'make preview     Open a local browser preview'
	@echo 'make icons       Regenerate the public icon pack with Pillow'
	@echo 'make inspect     Inspect the built application image offline'

firmware: apps
	cd lumi && $(IDF_PY) -B ../build-lumi -DPICO_LOCAL_ICONS=OFF build

apps:
	$(PYTHON) tools/bundle_apps.py

plugin-kit:
	$(PYTHON) tools/create_plugin.py --export

test: apps
	PYTHON="$(PYTHON)" sh tools/check.sh

test-full: apps
	PYTHON="$(PYTHON)" sh tools/check.sh --full

preview: apps
	$(PYTHON) tools/device_preview.py

icons:
	$(PYTHON) tools/icons.py

inspect:
	$(PYTHON) tools/maintenance.py inspect build-lumi/pico_next_lumi.bin
