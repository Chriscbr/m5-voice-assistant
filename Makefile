PYTHON ?= python3
PY := .venv/bin/python
PORT ?= auto
BACKUP ?= work/device-backup/flash-snapshot.bin
.DEFAULT_GOAL := build

.PHONY: setup build install flash provision status test backup restore capture reset tone mic-test speak-test fonts sounds networks wifi-setup wifi-done reboot
setup:
	$(PYTHON) scripts/bootstrap.py
	$(PY) scripts/toolchain.py setup
build: setup
	$(PY) scripts/toolchain.py build
install: setup
	$(PY) scripts/device.py check-config
	$(PY) scripts/toolchain.py build
	$(MAKE) flash PORT=$(PORT)
	$(MAKE) provision PORT=$(PORT)
flash:
	$(PY) scripts/toolchain.py flash --port $$($(PY) -c 'import sys; sys.path.insert(0,"scripts"); from device import port_name; print(port_name("$(PORT)"))')
provision status capture reset tone mic-test speak-test networks wifi-setup wifi-done reboot:
	$(PY) scripts/device.py --port $(PORT) $@
backup restore:
	$(PY) scripts/device.py --port $(PORT) $@ $(BACKUP)
sounds:
	$(PY) scripts/make_sounds.py
fonts:
	$(PY) scripts/make_fonts.py
test:
	$(PYTHON) scripts/test.py
	$(PY) -m unittest discover -s tests -p 'test_*.py'
