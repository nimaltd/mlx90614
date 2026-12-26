/**
 * @file        mlx90614_version.h
 * @brief       The version of mlx90614, written by libNIMA from libnima.yml.
 *
 * Change version: in libnima.yml, not this file. libNIMA writes it again on every
 * install, and its editor whenever it saves libnima.yml.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef MLX90614_VERSION_H
#define MLX90614_VERSION_H

#define MLX90614_VERSION_MAJOR      2
#define MLX90614_VERSION_MINOR      0
#define MLX90614_VERSION_PATCH      0

/** The version as one number, for #if MLX90614_VERSION >= MLX90614_VERSION_OF(1, 2, 0). */
#define MLX90614_VERSION_OF(major, minor, patch)  ((major) * 65536UL + (minor) * 256UL + (patch))
#define MLX90614_VERSION            MLX90614_VERSION_OF(MLX90614_VERSION_MAJOR, MLX90614_VERSION_MINOR, MLX90614_VERSION_PATCH)

/** The version as text, such as "1.2.0", made from the three numbers. */
#define MLX90614_VERSION_STRING     MLX90614_VERSION_TEXT(MLX90614_VERSION_MAJOR) "." \
                                    MLX90614_VERSION_TEXT(MLX90614_VERSION_MINOR) "." \
                                    MLX90614_VERSION_TEXT(MLX90614_VERSION_PATCH)
#define MLX90614_VERSION_TEXT(x)    MLX90614_VERSION_TEXT_(x)
#define MLX90614_VERSION_TEXT_(x)   #x

#endif /* MLX90614_VERSION_H */
