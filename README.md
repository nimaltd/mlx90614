# 🌡️ mlx90614

[![CI](https://github.com/nimaltd/mlx90614/actions/workflows/ci.yml/badge.svg)](https://github.com/nimaltd/mlx90614/actions/workflows/ci.yml)
[![Stars](https://img.shields.io/github/stars/nimaltd/mlx90614?style=social)](https://github.com/nimaltd/mlx90614)
[![License](https://img.shields.io/badge/license-Apache--2.0-blue)](LICENSE.md)

A driver for the MLX90614 infrared thermometer, the sensor on the GY-906 board, written in C for the STM32 HAL.

It reads the temperature of what the sensor looks at, without touching it, from -70 to 382 degrees, and the sensor's own. It works on any STM32 family, bare metal or with FreeRTOS or ThreadX.

---

## ✨ What you get

- `mlx90614_read()` reads all the temperatures in about 1.1 ms. The chip measures all the time by itself, so there is nothing to wait for
- Every type of the chip. `mlx90614_read_dual()` reads the second object of those that have one
- The emissivity of what you measure, set in your program and changed at any time. The chip's memory, with the factory's calibration in it, is left alone
- The check byte of every answer is looked at, so a disturbed cable gives `MLX90614_ERR_CRC` and not a wrong temperature. The temperatures stay the last good ones
- Several sensors on one I2C: `mlx90614_set_address()` gives each an address of its own
- Hundredths of a degree in whole numbers. Nothing needs floating point or the maths library
- No configuration file. There is nothing to set
- Small: 1.1 KB of flash on a Cortex-M0, and 24 bytes of RAM for each chip
- Unit tested on every commit, against a chip of the tests' own

---

## 📁 Layout

```
src/    mlx90614.h, mlx90614.c, mlx90614_version.h
test/   host unit tests, run on a PC
```

Installed into a project, the code keeps its `src/` folder, with the README, changelog and licence files around it. There is no `test/`: the section below about the tests refers to this repository, not to an installed copy.

`mlx90614_version.h` is for code that needs to know the version: `#if MLX90614_VERSION >= MLX90614_VERSION_OF(2, 0, 0)`, or `MLX90614_VERSION_STRING` to print it.

---

## ⚙️ Installing it

[libNIMA](https://github.com/nimaltd/libNIMA) copies the library into your project and adds it to your CMake, STM32CubeIDE, Keil, IAR or Makefile project for you. Your project file is backed up first.

Get it once per machine from [its releases page](https://github.com/nimaltd/libNIMA/releases/latest): the installer for Windows, macOS or Linux, which puts the `libnima` command on your PATH as well.

Then, from the root of your STM32 project:

```bash
libnima nimaltd/mlx90614
```

mlx90614 waits through [osal](https://github.com/nimaltd/osal), so libNIMA puts that in first, and asks for its folder like any library. If it is in your project already, it is kept, and nothing is asked.

### From a downloaded zip

Downloaded this repository with **Code**, **Download ZIP**? Give libNIMA the zip in place of `nimaltd/mlx90614`, with no need to unpack it:

```bash
libnima D:/Downloads/mlx90614-main.zip
```

Only the files the library needs are copied into your project, and the zip is left alone. An unpacked folder works the same way. On a machine with no internet, give it osal's as well, so it does not try to fetch it: `libnima D:/Downloads/mlx90614-main.zip D:/Downloads/osal-main.zip`. [libNIMA's README](https://github.com/nimaltd/libNIMA#using-it) has every option, and how to install on a machine with no internet at all.

### Updating, and pinning a version

Run the same command again, and the code is replaced. osal is updated only when mlx90614 needs a newer one, and your setting in `osal_config.h` is kept.

By default you get the newest code on `main`. To hold a project on one version, add `--ref` with a commit:

```bash
libnima nimaltd/mlx90614 --ref e641848
```

### Or copy the files in by hand

1. Copy `src/mlx90614.h` and `src/mlx90614_version.h` into your project's `Core/Inc`
2. Copy `src/mlx90614.c` into your project's `Core/Src`
3. Copy every header in the `src` folder of [osal](https://github.com/nimaltd/osal) into `Core/Inc`

### Or add the whole repository to a CMake build

If you keep this repository as a submodule rather than installing it:

```cmake
add_subdirectory(osal)     # mlx90614 needs it, and links it for you
add_subdirectory(mlx90614)
target_link_libraries(${CMAKE_PROJECT_NAME} nimaltd::mlx90614)
```

`target_link_libraries` has no `PRIVATE` on purpose. CubeMX links your application without one, and CMake refuses to mix the two forms on one target. The RTOS setting comes from `osal/src/osal_config.h`, beside `osal.h`.

The target is INTERFACE, the same kind `libnima` writes: the sources compile as part of your own target, so they find `main.h` and the HAL with your include paths and defines.

---

## 🔌 Wiring and CubeMX

| Board pin | Goes to |
|---|---|
| VIN | 3.3 V |
| GND | Ground |
| SCL | I2C SCL |
| SDA | I2C SDA |

SCL and SDA need a pull up resistor each, 3.3k to 3.3 V as the datasheet draws them. The GY-906 board usually has its own. For a bare chip, take a type for 3 V, whose name goes on with B or D, such as MLX90614ESF-**B**AA, and put 100 nF across its supply. Those with an A are for 5 V.

Give the sensor its power together with the pull up resistors. Without it, the chip holds both lines down, and the other devices on them.

In CubeMX: **I2C**, and **I2C Speed Mode: Standard Mode**, which is 100 kHz. That is the fastest the chip takes: in Fast Mode it does not answer, or not always. Other devices on the same I2C have to run at 100 kHz too.

---

## 🚀 Getting started

```c
#include "mlx90614.h"

mlx90614_t thermo;

int main(void)
{
    /* ... HAL init, MX_GPIO_Init(), MX_I2C1_Init() ... */

    mlx90614_init(&thermo, &hi2c1, MLX90614_ADDRESS_DEFAULT);

    while (1)
    {
        if (mlx90614_read(&thermo) == MLX90614_ERR_NONE)
        {
            show(thermo.data.object);         /* 3661 is 36.61 degrees Celsius */
            show(thermo.data.ambient);        /* the sensor's own */
        }

        HAL_Delay(100);
    }
}
```

Every call returns `MLX90614_ERR_NONE` when it worked, which is 0. So check for it by name: `if (mlx90614_read(...))` would mean "if it failed".

`mlx90614_init()` waits until 300 ms after start up, since the chip has its first values 250 ms after its power comes up. If you switch its power on later, wait those 250 ms yourself before you call it.

The temperatures are in hundredths of a degree. To print one without floating point:

```c
long t = thermo.data.object;

printf("%s%ld.%02ld C\n", (t < 0) ? "-" : "", labs(t) / 100, labs(t) % 100);
```

`object * 9 / 5 + 3200` gives hundredths of a degree Fahrenheit.

### What it sees

The sensor takes the average of everything in its view. On the usual type, the xAA, that is a cone 90 degrees wide: at 10 cm a spot 20 cm across. Go close, so that the object fills it, or take a type with a narrow view, such as the xCC with 35 degrees or the xCF with 10. Glass is a wall to it: it reads the glass, and not what is behind.

### Emissivity

How well a surface radiates, from 0 to 1. The chip comes set to 1. Most things are near it, and shiny metal is far from it:

| Surface | About |
|---|---|
| Skin | 0.98 |
| Water, ice, food | 0.96 |
| Paint of any colour, wood, paper, plastic, brick | 0.90 to 0.95 |
| Rusted or oxidised steel | 0.7 to 0.9 |
| Polished metal | 0.1 or less |

Set it in thousandths, after `mlx90614_init()`:

```c
mlx90614_set_emissivity(&thermo, 950);   /* 0.95 */
```

It takes 100 to 1000. It is your program's, not the chip's, so it takes no time, is right from the next read, and can change with what you point at. It matters more the hotter the object: black paint at 100 degrees in a room of 25 reads 97 without it.

With shiny metal, small errors grow tenfold. A piece of black tape or a spot of paint on it, read at 0.95, is worth more than any setting.

### Two objects

The types with a B in the middle, such as MLX90614A**B**A, have two sensors that look in different directions, 25 degrees to each side. For those, `mlx90614_read_dual()` reads `object2` too, in about 1.7 ms.

A type with a C in the middle has two as well, but the second one only makes the first more exact. It has one object, so read it with `mlx90614_read()`.

### Several sensors

All of them come with the same address, so give each its own first, one at a time with no other sensor on the bus:

```c
mlx90614_init(&thermo, &hi2c1, MLX90614_ADDRESS_DEFAULT);
mlx90614_set_address(&thermo, 0xB6);
```

Then take its power away and give it back: only then does it answer at the new address, and it keeps it for good. After that they share the bus, a handle for each:

```c
mlx90614_t left, right;

mlx90614_init(&left, &hi2c1, 0xB4);
mlx90614_init(&right, &hi2c1, 0xB6);
```

Addresses are as the HAL takes them, one bit up from the datasheet's: 0xB4 is its 0x5A, and 0xB6 is 0x5B. They are even, from 0x10 to 0xEE.

If `mlx90614_set_address()` returns an error, call it again **before** the power goes off. The old address may be erased by then, and the chip would come up with none.

Its memory wears out with writing, after 10,000 times when it is hot. So do this once, in a program of its own, and not at every start.

### With an RTOS

Set `OSAL_RTOS` in your `osal_config.h`:

| Value | For |
|---|---|
| `OSAL_RTOS_NONE` | Bare metal, no RTOS |
| `OSAL_RTOS_CMSIS_V1` | FreeRTOS through CMSIS-RTOS v1, `cmsis_os.h` |
| `OSAL_RTOS_CMSIS_V2` | FreeRTOS through CMSIS-RTOS v2, `cmsis_os2.h` |
| `OSAL_RTOS_THREADX` | ThreadX, `tx_api.h` |

The waits in `mlx90614_init()` and `mlx90614_set_address()` then sleep, and your other threads run.

Start the RTOS first. With one set, call every function from a thread, `mlx90614_init()` included, and never from `main()` before the kernel starts. Use a handle from one thread only, and read everything on one I2C from one thread as well: the HAL refuses a second transfer while one runs, which you get as `MLX90614_ERR_I2C`.

---

## 🧰 API

| Function | What it does |
|---|---|
| `mlx90614_err_t mlx90614_init(mlx90614_t *handle, I2C_HandleTypeDef *hi2c, uint8_t address)` | Set up one chip, and check that it answers |
| `mlx90614_err_t mlx90614_read(mlx90614_t *handle)` | Read the temperatures into `data` |
| `mlx90614_err_t mlx90614_read_dual(mlx90614_t *handle)` | The same with `object2`, for the types that have one |
| `mlx90614_err_t mlx90614_set_emissivity(mlx90614_t *handle, uint16_t emissivity)` | Set the object's emissivity in thousandths, 100 to 1000 |
| `mlx90614_err_t mlx90614_set_address(mlx90614_t *handle, uint8_t address)` | Give the chip another address, from its next power up. Takes about 25 ms |

What a `mlx90614_t` holds for you to read:

| Member | Is |
|---|---|
| `data.object` | What the sensor looks at, in hundredths of a degree Celsius, from the last read that worked, 0 before |
| `data.ambient` | The sensor's own temperature, in the same |
| `data.object2` | The second object, from `mlx90614_read_dual()` |

| Error | Means |
|---|---|
| `MLX90614_ERR_NONE` | Done |
| `MLX90614_ERR_INVALID` | A handle that is not set up, or an address or emissivity out of range |
| `MLX90614_ERR_I2C` | The chip did not answer: not there, another address, or wired wrong |
| `MLX90614_ERR_CRC` | An answer with a bit wrong: a long cable, or no pull up resistors |
| `MLX90614_ERR_SENSOR` | The chip says that its own measurement failed. Read again |
| `MLX90614_ERR_RANGE` | No object looks like this at the emissivity you set: the setting is too low |
| `MLX90614_ERR_EEPROM` | The chip's memory did not take the new address, or its emissivity is erased |

None of the functions may be called from an interrupt.

A `NULL` pointer is a bug in the calling code, so it is not returned as an error: `assert_param()` stops at it, the way the HAL does. That needs **Enable Full Assert** in CubeMX (Project Manager, Code Generator), which defines `USE_FULL_ASSERT`. Turn it on while developing, and a `NULL` lands in `assert_failed()` with the file and line. Without it, nothing checks.

What is not in it: the chip's PWM output and its limits, its filter settings, its sleep, and its serial number.

---

## 🧪 Running the tests

The tests run on your PC, not on hardware. The HAL and osal are replaced by fakes, and the chip is made up: it answers on the I2C with the check byte of the datasheet, needs the datasheet's time after its power comes up and after each write, and takes a new address only once its power has been off. It fails a test that comes too soon, or that writes anything but the address. Every temperature the chip can give is read, every bit of an answer is flipped, and the emissivity is checked against the equation in floating point. You need cmake and any C compiler, nothing else: [Unity](https://github.com/ThrowTheSwitch/Unity) is vendored into `test/unity/`, so there is nothing to install.

One command does everything:

```bash
python test/run_tests.py
```

It configures, builds and runs the suite, then tells you plainly whether it passed. The RTOS is osal's, with its own tests. Add `--clean` to start from an empty build folder.

If you prefer doing it by hand:

```bash
cmake -S test -B test/build
cmake --build test/build
ctest --test-dir test/build --output-on-failure
```

---

## ⬆️ Coming from version 1

Version 1 is kept as the release [v1.0.0](https://github.com/nimaltd/mlx90614/releases/tag/v1.0.0), for a project that stays on it.

| Was | Is now |
|---|---|
| `mlx90614.h`, `mlx90614.c`, `mlx90614Config.h` at the top | `src/mlx90614.h`, `src/mlx90614.c`, and no configuration |
| `mlx90614_init()`, with `_MLX90614_I2C` and `_MLX90614_I2C_ADDRESS` | `mlx90614_init(&thermo, &hi2c1, MLX90614_ADDRESS_DEFAULT)` |
| `mlx90614_getAmbient(&t)` and `mlx90614_getObject1(&t)`, a `float` each | `mlx90614_read(&thermo)`, then `thermo.data.ambient` and `thermo.data.object` in hundredths |
| `mlx90614_getObject2(&t)` | `mlx90614_read_dual(&thermo)`, then `thermo.data.object2` |
| `mlx90614_setUnit()` | Celsius. `object * 9 / 5 + 3200` for Fahrenheit, `object + 27315` for Kelvin |
| `mlx90614_setEmissivity(0.95f)`, into the chip | `mlx90614_set_emissivity(&thermo, 950)`, in your program |
| `mlx90614_getEmissivity()` | `thermo.data.chip_emissivity`, 65535 for 1 |
| `mlx90614_setMax()`, `setMin()`, `getMax()`, `getMin()` | Gone. They are the ends of the chip's PWM output and do nothing on the I2C |
| `mlx90614_readID()` | Gone |
| `_MLX90614_FREERTOS` | `OSAL_RTOS` in `osal_config.h` |
| `true` when it worked | `MLX90614_ERR_NONE`, which is 0. So check for it by name |

If version 1 ever wrote an emissivity into your chip, it is still there, and version 2 takes it into account.

The [changelog](CHANGELOG.md) lists what is fixed.

---

## 🛠️ Troubleshooting

**`MLX90614_ERR_I2C` from `mlx90614_init()`.** SDA and SCL the wrong way round, no pull up resistors, or another address than the one given. Then look at the speed: it has to be Standard Mode, 100 kHz.

**`MLX90614_ERR_CRC` now and then.** The cable is too long for its pull up resistors. Take smaller ones, down to 1.8k, or slow the I2C down: the chip takes any clock from 10 kHz up.

**The object reads near the room's temperature.** The sensor sees the room around it. Go closer. If the object is shiny metal, see [Emissivity](#emissivity).

**A few degrees off for some minutes.** The sensor itself warms up or cools down, from your hand or a part next to it. Its case has to be at one temperature: give it time, and keep it away from what gets warm.

## 🤝 Contributing

Bug reports and pull requests are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md) for the style rules and how to run the tests. Nothing to sign, just open a pull request.

---

## 💖 Support

I write these libraries in my own time and give them away, because good tools should be easy to get. If this one saved you an afternoon, there are two things that genuinely help:

**⭐ Star the repo.** It costs you one click, it helps other engineers find the library, and it is the main reason I keep going.

**☕ [Buy me a coffee on Ko-fi](https://ko-fi.com/nimaltd).** Any amount is a real motivation to keep writing, documenting and maintaining this work.

[![GitHub](https://img.shields.io/badge/GitHub-Follow-black?style=for-the-badge&logo=github)](https://github.com/NimaLTD)
[![YouTube](https://img.shields.io/badge/YouTube-Subscribe-red?style=for-the-badge&logo=youtube)](https://youtube.com/@nimaltd)
[![Instagram](https://img.shields.io/badge/Instagram-Follow-purple?style=for-the-badge&logo=instagram)](https://instagram.com/github.nimaltd)
[![LinkedIn](https://img.shields.io/badge/LinkedIn-Connect-blue?style=for-the-badge&logo=linkedin)](https://linkedin.com/in/nimaltd)
[![Email](https://img.shields.io/badge/Email-Contact-red?style=for-the-badge&logo=gmail)](mailto:nima.askari@gmail.com)
[![Ko-fi](https://img.shields.io/badge/Ko--fi-Support-orange?style=for-the-badge&logo=ko-fi)](https://ko-fi.com/nimaltd)

---

## 📜 License

Apache License 2.0. See [LICENSE.md](LICENSE.md).

You are free to use this in commercial and closed source products. What the license asks in return is that you keep the copyright notice and pass along the [NOTICE](NOTICE) file, so the credit travels with the code.

The test folder vendors [Unity](https://github.com/ThrowTheSwitch/Unity) under its own MIT license, kept in [test/unity/LICENSE.txt](test/unity/LICENSE.txt). It is only used for testing and is not part of what you flash to a device.
