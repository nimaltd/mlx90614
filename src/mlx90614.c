/**
 * @file        mlx90614.c
 * @brief       MLX90614 infrared thermometer, on the STM32 HAL.
 *
 * @author      Nima Askari (NimaLTD)
 * @website     https://nimaltd.com
 * @email       nima.askari@gmail.com
 * @github      https://www.github.com/nimaltd
 * @linkedin    https://www.linkedin.com/in/nimaltd
 * @youtube     https://www.youtube.com/@nimaltd
 * @instagram   https://instagram.com/github.nimaltd
 *
 * @copyright   (c) 2026 Nima Askari (NimaLTD)
 *              SPDX-License-Identifier: Apache-2.0
 *              See LICENSE.md in the project root for the full license text.
 */

/*
 * ****************************************************************************************************
 * Includes
 * ****************************************************************************************************
*/

#include "mlx90614.h"

#include <stdbool.h>
#include <stddef.h>

#include "osal.h"

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* Commands: a cell of the RAM, or of the EEPROM. */
#define MLX90614_RAM_AMBIENT        0x06U
#define MLX90614_RAM_OBJECT         0x07U
#define MLX90614_RAM_OBJECT2        0x08U
#define MLX90614_EEPROM_EMISSIVITY  0x24U
#define MLX90614_EEPROM_ADDRESS     0x2EU

/* Set in a temperature the chip could not work out. */
#define MLX90614_FLAG_ERROR         0x8000U

/* The first values are ready 250 ms after the power comes up. */
#define MLX90614_START_MS           300U

/* Erasing a cell takes 5 ms, and writing one as long. */
#define MLX90614_EEPROM_MS          10U

/* A word is 5.4 ms at 10 kHz, the slowest clock the chip takes. */
#define MLX90614_I2C_TIMEOUT_MS     20U

/* The addresses the I2C standard leaves to chips, 0x08 to 0x77, one bit up. */
#define MLX90614_ADDRESS_MIN        0x10U
#define MLX90614_ADDRESS_MAX        0xEEU
#define MLX90614_ADDRESS_READ       0x01U

/* The emissivity in thousandths. */
#define MLX90614_EMISSIVITY_MIN     100U
#define MLX90614_EMISSIVITY_MAX     1000U
#define MLX90614_GAIN_ONE           65536U

/* The chip counts 0.02 degrees from absolute zero. */
#define MLX90614_STEP               2
#define MLX90614_ZERO               (-27315)

#define MLX90614_CRC_POLY           0x07U

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static bool           mlx90614_is_address(uint8_t address);
static mlx90614_err_t mlx90614_measure(mlx90614_t *handle, bool dual);
static mlx90614_err_t mlx90614_get(const mlx90614_t *handle, uint8_t command, uint16_t *word);
static mlx90614_err_t mlx90614_get_temperature(const mlx90614_t *handle, uint8_t command,
                                               uint16_t *raw);
static mlx90614_err_t mlx90614_store(const mlx90614_t *handle, uint8_t command, uint16_t word);
static mlx90614_err_t mlx90614_correct(const mlx90614_t *handle, uint16_t ambient, uint16_t raw,
                                       int32_t *object);
static uint64_t       mlx90614_power4(uint32_t value);
static uint32_t       mlx90614_root4(uint64_t value);
static int32_t        mlx90614_celsius(uint32_t raw);
static uint8_t        mlx90614_crc(const uint8_t *data, uint8_t len);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Set up one chip, and check that it answers. Not from an interrupt.
 *
 * @param[out] handle   The chip's handle.
 * @param[in]  hi2c     An I2C CubeMX has set up, at 100 kHz.
 * @param[in]  address  The chip's address as the HAL takes it: MLX90614_ADDRESS_DEFAULT, or
 *                      the one mlx90614_set_address() gave it.
 * @return MLX90614_ERR_NONE, or the MLX90614_ERR_ value that says what went wrong.
 */
mlx90614_err_t mlx90614_init(mlx90614_t *handle, I2C_HandleTypeDef *hi2c, uint8_t address)
{
    mlx90614_err_t err = MLX90614_ERR_INVALID;

    assert_param(handle != NULL);
    assert_param(hi2c != NULL);

    /* Not set up until it has worked. */
    handle->priv.hi2c = NULL;

    /* Runs once. A check that fails breaks out to the one return at the end. */
    do
    {
        if (!mlx90614_is_address(address))
        {
            break;
        }

        handle->priv.address = address;
        handle->priv.gain    = MLX90614_GAIN_ONE;
        handle->data.ambient = 0;
        handle->data.object  = 0;
        handle->data.object2 = 0;

        /* The chip has its power from when the MCU has, or from before. */
        while (HAL_GetTick() <= MLX90614_START_MS)
        {
            osal_pause();
        }

        handle->priv.hi2c = hi2c;

        err = mlx90614_get(handle, MLX90614_EEPROM_EMISSIVITY, &handle->data.chip_emissivity);
        if (err != MLX90614_ERR_NONE)
        {
            break;
        }

        /* Erased, and never written again. What the chip works out means nothing then. */
        if (handle->data.chip_emissivity == 0U)
        {
            err = MLX90614_ERR_EEPROM;
        }
    }
    while (false);

    if (err != MLX90614_ERR_NONE)
    {
        handle->priv.hi2c = NULL;
    }

    return err;
}

