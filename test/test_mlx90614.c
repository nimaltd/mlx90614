/**
 * @file        test_mlx90614.c
 * @brief       Host tests of mlx90614, with a chip of their own on the I2C.
 *
 * @author      Nima Askari (NimaLTD)
 * @website     https://nimaltd.com
 * @email       nima.askari@gmail.com
 * @github      https://www.github.com/nimaltd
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

#include <math.h>
#include <setjmp.h>
#include <stdbool.h>
#include <string.h>

#include "mlx90614.h"
#include "osal.h"
#include "unity.h"

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* The datasheet's 0x5A. */
#define CHIP                0x5AU
#define CHIP_CELL           0xBE5AU

/* The cells, as the datasheet numbers them. */
#define RAM_AMBIENT         0x06U
#define RAM_OBJECT          0x07U
#define RAM_OBJECT2         0x08U
#define EE_EMISSIVITY       0x04U
#define EE_ADDRESS          0x0EU

/* A bit at 100 kHz. */
#define BIT_US              10U

/* How long the chip needs after a write, with what Melexis adds to be safe, and before its
   first values. */
#define STORE_US            10000U
#define START_US            300000U

/* No fault: the transfer does not come. */
#define NEVER               0xFFFFFFFFU

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

/* The clock, in microseconds. */
static uint64_t          now;
static bool              has_rtos;
static uint32_t          pauses;

/* The chip. */
static uint16_t          ram[32];
static uint16_t          eeprom[32];
static uint8_t           chip_address;
static uint64_t          busy_until;

/* The bus. */
static I2C_HandleTypeDef i2c;
static uint32_t          transfers;
static uint32_t          writes;
static uint32_t          refuse_at;
static uint32_t          lose_at;
static uint32_t          flip_at;
static uint32_t          flip_bit;

static jmp_buf           assert_jump;
static bool              assert_wanted;

static mlx90614_t        chip;

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static uint8_t  pec(const uint8_t *data, uint32_t len);
static void     chip_power(void);
static bool     chip_reached(I2C_HandleTypeDef *hi2c, uint16_t address, uint16_t command,
                             uint16_t size, uint16_t len, uint32_t timeout);
static uint16_t raw_of(double celsius);
static void     begin(void);
static void     good(mlx90614_err_t err);
static double   object_of(uint16_t ambient, uint16_t raw, double chip_e, double e);
static void     check_same(const mlx90614_t *before);

/*
 * ****************************************************************************************************
 * The HAL and osal
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief The ms since start up.
 *
 * @return The tick.
 */
uint32_t HAL_GetTick(void)
{
    now++;

    return (uint32_t)(now / 1000U);
}

/*****************************************************************************************************/
/**
 * @brief Bare metal nothing, or a sleep to the next tick.
 */
void osal_pause(void)
{
    pauses++;

    if (has_rtos)
    {
        now += 1000U - (now % 1000U);
    }
}

/*****************************************************************************************************/
/**
 * @brief Read a cell: the address, the command, the address again, two bytes and their check.
 *
 * @param[in]  hi2c        The I2C.
 * @param[in]  DevAddress  Its address, one bit up.
 * @param[in]  MemAddress  The command.
 * @param[in]  MemAddSize  8 bits.
 * @param[out] pData       What comes.
 * @param[in]  Size        3.
 * @param[in]  Timeout     In ms.
 * @return HAL_OK, or HAL_ERROR.
 */
HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef *hi2c, uint16_t DevAddress,
                                   uint16_t MemAddress, uint16_t MemAddSize, uint8_t *pData,
                                   uint16_t Size, uint32_t Timeout)
{
    HAL_StatusTypeDef status = HAL_ERROR;
    uint8_t           bytes[6];
    uint16_t          word;

    if (chip_reached(hi2c, DevAddress, MemAddress, MemAddSize, Size, Timeout))
    {
        word     = ((MemAddress & 0x20U) != 0U) ? eeprom[MemAddress & 0x1FU]
                                                : ram[MemAddress & 0x1FU];
        bytes[0] = (uint8_t)(chip_address << 1U);
        bytes[1] = (uint8_t)MemAddress;
        bytes[2] = (uint8_t)((chip_address << 1U) | 1U);
        bytes[3] = (uint8_t)(word & 0xFFU);
        bytes[4] = (uint8_t)(word >> 8U);
        bytes[5] = pec(bytes, 5U);
        now += 54U * BIT_US;

        if (transfers == flip_at)
        {
            bytes[3U + (flip_bit / 8U)] ^= (uint8_t)(1U << (flip_bit % 8U));
        }

        memcpy(pData, &bytes[3], 3U);
        status = HAL_OK;
    }

    return status;
}

