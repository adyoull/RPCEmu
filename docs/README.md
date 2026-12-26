# Setup guide

Open [the PDF](RPCEmu-Setup-Guide.pdf) for installation and initial setup. The image of the Choices window in the main README is a capture from the RISC OS desktop.

To regenerate the PDF, install ReportLab and pypdf in a Python 3 environment. Run `python guide.py` in this directory with Segoe UI, Segoe UI Bold and Consolas installed. On Windows the script uses `C:/Windows/Fonts` by default. Set `RPCEMU_FONTS` to the directory containing the three .ttf files to override it.

The generator checks section links and extracted text. Review all four rendered pages after changing the layout.

## Best Performance Guide

The [Best Performance Guide](RPCEmu-Best-Performance-Guide.pdf) pairs the speed, tuning, refresh and frame skip choices with common tasks. It also covers NEON, multicore and the Inspector. Run `python performance_guide.py` in this directory with the same dependencies to regenerate the three-page guide.