/*****************************************************************************************************/
/**
 * @brief Read the chip's own temperature and the object's. Not from an interrupt.
 *
 * @param[in,out] handle  Handle from mlx90614_init(). Its temperatures change only when all
 *                        of them are good.
 * @return MLX90614_ERR_NONE, or the MLX90614_ERR_ value that says what went wrong.
 */
mlx90614_err_t mlx90614_read(mlx90614_t *handle)
{
    assert_param(handle != NULL);

    return mlx90614_measure(handle, false);
}

/*****************************************************************************************************/
/**
 * @brief The same with the second object, for the types that look at two. Not from an interrupt.
 *
 * @param[in,out] handle  Handle from mlx90614_init(). Its temperatures change only when all
 *                        of them are good.
 * @return MLX90614_ERR_NONE, or the MLX90614_ERR_ value that says what went wrong.
 */
mlx90614_err_t mlx90614_read_dual(mlx90614_t *handle)
{
    assert_param(handle != NULL);

    return mlx90614_measure(handle, true);
}

/*****************************************************************************************************/
/**
 * @brief Set how well the object radiates. Nothing goes to the chip.
 *
 * @param[in,out] handle      Handle from mlx90614_init().
 * @param[in]     emissivity  Thousandths, 100 to 1000: 950 for skin, wood or paint.
 * @return MLX90614_ERR_NONE, or MLX90614_ERR_INVALID.
 */
mlx90614_err_t mlx90614_set_emissivity(mlx90614_t *handle, uint16_t emissivity)
{
    mlx90614_err_t err = MLX90614_ERR_INVALID;
    uint32_t       gain;

    assert_param(handle != NULL);

    if ((handle->priv.hi2c != NULL) && (emissivity >= MLX90614_EMISSIVITY_MIN) &&
        (emissivity <= MLX90614_EMISSIVITY_MAX))
    {
        /* The chip's 1 is 65535, and the gain's is 65536. */
        gain = ((handle->data.chip_emissivity * 1000U) + (emissivity / 2U)) / emissivity;
        gain = gain + ((gain + 0x8000U) >> 16U);

        handle->priv.gain = gain;
        err               = MLX90614_ERR_NONE;
    }

    return err;
}

/*****************************************************************************************************/
/**
 * @brief Give the chip another address, for good. Takes about 25 ms. Not from an interrupt.
 *
 * @param[in] handle   Handle from mlx90614_init(). It is good until the chip's power goes
 *                     off. After that, mlx90614_init() takes the new address.
 * @param[in] address  The new address as the HAL takes it: even, from 0x10 to 0xEE.
 * @return MLX90614_ERR_NONE, or the MLX90614_ERR_ value that says what went wrong. Then call
 *         it again before the power goes off, as the old address may be erased already.
 */
mlx90614_err_t mlx90614_set_address(mlx90614_t *handle, uint8_t address)
{
    mlx90614_err_t err  = MLX90614_ERR_INVALID;
    uint16_t       cell = 0U;

    assert_param(handle != NULL);

    /* Runs once. A check that fails breaks out to the one return at the end. */
    do
    {
        if ((handle->priv.hi2c == NULL) || !mlx90614_is_address(address))
        {
            break;
        }

        /* The high byte is Melexis's own, and stays as it is. */
        err = mlx90614_get(handle, MLX90614_EEPROM_ADDRESS, &cell);
        if (err != MLX90614_ERR_NONE)
        {
            break;
        }

        /* A cell takes a value only after it is erased, by writing 0. */
        err = mlx90614_store(handle, MLX90614_EEPROM_ADDRESS, 0U);
        if (err != MLX90614_ERR_NONE)
        {
            break;
        }

        /* The chip has the address as the datasheet writes it, with no bit for reading. */
        cell = (uint16_t)((cell & 0xFF00U) | (address >> 1U));
        err  = mlx90614_store(handle, MLX90614_EEPROM_ADDRESS, cell);
    }
    while (false);

    return err;
}

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Whether a chip can have an address.
 *
 * @param[in] address  As the HAL takes it.
 * @return true when it can.
 */
static bool mlx90614_is_address(uint8_t address)
{
    return (address >= MLX90614_ADDRESS_MIN) && (address <= MLX90614_ADDRESS_MAX) &&
           ((address & MLX90614_ADDRESS_READ) == 0U);
}