/*****************************************************************************************************/
/**
 * @brief Write a cell: the address, the command, two bytes and their check.
 *
 * @param[in] hi2c        The I2C.
 * @param[in] DevAddress  Its address, one bit up.
 * @param[in] MemAddress  The command.
 * @param[in] MemAddSize  8 bits.
 * @param[in] pData       What goes.
 * @param[in] Size        3.
 * @param[in] Timeout     In ms.
 * @return HAL_OK, or HAL_ERROR.
 */
HAL_StatusTypeDef HAL_I2C_Mem_Write(I2C_HandleTypeDef *hi2c, uint16_t DevAddress,
                                    uint16_t MemAddress, uint16_t MemAddSize, uint8_t *pData,
                                    uint16_t Size, uint32_t Timeout)
{
    HAL_StatusTypeDef status = HAL_ERROR;
    uint8_t           bytes[4];
    uint16_t          word;

    if (chip_reached(hi2c, DevAddress, MemAddress, MemAddSize, Size, Timeout))
    {
        /* No other cell is anybody's to write: the factory's calibration goes with it. */
        TEST_ASSERT_EQUAL_HEX16(0x20U | EE_ADDRESS, MemAddress);

        bytes[0] = (uint8_t)DevAddress;
        bytes[1] = (uint8_t)MemAddress;
        bytes[2] = pData[0];
        bytes[3] = pData[1];
        now += 45U * BIT_US;
        writes++;

        /* The chip answers a wrong check byte with a NACK. */
        if (pec(bytes, 4U) == pData[2])
        {
            word = (uint16_t)(pData[0] | (pData[1] << 8U));

            /* A cell that is not erased keeps the bits it had. One that is lost does nothing. */
            if (transfers != lose_at)
            {
                eeprom[EE_ADDRESS] = (word == 0U) ? 0U : (uint16_t)(eeprom[EE_ADDRESS] | word);
            }

            busy_until = now + STORE_US;
            status     = HAL_OK;
        }
    }

    return status;
}

/*****************************************************************************************************/
/**
 * @brief Where a failed assert_param lands: back in the test that wants it.
 *
 * @param[in] file  Not used.
 * @param[in] line  Not used.
 */
void assert_failed(uint8_t *file, uint32_t line)
{
    (void)file;
    (void)line;
    TEST_ASSERT_TRUE_MESSAGE(assert_wanted, "assert_param failed");
    longjmp(assert_jump, 1);
}

/*
 * ****************************************************************************************************
 * Helpers
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief The check byte, by dividing the message as one long number.
 *
 * @param[in] data  The bytes.
 * @param[in] len   How many.
 * @return What is left.
 */
static uint8_t pec(const uint8_t *data, uint32_t len)
{
    uint32_t rest = 0U;

    /* Eight zeros go in after the message. */
    for (uint32_t bit = 0U; bit < ((len + 1U) * 8U); bit++)
    {
        uint32_t next = (bit < (len * 8U)) ? ((data[bit / 8U] >> (7U - (bit % 8U))) & 1U) : 0U;

        rest = (rest << 1U) | next;

        if ((rest & 0x100U) != 0U)
        {
            rest ^= 0x107U;
        }
    }

    return (uint8_t)rest;
}

/*****************************************************************************************************/
/**
 * @brief Take the chip's power away and give it back. It reads its address now, and only now.
 */
static void chip_power(void)
{
    chip_address = (uint8_t)(eeprom[EE_ADDRESS] & 0x7FU);
    busy_until   = now;
}

/*****************************************************************************************************/
/**
 * @brief A transfer begins. See that it is one the chip takes.
 *
 * @param[in] hi2c     The I2C.
 * @param[in] address  The address, one bit up.
 * @param[in] command  The command.
 * @param[in] size     Of the command.
 * @param[in] len      Bytes after it.
 * @param[in] timeout  In ms.
 * @return true when the chip answers.
 */
