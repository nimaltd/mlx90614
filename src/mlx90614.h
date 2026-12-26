/**
 * @file        mlx90614.h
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

#ifndef MLX90614_H
#define MLX90614_H

/*
 * ****************************************************************************************************
 * Includes
 * ****************************************************************************************************
*/

#include <stdint.h>

#include "main.h"
#include "mlx90614_version.h"

#ifdef __cplusplus
extern "C"
{
#endif

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* What every chip leaves the factory with. It is the datasheet's 0x5A in the form the
   HAL takes, one bit up. */
#define MLX90614_ADDRESS_DEFAULT    0xB4U

/*
 * ****************************************************************************************************
 * Types
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Error values returned by every function.
 */
typedef enum
{
    MLX90614_ERR_NONE    = 0, /**< Done.                                                  */
    MLX90614_ERR_INVALID = 1, /**< No init, or a value out of range.                      */
    MLX90614_ERR_I2C     = 2, /**< The chip did not answer, or the HAL refused.           */
    MLX90614_ERR_CRC     = 3, /**< An answer with a bit wrong.                            */
    MLX90614_ERR_SENSOR  = 4, /**< The chip says that its own measurement failed.         */
    MLX90614_ERR_RANGE   = 5, /**< No object looks like this at the emissivity set.       */
    MLX90614_ERR_EEPROM  = 6, /**< The chip's memory does not hold what it should.        */

} mlx90614_err_t;

/*****************************************************************************************************/
/**
 * @brief What the last read brought.
 */
typedef struct
{
    int32_t  ambient;         /**< The chip's own temperature. Hundredths of a degree
                                   Celsius, as the two below: 2437 is 24.37.          */
    int32_t  object;          /**< What it looks at.                                  */
    int32_t  object2;         /**< The second one, from mlx90614_read_dual().         */
    uint16_t chip_emissivity; /**< The emissivity the chip works with, 65535 for 1.   */

} mlx90614_data_t;

/*****************************************************************************************************/
/**
 * @brief What the library keeps for itself. Not yours to read or to change.
 */
typedef struct
{
    I2C_HandleTypeDef *hi2c;   /**< The I2C, NULL until mlx90614_init() works. */
    uint8_t           address; /**< The chip's address, as the HAL takes it.   */
    uint32_t          gain;    /**< That one over yours, 65536 for the same.   */

} mlx90614_priv_t;

/*****************************************************************************************************/
/**
 * @brief One chip. Declare one per chip and hand it to mlx90614_init().
 */
typedef struct
{
    mlx90614_data_t data; /**< What the last read brought, for you to read. */
    mlx90614_priv_t priv; /**< The library's own.                           */

} mlx90614_t;

/*
 * ****************************************************************************************************
 * Public function prototypes
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Set up one chip, and check that it answers.
 */
mlx90614_err_t mlx90614_init(mlx90614_t *handle, I2C_HandleTypeDef *hi2c, uint8_t address);

/*****************************************************************************************************/
/**
 * @brief Read the temperatures. Takes 1.1 ms at 100 kHz.
 */
mlx90614_err_t mlx90614_read(mlx90614_t *handle);

/*****************************************************************************************************/
/**
 * @brief The same with the second object, for the types that look at two: MLX90614xBx.
 */
mlx90614_err_t mlx90614_read_dual(mlx90614_t *handle);

/*****************************************************************************************************/
/**
 * @brief Set how well the object radiates, in thousandths: 950 for 0.95.
 */
mlx90614_err_t mlx90614_set_emissivity(mlx90614_t *handle, uint16_t emissivity);

/*****************************************************************************************************/
/**
 * @brief Give the chip another address, for good. It takes it once its power has been off.
 */
mlx90614_err_t mlx90614_set_address(mlx90614_t *handle, uint8_t address);

#ifdef __cplusplus
}
#endif

#endif /* MLX90614_H */