/*****************************************************************************************************/
/**
 * @brief Read the temperatures, all or none.
 *
 * @param[in,out] handle  Handle from mlx90614_init().
 * @param[in]     dual    The second object too. A chip cannot be asked whether it has one:
 *                        the types with a C say so as well, and have none.
 * @return MLX90614_ERR_NONE, or the MLX90614_ERR_ value that says what went wrong.
 */
static mlx90614_err_t mlx90614_measure(mlx90614_t *handle, bool dual)
{
    mlx90614_err_t err     = MLX90614_ERR_INVALID;
    uint16_t       ambient = 0U;
    uint16_t       raw     = 0U;
    uint16_t       raw2    = 0U;
    int32_t        object  = 0;
    int32_t        object2 = handle->data.object2;

    /* Runs once. A check that fails breaks out to the one return at the end. */
    do
    {
        if (handle->priv.hi2c == NULL)
        {
            break;
        }

        err = mlx90614_get_temperature(handle, MLX90614_RAM_AMBIENT, &ambient);
        if (err != MLX90614_ERR_NONE)
        {
            break;
        }

        err = mlx90614_get_temperature(handle, MLX90614_RAM_OBJECT, &raw);
        if (err != MLX90614_ERR_NONE)
        {
            break;
        }

        err = mlx90614_correct(handle, ambient, raw, &object);
        if (err != MLX90614_ERR_NONE)
        {
            break;
        }

        if (dual)
        {
            err = mlx90614_get_temperature(handle, MLX90614_RAM_OBJECT2, &raw2);
            if (err != MLX90614_ERR_NONE)
            {
                break;
            }

            err = mlx90614_correct(handle, ambient, raw2, &object2);
            if (err != MLX90614_ERR_NONE)
            {
                break;
            }
        }

        handle->data.ambient = mlx90614_celsius(ambient);
        handle->data.object  = object;
        handle->data.object2 = object2;
    }
    while (false);

    return err;
}

/*****************************************************************************************************/
/**
 * @brief Read a word, and check it.
 *
 * @param[in]  handle   Handle with hi2c and address set.
 * @param[in]  command  The cell.
 * @param[out] word     What it holds. Not touched unless all is good.
 * @return MLX90614_ERR_NONE, MLX90614_ERR_I2C or MLX90614_ERR_CRC.
 */
static mlx90614_err_t mlx90614_get(const mlx90614_t *handle, uint8_t command, uint16_t *word)
{
    mlx90614_err_t err = MLX90614_ERR_I2C;
    uint8_t        frame[6];

    /* The check byte counts all that goes over the bus, so the addresses too. */
    frame[0] = handle->priv.address;
    frame[1] = command;
    frame[2] = handle->priv.address | MLX90614_ADDRESS_READ;

    if (HAL_I2C_Mem_Read(handle->priv.hi2c, handle->priv.address, command, I2C_MEMADD_SIZE_8BIT,
                         &frame[3], 3U, MLX90614_I2C_TIMEOUT_MS) == HAL_OK)
    {
        if (mlx90614_crc(frame, 5U) == frame[5])
        {
            *word = (uint16_t)(frame[3] | ((uint16_t)frame[4] << 8U));
            err   = MLX90614_ERR_NONE;
        }
        else
        {
            err = MLX90614_ERR_CRC;
        }
    }

    return err;
}

/*****************************************************************************************************/
/**
 * @brief Read a temperature.
 *
 * @param[in]  handle   Handle with hi2c and address set.
 * @param[in]  command  Its cell.
 * @param[out] raw      In steps of 0.02 K.
 * @return MLX90614_ERR_NONE, MLX90614_ERR_I2C, MLX90614_ERR_CRC or MLX90614_ERR_SENSOR.
 */
static mlx90614_err_t mlx90614_get_temperature(const mlx90614_t *handle, uint8_t command,
                                               uint16_t *raw)
{
    mlx90614_err_t err = mlx90614_get(handle, command, raw);

    if ((err == MLX90614_ERR_NONE) && ((*raw & MLX90614_FLAG_ERROR) != 0U))
    {
        err = MLX90614_ERR_SENSOR;
    }

    return err;
}

/*****************************************************************************************************/
/**
 * @brief Write a cell of the EEPROM, wait for it, and read it back.
 *
 * @param[in] handle   Handle with hi2c and address set.
 * @param[in] command  The cell.
 * @param[in] word     0 to erase it, or what an erased one is to hold.
 * @return MLX90614_ERR_NONE, MLX90614_ERR_I2C, MLX90614_ERR_CRC or MLX90614_ERR_EEPROM.
 */