static bool chip_reached(I2C_HandleTypeDef *hi2c, uint16_t address, uint16_t command,
                         uint16_t size, uint16_t len, uint32_t timeout)
{
    TEST_ASSERT_EQUAL_PTR(&i2c, hi2c);
    TEST_ASSERT_EQUAL_UINT16(I2C_MEMADD_SIZE_8BIT, size);
    TEST_ASSERT_EQUAL_UINT16(3U, len);
    TEST_ASSERT_TRUE(command < 0x40U);

    /* 54 bits at 10 kHz, and not for ever. */
    TEST_ASSERT_TRUE((timeout > 6U) && (timeout < 100U));

    TEST_ASSERT_TRUE_MESSAGE(now >= busy_until, "the chip still writes");
    TEST_ASSERT_TRUE_MESSAGE(now >= START_US, "the chip has no values yet");

    transfers++;

    return ((address >> 1U) == chip_address) && (transfers != refuse_at);
}

/*****************************************************************************************************/
/**
 * @brief A temperature as the chip has it.
 *
 * @param[in] celsius  In degrees.
 * @return Steps of 0.02 K.
 */
static uint16_t raw_of(double celsius)
{
    return (uint16_t)lround((celsius + 273.15) * 50.0);
}

/*****************************************************************************************************/
/**
 * @brief Init the chip. It has to work.
 */
static void begin(void)
{
    good(mlx90614_init(&chip, &i2c, MLX90614_ADDRESS_DEFAULT));
    transfers = 0U;
}

/*****************************************************************************************************/
/**
 * @brief See that a call worked.
 *
 * @param[in] err  What it returned.
 */
static void good(mlx90614_err_t err)
{
    TEST_ASSERT_EQUAL(MLX90614_ERR_NONE, err);
}

/*****************************************************************************************************/
/**
 * @brief The object's temperature, in floating point.
 *
 * @param[in] ambient  Steps of 0.02 K.
 * @param[in] raw      Steps of 0.02 K.
 * @param[in] chip_e   The emissivity the chip has.
 * @param[in] e        The object's.
 * @return Hundredths of a degree, or below absolute zero when there is none.
 */
static double object_of(uint16_t ambient, uint16_t raw, double chip_e, double e)
{
    double ambient4 = pow(ambient, 4.0);
    double object4  = ambient4 + (((pow(raw, 4.0) - ambient4) * chip_e) / e);

    return (object4 <= 0.0) ? -30000.0 : ((pow(object4, 0.25) * 2.0) - 27315.0);
}

/*****************************************************************************************************/
/**
 * @brief See that a read that failed has changed nothing.
 *
 * @param[in] before  The handle as it was.
 */
static void check_same(const mlx90614_t *before)
{
    TEST_ASSERT_EQUAL_INT32(before->data.ambient, chip.data.ambient);
    TEST_ASSERT_EQUAL_INT32(before->data.object, chip.data.object);
    TEST_ASSERT_EQUAL_INT32(before->data.object2, chip.data.object2);
    TEST_ASSERT_EQUAL_PTR(&i2c, chip.priv.hi2c);
}

/*****************************************************************************************************/
/**
 * @brief A chip as it comes from the factory, on for a second, at 25 degrees.
 */
void setUp(void)
{
    now           = 1000000U;
    has_rtos      = false;
    pauses        = 0U;
    transfers     = 0U;
    writes        = 0U;
    refuse_at     = NEVER;
    lose_at       = NEVER;
    flip_at       = NEVER;
    flip_bit      = 0U;
    assert_wanted = false;

    memset(ram, 0, sizeof(ram));
    memset(eeprom, 0, sizeof(eeprom));
    memset(&chip, 0, sizeof(chip));
    eeprom[EE_EMISSIVITY] = 0xFFFFU;
    eeprom[EE_ADDRESS]    = CHIP_CELL;
    ram[RAM_AMBIENT]      = raw_of(25.0);
    ram[RAM_OBJECT]       = raw_of(25.0);
    chip_power();
}

