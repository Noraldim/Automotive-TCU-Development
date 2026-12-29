# Automotive TCU - convenience targets. Run "make help".
PY      ?= python3
SIL     := build/sil
export PYTHONPATH := $(CURDIR)

.PHONY: help venv sil test demo sanitize coverage firmware wokwi evidence docs clean

help:
	@echo "make venv      create .venv with the Python dependencies"
	@echo "make sil       build the firmware as a host library"
	@echo "make test      run all software-in-the-loop tests"
	@echo "make sanitize  run the tests with address/undefined sanitizers"
	@echo "make coverage  line coverage of the firmware core"
	@echo "make demo      live demo: simulated car + firmware + broker + dashboard"
	@echo "make firmware  cross-compile for the Nucleo-G431RB (needs PlatformIO)"
	@echo "make evidence  run all tests and store the results for the reports"
	@echo "make docs      write all workbooks and PDF documents (needs LibreOffice)"
	@echo "make wokwi     regenerate the Wokwi project from the sources"

venv:
	$(PY) -m venv .venv && .venv/bin/pip install -r requirements.txt

sil:
	@cmake -S 04_Embedded_Software -B $(SIL) > /dev/null
	@cmake --build $(SIL) -j > /dev/null && echo "built $(SIL)/libtcu.so"

test: sil
	$(PY) -m pytest -q

sanitize:
	@cmake -S 04_Embedded_Software -B build/san -DSANITIZE=ON > /dev/null && cmake --build build/san -j > /dev/null
	LD_PRELOAD="$$(gcc -print-file-name=libasan.so) $$(gcc -print-file-name=libubsan.so)" \
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 TCU_SIL_LIB=build/san/libtcu.so $(PY) -m pytest -q 04_Embedded_Software/Tests

coverage:
	@$(PY) tools/coverage.py

demo: sil
	$(PY) tools/live_demo.py

firmware:
	cd 04_Embedded_Software && pio run

wokwi:
	$(PY) tools/make_wokwi.py

evidence: sil coverage
	$(PY) -m pytest -q --evidence 08_Validation/Test_Results/evidence.json
	cp build/cov/coverage.json 08_Validation/Test_Results/coverage.json

docs:
	$(PY) tools/docs/build_xlsx.py
	$(PY) tools/docs/build_pdf.py

clean:
	rm -rf build
