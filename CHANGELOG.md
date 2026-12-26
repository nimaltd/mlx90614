# Changelog

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project follows [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [2.0.0] - 2026-12-26

Written anew, from the datasheet. The [README](README.md) lists every old call with
its new one, under "Coming from version 1".

### Changed

- **A handle for each chip**, set up by `mlx90614_init()`, so several share an I2C or
  have their own. Version 1 had one, set in `mlx90614Config.h`, which is gone.
- **`mlx90614_read()` reads the temperatures together**, in hundredths of a degree
  Celsius, and returns an error that says what went wrong. Nothing needs floating
  point. `mlx90614_read_dual()` is for the types with a second object.
- **The emissivity is set in your program**, by `mlx90614_set_emissivity()`. Version 1
  wrote it into the chip, where it needs the power off and on to count, and belongs to
  the factory's calibration.
- Waits go through [osal](https://github.com/nimaltd/osal), for bare metal, FreeRTOS
  and ThreadX.
- **What the handle holds is in groups**: the last reading in `data`, so
  `thermo.data.object`, and what the library keeps for itself in `priv`.
- The licence is Apache 2.0.

### Added

- `mlx90614_set_address()`, for several sensors on one I2C.
- Unit tests, with CI on every commit.
- `libnima.yml`, so [libNIMA](https://github.com/nimaltd/libNIMA) can install it.

### Fixed

- **The check byte of an answer was never looked at**, so a bit wrong on the way was a
  wrong temperature.
- **The chip's own error flag was not looked at either**, and such a reading came out as
  a temperature.

### Removed

- The units: one line converts, see the README.
- The PWM output's limits, `mlx90614_setMax()` and `mlx90614_setMin()`, which do nothing
  on the I2C, and the serial number.

## [1.0.0] - 2020-05-04

The first version.