/*****************************************************************************************************/
/**
 * @brief Nothing to put away.
 */
void tearDown(void)
{
}

/*
 * ****************************************************************************************************
 * Tests
 * ****************************************************************************************************
*/

static void test_the_check_byte(void)
{
    /* The datasheet's own two. */
    static const uint8_t reads[] = { 0xB4, 0x07, 0xB5, 0xD2, 0x3A };
    static const uint8_t wrote[] = { 0xB4, 0x22, 0x07, 0xC8 };

    TEST_ASSERT_EQUAL_HEX8(0x30, pec(reads, 5U));
    TEST_ASSERT_EQUAL_HEX8(0x48, pec(wrote, 4U));

    /* And 0x3AD2 is 15058 steps of 0.02 K, 301.16 K. */
    ram[RAM_OBJECT] = 0x3AD2U;
    begin();
    good(mlx90614_read(&chip));
    TEST_ASSERT_EQUAL_INT32(2801, chip.data.object);
}

static void test_init(void)
{
    /* Whatever was in the handle before. */
    memset(&chip, 0xFF, sizeof(chip));
    good(mlx90614_init(&chip, &i2c, MLX90614_ADDRESS_DEFAULT));
    TEST_ASSERT_EQUAL_PTR(&i2c, chip.priv.hi2c);
    TEST_ASSERT_EQUAL_HEX8(0xB4, chip.priv.address);
    TEST_ASSERT_EQUAL_HEX16(0xFFFFU, chip.data.chip_emissivity);
    TEST_ASSERT_EQUAL_INT32(0, chip.data.ambient);
    TEST_ASSERT_EQUAL_INT32(0, chip.data.object);
    TEST_ASSERT_EQUAL_INT32(0, chip.data.object2);
    TEST_ASSERT_EQUAL_UINT32(0U, pauses);

    TEST_ASSERT_EQUAL_UINT32(0U, writes);
}

static void test_init_waits_for_the_first_values(void)
{
    /* The model fails a transfer that comes too soon. */
    now = 0U;
    chip_power();
    good(mlx90614_init(&chip, &i2c, MLX90614_ADDRESS_DEFAULT));
    TEST_ASSERT_TRUE(pauses > 1000U);
    TEST_ASSERT_TRUE(now < 303000U);

    /* With an RTOS the others run meanwhile, a tick at a time. */
    now      = 0U;
    pauses   = 0U;
    has_rtos = true;
    good(mlx90614_init(&chip, &i2c, MLX90614_ADDRESS_DEFAULT));
    TEST_ASSERT_UINT32_WITHIN(2U, 300U, pauses);
}

static void test_init_that_fails(void)
{
    static const uint8_t wrong[] = { 0x00, 0x01, 0x0E, 0x0F, 0x5A | 1, 0xB5, 0xF0, 0xFE, 0xFF };

    for (uint32_t i = 0U; i < sizeof(wrong); i++)
    {
        memset(&chip, 0xFF, sizeof(chip));
        TEST_ASSERT_EQUAL(MLX90614_ERR_INVALID, mlx90614_init(&chip, &i2c, wrong[i]));
        TEST_ASSERT_NULL(chip.priv.hi2c);
    }

    TEST_ASSERT_EQUAL_UINT32(0U, transfers);

    /* Nobody there. */
    TEST_ASSERT_EQUAL(MLX90614_ERR_I2C, mlx90614_init(&chip, &i2c, 0xB6U));
    TEST_ASSERT_NULL(chip.priv.hi2c);

    memset(&chip, 0, sizeof(chip));
    transfers = 0U;
    refuse_at = 1U;
    TEST_ASSERT_EQUAL(MLX90614_ERR_I2C, mlx90614_init(&chip, &i2c, MLX90614_ADDRESS_DEFAULT));
    TEST_ASSERT_NULL(chip.priv.hi2c);
    refuse_at = NEVER;
    transfers = 0U;
    flip_at   = 1U;
    TEST_ASSERT_EQUAL(MLX90614_ERR_CRC, mlx90614_init(&chip, &i2c, MLX90614_ADDRESS_DEFAULT));
    TEST_ASSERT_NULL(chip.priv.hi2c);
    flip_at = NEVER;

    /* An emissivity of 0 is a cell somebody erased. */
    eeprom[EE_EMISSIVITY] = 0U;
    TEST_ASSERT_EQUAL(MLX90614_ERR_EEPROM, mlx90614_init(&chip, &i2c, MLX90614_ADDRESS_DEFAULT));

    /* None of the others does anything then. */
    transfers = 0U;
    TEST_ASSERT_EQUAL(MLX90614_ERR_INVALID, mlx90614_read(&chip));
    TEST_ASSERT_EQUAL(MLX90614_ERR_INVALID, mlx90614_read_dual(&chip));
    TEST_ASSERT_EQUAL(MLX90614_ERR_INVALID, mlx90614_set_emissivity(&chip, 950U));
    TEST_ASSERT_EQUAL(MLX90614_ERR_INVALID, mlx90614_set_address(&chip, 0xB6U));
    TEST_ASSERT_EQUAL_UINT32(0U, transfers);
}

