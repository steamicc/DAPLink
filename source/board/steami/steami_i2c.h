#pragma once

#include <stdbool.h>

#include "stm32f1xx.h"
#include "stm32f1xx_hal_i2c.h"


#define STEAMI_I2C_TX_BUFFER_SIZE 512
#define STEAMI_I2C_RX_BUFFER_SIZE 32

#define I2C_STEAMI_ADDRESS 0X76

#define I2C_STEAMI_MASTER_READ_TIMEOUT_MS 500

// Watchdog of an abandoned transfer: number of consecutive calls of
// steami_i2c_process() (one every 30 ms) before the I2C is reset, about 500 ms.
#define I2C_STEAMI_STUCK_CALLS 17

// Consecutive reads of SCL at 0 (more than 100 us) that tell a held clock from
// the low level of a normal clock pulse.
#define I2C_STEAMI_SCL_LOW_READS 1000


typedef enum  {
    UNKNOWN = 0x00,

    WHO_AM_I = 0x01,
    GET_VERSION = 0x02,
    
    SET_FILENAME = 0x03,
    GET_FILENAME = 0x04,

    CLEAR_FLASH = 0x10,
    WRITE_DATA = 0x11,

    READ_SECTOR = 0x20,

    WRITE_CONFIG = 0x30,
    READ_CONFIG = 0x31,
    CLEAR_CONFIG = 0x32,

    STATUS = 0x80,
    ERROR_STATUS = 0x81,
} steami_i2c_command;

typedef void (*steami_cmd_callback)(steami_i2c_command cmd, uint8_t* rx_data, uint16_t rx_len);

/**
 * @brief Initialize I2C2
 * 
 * @return TRUE if successful, FALSE otherwise
 */
bool steami_i2c_init();

/**
 * @brief Deinit I2C2
 * 
 */
void steami_i2c_deinit();

/**
 * @brief Set the function to be called each time a valid command is received (via I2C)
 * 
 * @param callback The callback returns the number of bytes to be returned (maximum data is defined by STEAMI_I2C_TX_BUFFER_SIZE). `cmd` is the command received. `rx_data` contains the data received (without the command). `len_rx` is the number of bytes received. `tx_data` contains the data to be sent back to the master.
 */
void steami_i2c_on_receive_command(steami_cmd_callback callback);

/**
 * @brief Set the data to sent to the master on request. The data is copied. Only call it from the command callback (I2C interrupt).
 * 
 * @param data data array
 * @param len size of data array
 */
void steami_i2c_set_tx_data(uint8_t* data, uint16_t len);

/**
 * @brief Set the data prepared by a task, outside the interrupt. If the master has sent another command since, and its answer is still to be sent, that answer is kept and the data is dropped.
 *
 * @param data data array. It is not copied: it must not change until the master has read it or has sent another command.
 * @param len size of data array
 */
void steami_i2c_set_task_data(uint8_t* data, uint16_t len);

/**
 * @brief This function need to be call periodically
 * 
 */
void steami_i2c_process();