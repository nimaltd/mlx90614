# Contributing

Thanks for wanting to help. Bug reports, fixes and new features are all welcome.
There is no contributor agreement to sign: under section 5 of the Apache Licence
2.0, anything you submit for inclusion is covered by the project's own licence.

## Reporting a bug

Open an issue and include the STM32 you are using, the I2C's settings in CubeMX, the
type of the sensor or its board, the pull up resistors and the length of the cable,
the error value you got back, and the smallest piece of code that shows the problem. A
picture from a logic analyser on the two lines says more than anything else.

## Making a change

1. Add or update a test in `test/test_mlx90614.c` that fails before your change
   and passes after it. The tests have a chip of their own on the I2C, which keeps
   the datasheet's times and check bytes, and lets nobody write a cell of its memory
   but the address. If a change cannot be covered by a test, say why in the pull
   request.
2. Run the tests:

   ```bash
   python test/run_tests.py
   ```

   There is one build, since mlx90614 has no settings.

3. Match the existing code style. The short version: 4 spaces and no tabs, Allman
   braces, `snake_case`, every file scope name prefixed with `mlx90614_`, a Doxygen
   block on every public function, section banners at 103 columns, and comments
   in plain 7-bit ASCII with no em dashes. A `.clang-format` in the project root
   handles the mechanical parts:

   ```bash
   clang-format -i src/mlx90614.c src/mlx90614.h
   ```

4. Keep the layers apart. `src/mlx90614.h` includes only the standard headers and
   `main.h`, for the HAL's I2C and `HAL_GetTick()`, and `src/mlx90614.c` adds `osal.h`
   for its pauses. That is what lets the tests replace all of them on a PC.
5. Leave the factory's cells alone. A write to the emissivity, the gain or the
   reserved ones ends the chip's calibration, and there is no way back.

## What CI checks

Every pull request runs two jobs, and both must be green:

- the full test suite on Ubuntu, with `-Wall -Wextra -Wpedantic -Werror -Wundef`
- a cross compile of `src/mlx90614.c` for Cortex-M0, M0+, M4, M7 and M33, and for
  every RTOS osal knows, with the same warning settings

Warnings are errors, so a build that warns will not merge.

## Questions

Open an issue, or reach me at nima.askari@gmail.com.