static void test_every_temperature(void)
{
    uint64_t start;

    begin();

    /* As the chip has them, from -70.01 to 382.19 degrees, to the last hundredth. */
    for (uint32_t raw = 0x27ADU; raw <= 0x7FFFU; raw++)
    {
        ram[RAM_OBJECT]  = (uint16_t)raw;
        ram[RAM_AMBIENT] = (uint16_t)(0x7FFFU + 0x27ADU - raw);
        good(mlx90614_read(&chip));
        TEST_ASSERT_EQUAL_INT32(((int32_t)raw * 2) - 27315, chip.data.object);
        TEST_ASSERT_EQUAL_INT32(((0x7FFF + 0x27AD - (int32_t)raw) * 2) - 27315, chip.data.ambient);
    }

    TEST_ASSERT_EQUAL_INT32(38219, chip.data.object);
    TEST_ASSERT_EQUAL_INT32(-7001, chip.data.ambient);
    TEST_ASSERT_EQUAL_INT32(0, chip.data.object2);
    TEST_ASSERT_EQUAL_UINT32(0U, pauses);

    /* Two words, and no more. */
    transfers = 0U;
    start     = now;
    good(mlx90614_read(&chip));
    TEST_ASSERT_EQUAL_UINT32(2U, transfers);
    TEST_ASSERT_TRUE((now - start) < 1100U);
}

static void test_two_objects(void)
{
    begin();
    ram[RAM_AMBIENT] = 14708U;
    ram[RAM_OBJECT]  = 15488U;
    ram[RAM_OBJECT2] = 13041U;
    good(mlx90614_read_dual(&chip));
    TEST_ASSERT_EQUAL_INT32(2101, chip.data.ambient);
    TEST_ASSERT_EQUAL_INT32(3661, chip.data.object);
    TEST_ASSERT_EQUAL_INT32(-1233, chip.data.object2);
    TEST_ASSERT_EQUAL_UINT32(3U, transfers);

    /* A chip with one may have anything there, and the plain read does not look. */
    ram[RAM_OBJECT]  = 15489U;
    ram[RAM_OBJECT2] = 0x8000U;
    good(mlx90614_read(&chip));
    TEST_ASSERT_EQUAL_INT32(3663, chip.data.object);
    TEST_ASSERT_EQUAL_INT32(-1233, chip.data.object2);
}

static void test_a_read_that_fails(void)
{
    mlx90614_t before;

    ram[RAM_OBJECT2] = raw_of(30.0);
    begin();
    good(mlx90614_read_dual(&chip));
    before = chip;

    ram[RAM_AMBIENT] = 16158U;
    ram[RAM_OBJECT]  = 16658U;
    ram[RAM_OBJECT2] = 17158U;

    for (uint32_t at = 1U; at <= 3U; at++)
    {
        static const uint8_t cells[] = { RAM_AMBIENT, RAM_OBJECT, RAM_OBJECT2 };

        transfers = 0U;
        refuse_at = at;
        TEST_ASSERT_EQUAL(MLX90614_ERR_I2C, mlx90614_read_dual(&chip));
        TEST_ASSERT_EQUAL_UINT32(at, transfers);
        check_same(&before);
        refuse_at = NEVER;

        /* Any one bit wrong, in the value or in the check byte. */
        for (flip_bit = 0U; flip_bit < 24U; flip_bit++)
        {
            transfers = 0U;
            flip_at   = at;
            TEST_ASSERT_EQUAL(MLX90614_ERR_CRC, mlx90614_read_dual(&chip));
            check_same(&before);
        }

        flip_at = NEVER;

        /* The chip says that it could not. */
        ram[cells[at - 1U]] |= 0x8000U;
        TEST_ASSERT_EQUAL(MLX90614_ERR_SENSOR, mlx90614_read_dual(&chip));
        check_same(&before);
        ram[cells[at - 1U]] &= 0x7FFFU;
    }

    good(mlx90614_read_dual(&chip));
    TEST_ASSERT_EQUAL_INT32(5001, chip.data.ambient);
    TEST_ASSERT_EQUAL_INT32(6001, chip.data.object);
    TEST_ASSERT_EQUAL_INT32(7001, chip.data.object2);
}

