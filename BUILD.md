# Build PSP Charge Limit 1.2 RC1

Use Linux or WSL with PSPDEV, PSPSDK and the PSP CFW SDK. Set `PSPDEV` to the toolchain directory and add `$PSPDEV/bin` to your PATH. Run `make` from the source directory to build `gochargelimit.prx`. The PowerShell script uses Docker and may produce different SDK import attributes.

For the portable tests, run `make -C tests` and then `./tests/test_charge_logic`. For the full checks, run `bash tests/verify.sh` with GCC, Python 3 and the Unicorn Python package installed. Set `PYTHON` to the Python interpreter if using a virtual environment. The tests simulate power readings and do not control a physical battery.