static mlx90614_err_t mlx90614_store(const mlx90614_t *handle, uint8_t command, uint16_t word)
{
    mlx90614_err_t err  = MLX90614_ERR_I2C;
    uint16_t       back = 0U;
    uint32_t       start;
    uint8_t        frame[5];

    frame[0] = handle->priv.address;
    frame[1] = command;
    frame[2] = (uint8_t)word;
    frame[3] = (uint8_t)(word >> 8U);
    frame[4] = mlx90614_crc(frame, 4U);

    if (HAL_I2C_Mem_Write(handle->priv.hi2c, handle->priv.address, command, I2C_MEMADD_SIZE_8BIT,
                          &frame[2], 3U, MLX90614_I2C_TIMEOUT_MS) == HAL_OK)
    {
        start = HAL_GetTick();
        while ((HAL_GetTick() - start) <= MLX90614_EEPROM_MS)
        {
            osal_pause();
        }

        err = mlx90614_get(handle, command, &back);
        if ((err == MLX90614_ERR_NONE) && (back != word))
        {
            err = MLX90614_ERR_EEPROM;
        }
    }

    return err;
}

/*****************************************************************************************************/
/**
 * @brief The object's temperature at the emissivity set.
 *
 * @param[in]  handle   Handle with its gain set.
 * @param[in]  ambient  The chip's own temperature, in steps of 0.02 K.
 * @param[in]  raw      The object's as the chip has it, in the same.
 * @param[out] object   Hundredths of a degree Celsius.
 * @return MLX90614_ERR_NONE, or MLX90614_ERR_RANGE.
 */
static mlx90614_err_t mlx90614_correct(const mlx90614_t *handle, uint16_t ambient, uint16_t raw,
                                       int32_t *object)
{
    mlx90614_err_t err      = MLX90614_ERR_NONE;
    uint64_t       ambient4 = mlx90614_power4(ambient);
    uint64_t       raw4     = mlx90614_power4(raw);
    uint64_t       object4  = 0U;
    uint64_t       change;

    /* What the chip sees is emissivity * (object^4 - ambient^4). It divided that by its own
       emissivity, and the gain makes it yours. A raw value has 15 bits, so its fourth power
       has 60, and with a gain of 10 at most the product stays below 2^64. */
    if (raw >= ambient)
    {
        change  = ((raw4 - ambient4) >> 16U) * handle->priv.gain;
        object4 = ambient4 + change;
    }
    else
    {
        change = ((ambient4 - raw4) >> 16U) * handle->priv.gain;

        /* It would have to be colder than absolute zero. */
        if (change < ambient4)
        {
            object4 = ambient4 - change;
        }
        else
        {
            err = MLX90614_ERR_RANGE;
        }
    }

    *object = mlx90614_celsius(mlx90614_root4(object4));

    return err;
}

/*****************************************************************************************************/
/**
 * @brief The fourth power.
 *
 * @param[in] value  Up to 65535.
 * @return value ^ 4.
 */
static uint64_t mlx90614_power4(uint32_t value)
{
    uint32_t square = value * value;

    return (uint64_t)square * square;
}

/*****************************************************************************************************/
/**
 * @brief The fourth root, to the nearest.
 *
 * @param[in] value  Up to 58000 ^ 4.
 * @return The number whose fourth power is nearest to it.
 */
static uint32_t mlx90614_root4(uint64_t value)
{
    uint32_t root = 0U;
    uint32_t bit;

    /* A bit at a time from the top, each kept while the power is not past the value. */
    for (bit = 0x8000U; bit != 0U; bit = bit >> 1U)
    {
        if (mlx90614_power4(root | bit) <= value)
        {
            root = root | bit;
        }
    }

    if ((mlx90614_power4(root + 1U) - value) < (value - mlx90614_power4(root)))
    {
        root = root + 1U;
    }

    return root;
}

/*****************************************************************************************************/
/**
 * @brief The chip's steps as degrees.
 *
 * @param[in] raw  Steps of 0.02 K.
 * @return Hundredths of a degree Celsius.
 */
static int32_t mlx90614_celsius(uint32_t raw)
{
    return ((int32_t)raw * MLX90614_STEP) + MLX90614_ZERO;
}

/*****************************************************************************************************/
/**
 * @brief The check byte SMBus puts at the end, a CRC-8.
 *
 * @param[in] data  The bytes that went over the bus.
 * @param[in] len   How many.
 * @return Their check byte.
 */
static uint8_t mlx90614_crc(const uint8_t *data, uint8_t len)
{
    uint8_t crc = 0U;
    uint8_t i;
    uint8_t bit;

    for (i = 0U; i < len; i++)
    {
        crc = crc ^ data[i];

        for (bit = 0U; bit < 8U; bit++)
        {
            crc = (uint8_t)((crc << 1U) ^ (((crc & 0x80U) != 0U) ? MLX90614_CRC_POLY : 0U));
        }
    }

    return crc;
}