static void test_emissivity(void)
{
    /* Steel at 80 degrees in a room of 20, with an emissivity of 0.3. */
    double ambient4 = pow(293.15, 4.0);
    double seen     = pow(ambient4 + (0.3 * (pow(353.15, 4.0) - ambient4)), 0.25) - 273.15;

    begin();
    ram[RAM_AMBIENT] = raw_of(20.0);
    ram[RAM_OBJECT]  = raw_of(seen);
    good(mlx90614_read(&chip));
    TEST_ASSERT_INT32_WITHIN(150, 4130, chip.data.object);
    good(mlx90614_set_emissivity(&chip, 300U));
    good(mlx90614_read(&chip));
    TEST_ASSERT_INT32_WITHIN(4, 8000, chip.data.object);
    TEST_ASSERT_INT32_WITHIN(1, 2000, chip.data.ambient);

    /* Back to the chip's own. */
    good(mlx90614_set_emissivity(&chip, 1000U));
    good(mlx90614_read(&chip));
    TEST_ASSERT_EQUAL_INT32((raw_of(seen) * 2) - 27315, chip.data.object);

    /* Out of range, and the one before stays. */
    good(mlx90614_set_emissivity(&chip, 300U));
    TEST_ASSERT_EQUAL(MLX90614_ERR_INVALID, mlx90614_set_emissivity(&chip, 0U));
    TEST_ASSERT_EQUAL(MLX90614_ERR_INVALID, mlx90614_set_emissivity(&chip, 99U));
    TEST_ASSERT_EQUAL(MLX90614_ERR_INVALID, mlx90614_set_emissivity(&chip, 1001U));
    good(mlx90614_read(&chip));
    TEST_ASSERT_INT32_WITHIN(4, 8000, chip.data.object);
    good(mlx90614_set_emissivity(&chip, 100U));
    TEST_ASSERT_EQUAL_UINT32(0U, writes);
}

static void test_emissivity_everywhere(void)
{
    static const uint16_t chips[] = { 0xFFFFU, 0xF333U, 0x8000U, 0x199AU };

    for (uint32_t c = 0U; c < 4U; c++)
    {
        eeprom[EE_EMISSIVITY] = chips[c];
        begin();

        /* As the chip has it until told otherwise. */
        ram[RAM_OBJECT]  = 20000U;
        ram[RAM_OBJECT2] = 11000U;
        good(mlx90614_read_dual(&chip));
        TEST_ASSERT_EQUAL_INT32(12685, chip.data.object);
        TEST_ASSERT_EQUAL_INT32(-5315, chip.data.object2);

        for (uint32_t e = 100U; e <= 1000U; e += 7U)
        {
            good(mlx90614_set_emissivity(&chip, (uint16_t)e));

            for (uint32_t ambient = 0x2D00U; ambient < 0x4E00U; ambient += 811U)
            {
                for (uint32_t raw = 0x27ADU; raw <= 0x7FFFU; raw += 389U)
                {
                    double want  = object_of((uint16_t)ambient, (uint16_t)raw, chips[c] / 65535.0,
                                             e / 1000.0);
                    double want2 = object_of((uint16_t)ambient, 0x7FFFU, chips[c] / 65535.0,
                                             e / 1000.0);
                    mlx90614_err_t err;

                    ram[RAM_AMBIENT] = (uint16_t)ambient;
                    ram[RAM_OBJECT]  = (uint16_t)raw;
                    ram[RAM_OBJECT2] = 0x7FFFU;
                    err              = mlx90614_read_dual(&chip);

                    /* A hair above absolute zero is anybody's guess. */
                    if (want < -27315.0)
                    {
                        TEST_ASSERT_EQUAL(MLX90614_ERR_RANGE, err);
                    }
                    else if (want > -20000.0)
                    {
                        /* Half a step of the chip and a hair, or a whole one for a chip that
                           is not as the factory made it. Below the -70 degrees it is made
                           for, the fourth root is steep. */
                        double most = (c == 0U) ? 1.3 : 2.0;

                        good(err);
                        TEST_ASSERT_TRUE(fabs(chip.data.object - want) <
                                         ((want > -7001.0) ? most : 15.0));
                        TEST_ASSERT_TRUE(fabs(chip.data.object2 - want2) < most);
                    }
                    else
                    {
                        /* Nothing to say. */
                    }
                }
            }
        }
    }
}

static void test_no_object_looks_like_this(void)
{
    mlx90614_t before;

    ram[RAM_OBJECT2] = raw_of(25.0);
    begin();
    good(mlx90614_set_emissivity(&chip, 100U));
    good(mlx90614_read_dual(&chip));
    before = chip;

    /* 60 degrees colder than the chip, and that with a tenth of the radiation. */
    ram[RAM_AMBIENT] = raw_of(26.0);
    ram[RAM_OBJECT]  = raw_of(-35.0);
    TEST_ASSERT_EQUAL(MLX90614_ERR_RANGE, mlx90614_read_dual(&chip));
    check_same(&before);
    ram[RAM_OBJECT]  = raw_of(25.0);
    ram[RAM_OBJECT2] = raw_of(-35.0);
    TEST_ASSERT_EQUAL(MLX90614_ERR_RANGE, mlx90614_read_dual(&chip));
    check_same(&before);
}

static void test_a_new_address(void)
{
    uint16_t before[32];

    begin();
    memcpy(before, eeprom, sizeof(before));
    good(mlx90614_set_address(&chip, 0xB6U));

    /* The high byte is the maker's. And nothing else has changed. */
    before[EE_ADDRESS] = 0xBE5BU;
    TEST_ASSERT_EQUAL_HEX16_ARRAY(before, eeprom, 32U);
    TEST_ASSERT_EQUAL_UINT32(2U, writes);

    /* It answers at the old one until its power has been off. */
    good(mlx90614_read(&chip));
    now += 20000U;
    chip_power();
    TEST_ASSERT_EQUAL(MLX90614_ERR_I2C, mlx90614_read(&chip));
    good(mlx90614_init(&chip, &i2c, 0xB6U));
    good(mlx90614_read(&chip));

    /* The first and the last there are. */
    good(mlx90614_set_address(&chip, 0x10U));
    now += 20000U;
    chip_power();
    good(mlx90614_init(&chip, &i2c, 0x10U));
    good(mlx90614_set_address(&chip, 0xEEU));
    now += 20000U;
    chip_power();
    good(mlx90614_init(&chip, &i2c, 0xEEU));
    good(mlx90614_read(&chip));

    /* Not one of these. */
    writes = 0U;
    TEST_ASSERT_EQUAL(MLX90614_ERR_INVALID, mlx90614_set_address(&chip, 0x00U));
    TEST_ASSERT_EQUAL(MLX90614_ERR_INVALID, mlx90614_set_address(&chip, 0x0EU));
    TEST_ASSERT_EQUAL(MLX90614_ERR_INVALID, mlx90614_set_address(&chip, 0x5BU));
    TEST_ASSERT_EQUAL(MLX90614_ERR_INVALID, mlx90614_set_address(&chip, 0xF0U));
    TEST_ASSERT_EQUAL_UINT32(0U, writes);
}

static void test_a_new_address_waits(void)
{
    /* The model fails a transfer while the chip writes. From anywhere in a tick. */
    for (uint32_t offset = 0U; offset < 1000U; offset += 37U)
    {
        uint64_t start;

        now    = 5000000U + offset;
        pauses = 0U;
        chip_power();
        begin();
        start = now;
        good(mlx90614_set_address(&chip, 0xB4U));
        TEST_ASSERT_TRUE(pauses > 0U);
        TEST_ASSERT_TRUE((now - start) < 26000U);
        now += STORE_US;
    }

    has_rtos = true;
    pauses   = 0U;
    begin();
    good(mlx90614_set_address(&chip, 0xB4U));
    TEST_ASSERT_UINT32_WITHIN(2U, 22U, pauses);
}

static void test_a_new_address_that_fails(void)
{
    /* Read, erase, read, write, read. */
    for (uint32_t at = 1U; at <= 5U; at++)
    {
        for (uint32_t fault = 0U; fault < 3U; fault++)
        {
            mlx90614_err_t want     = MLX90614_ERR_I2C;
            bool           is_write = (at == 2U) || (at == 4U);

            now += STORE_US;
            eeprom[EE_ADDRESS] = CHIP_CELL;
            chip_power();
            begin();

            if (fault == 0U)
            {
                refuse_at = at;
            }
            else if (fault == 1U)
            {
                flip_at  = at;
                flip_bit = at;
                want     = MLX90614_ERR_CRC;
            }
            else
            {
                lose_at = at;
                want    = MLX90614_ERR_EEPROM;
            }

            /* A flipped bit is one in an answer, and what is lost is a write. */
            if ((fault == 0U) || ((fault == 1U) && !is_write) || ((fault == 2U) && is_write))
            {
                TEST_ASSERT_EQUAL(want, mlx90614_set_address(&chip, 0xC2U));
            }

            refuse_at = NEVER;
            flip_at   = NEVER;
            lose_at   = NEVER;

            /* Once more, and it is done. */
            good(mlx90614_set_address(&chip, 0xC2U));
            now += STORE_US;
            chip_power();
            good(mlx90614_init(&chip, &i2c, 0xC2U));
        }
    }
}

static void test_the_tick_wraps(void)
{
    begin();
    now = (0xFFFFFFFFULL * 1000U) - 5000U;
    good(mlx90614_set_address(&chip, 0xB6U));
    TEST_ASSERT_EQUAL_HEX16(0xBE5BU, eeprom[EE_ADDRESS]);
}

static void test_a_null_is_stopped(void)
{
    volatile uint32_t stopped = 0U;

    begin();

    for (volatile uint32_t i = 0U; i < 6U; i++)
    {
        assert_wanted = true;

        if (setjmp(assert_jump) == 0)
        {
            switch (i)
            {
                case 0U:
                    (void)mlx90614_init(NULL, &i2c, MLX90614_ADDRESS_DEFAULT);
                    break;

                case 1U:
                    (void)mlx90614_init(&chip, NULL, MLX90614_ADDRESS_DEFAULT);
                    break;

                case 2U:
                    (void)mlx90614_read(NULL);
                    break;

                case 3U:
                    (void)mlx90614_read_dual(NULL);
                    break;

                case 4U:
                    (void)mlx90614_set_emissivity(NULL, 950U);
                    break;

                default:
                    (void)mlx90614_set_address(NULL, 0xB6U);
                    break;
            }
        }
        else
        {
            stopped++;
        }

        assert_wanted = false;
    }

    TEST_ASSERT_EQUAL_UINT32(6U, stopped);
}

/*
 * ****************************************************************************************************
 * Main
 * ****************************************************************************************************
*/

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_the_check_byte);
    RUN_TEST(test_init);
    RUN_TEST(test_init_waits_for_the_first_values);
    RUN_TEST(test_init_that_fails);
    RUN_TEST(test_every_temperature);
    RUN_TEST(test_two_objects);
    RUN_TEST(test_a_read_that_fails);
    RUN_TEST(test_emissivity);
    RUN_TEST(test_emissivity_everywhere);
    RUN_TEST(test_no_object_looks_like_this);
    RUN_TEST(test_a_new_address);
    RUN_TEST(test_a_new_address_waits);
    RUN_TEST(test_a_new_address_that_fails);
    RUN_TEST(test_the_tick_wraps);
    RUN_TEST(test_a_null_is_stopped);

    return UNITY_END();
}
