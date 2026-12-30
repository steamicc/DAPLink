/**
 * @file    steamy32.c
 * @brief   board ID for the STeamy32 board
 *
 * DAPLink Interface Firmware
 * Copyright (c) 2009-2019, ARM Limited, All Rights Reserved
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed under the Apache License, Version 2.0 (the "License"); you may
 * not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
 * WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */


/**
# I2C Flash

In addition to DapLink, STeaMi's STM32F103 includes an I2C “peripheral” for communication with Flash. This makes it possible to store data in a “file” that can be accessed via the mass storage created by DapLink when plugged into a computer's USB port.

## I2C configuration
The F103's I2C peripheral used to communicate with the WB55 is the `I2C2`, using pins `PB_10` and `PB_11`. The F103's 7-bit address is `0x76` for writing, and `0x77` for reading. The bus speed is set to `100 kHz` and the “No Stech Mode” is active.

## Available command

Here's a table summarizing the commands available via I2C, their description, parameters and results.

| Name            | 8-bits value | parameters      | Result    | Description                                                                                                                                                                                                                                                           |
| --------------- | ------------ | --------------- | --------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Who Am I        | 0x01         | _NONE_          | 1 byte    | Get the device ID (0x4C)                                                                                                                                                                                                                                              |
| Get version     | 0x02         | _NONE_          | 12 bytes  | Get the firmware release: `'S','T','M','1'`, then the release number and the release date `YYYYMMDD`, both uint32 little-endian (same payload as the USB vendor command 0x9F). A local build reports 0 and 0. Only send it when bit 0 of the Status Register is set. |
| Set filename    | 0x03         | 11 bytes        | _NONE_    | Defines the file name, using the 8.3 naming standard ([https://en.wikipedia.org/wiki/8.3_filename](https://en.wikipedia.org/wiki/8.3_filename)). If the file name (or extension) is less than 8 characters (respectively, 3 characters), use spaces to fill (`0x20`). |
| Get filename    | 0x04         | _NONE_          | 11 bytes  | Get the file name.                                                                                                                                                                                                                                                    |
| Clear Flash     | 0x10         | _NONE_          | _NONE_    | Erase file content.                                                                                                                                                                                                                                                   |
| Write data      | 0x11         | 1 + 30 bytes    | _NONE_    | Append data to file. The first byte is the number of data to add (max 30).                                                                                                                                                                                            |
| Read sector     | 0x20         | 2 bytes         | 256 bytes | Read a sector (the parameters must be between 0-32768)                                                                                                                                                                                                                |
| Write config    | 0x30         | 31 bytes        | _NONE_    | Write to internal flash config zone. Bytes 0-1 = offset, byte 2 = data length (max 28), bytes 3-30 = data (zero-padded). Total is always 31 bytes.                                                                                                                   |
| Read config     | 0x31         | 2 bytes         | 256 bytes | Read 256 bytes from internal flash config zone at the given offset.                                                                                                                                                                                                   |
| Clear config    | 0x32         | _NONE_          | _NONE_    | Erase the entire config zone (1 KB).                                                                                                                                                                                                                                  |
| Status Register | 0x80         | _NONE_          | 1 byte    | Get the status register (see below)                                                                                                                                                                                                                                   |
| Error Register  | 0x81         | _NONE_          | 1 byte    | Get the error register (see below)                                                                                                                                                                                                                                    |

## Status & Error registers
### Status Register
The Status Register provides information on the status of the device.
| Bit | Name       | Description                                                                                                                                                   |
| --- | ---------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| 0   | VERSION    | Always 1: this firmware answers “Get version” (0x02). Older firmwares leave it at 0 and ignore 0x02, so check this bit (with BUSY at 0) before sending 0x02. |
| 1   | _RESERVED_ |                                                                                                                                                               |
| 2   | _RESERVED_ |                                                                                                                                                               |
| 3   | _RESERVED_ |                                                                                                                                                               |
| 4   | _RESERVED_ |                                                                                                                                                               |
| 5   | _RESERVED_ |                                                                                                                                                               |
| 6   | _RESERVED_ |                                                                                                                                                               |
| 7   | BUSY       | This bit is set to 1 when the device is processing a task. No commands will be processed except “Who Am I”, “Get version”, “Read Status Register” and “Read Error Register”. |

### Error Register
The error register provides information on errors encountered by the device.
| Bit | Name                | Description                                                                             |
| --- | ------------------- | --------------------------------------------------------------------------------------- |
| 0   | Bad Parameters      | Parameters sent after command are invalid (For exemple: Too short or too long filename) |
| 1   | Bad Filename        | The filename contains invalid characters                                                |
| 2   | File is Full        | The file has reached its maximum size, and no more data can be added.                   |
| 3   | _RESERVED_          |                                                                                         |
| 4   | _RESERVED_          |                                                                                         |
| 5   | _RESERVED_          |                                                                                         |
| 6   | _RESERVED_          |                                                                                         |
| 7   | Last Command Failed | The last command that started a task failed                                             |

Reading the error register clears it. “Last Command Failed” is also cleared by the next command that starts a task; “Who Am I”, “Get version” and “Read Status Register” leave it. Older firmwares clear it at every command: to support them, read the error register before the status register.
*/
#ifdef CMSIS_DAP_PRODUCT_NAME
#error "CMSIS_DAP_PRODUCT_NAME already defined"
#endif
#define CMSIS_DAP_PRODUCT_NAME "STeaMi"

#include "main_interface.h"
#include "target_family.h"
#include "target_board.h"
#include "cortex_m.h"
#include "rtx_os.h"

#include "stm32f1xx.h"
#include "stm32f1xx_hal_gpio.h"
#include "stm32f1xx_hal_rcc.h"

#include "steami_error_file.h"
#include "steami_i2c.h"
#include "steami_spi.h"
#include "steami_uart.h"
#include "steami_led.h"
#include "w25q64.h"
#include "steami_flash.h"
#include "steami_config.h"
#include "error_status.h"
#include "steami_release.h"
#include "daplink_vendor_commands.h"

#include <stdlib.h>
#include <ctype.h>

typedef enum {
    TASK_NONE,

    TASK_WHO_AM_I,
    
    TASK_CLEAR_FLASH,
    
    TASK_SET_FILENAME_CLEAR,
    TASK_SET_FILNAME_WRITE,
    TASK_GET_FILENAME,
    
    TASK_WRITE_DATA_COUNT,
    TASK_WRITE_DATA_WRITE,

    TASK_READ_SECTOR,

    TASK_READ_CONFIG,
    TASK_WRITE_CONFIG,
    TASK_CLEAR_CONFIG,

    TASK_WAIT_FLASH_BUSY,
} steami_task;


// Shared with the I2C interrupt, which only starts a task when none is running:
// from there until process_task() sets TASK_NONE, the task owns the task_rx_*
// variables, buffer_filename and buffer_sector. TASK_NONE must be set last.
static volatile steami_task current_task = TASK_NONE;
static char buffer_filename[STEAMI_FLASH_NAME_SIZE] = {'\0'};
static uint8_t buffer_sector[STEAMI_FLASH_SECTOR] = {0};
static uint8_t task_rx[STEAMI_I2C_RX_BUFFER_SIZE] = {'\0'};
static uint16_t task_rx_len = 0;
static uint16_t task_rx_offset = 0;
static uint8_t status_error = 0;
static bool is_user_delete_file_flash = false;

static bool is_busy(){ return current_task != TASK_NONE; }

// Start the task of an I2C command: the failure of an earlier one, if the
// master has not read it, must not be taken for a failure of this one.
static void start_task(steami_task task){
    error_status_reset_last_command_fail(&status_error);
    current_task = task;
}

static void on_I2C_receive_command(steami_i2c_command cmd, uint8_t* rx, uint16_t rx_len){
    if( rx_len > STEAMI_I2C_RX_BUFFER_SIZE ){
        rx_len = STEAMI_I2C_RX_BUFFER_SIZE;
    }

    steami_uart_write_string("I2C Command: ");
    steami_uart_write_number(cmd, HEX);
    steami_uart_write_string(" (rx_len: ");
    steami_uart_write_number(rx_len, DEC);
    steami_uart_write_string(")\n");

    switch(cmd){
        case WHO_AM_I:{
            uint8_t id = 0x4C;
            steami_i2c_set_tx_data(&id, 1);
            break;
        }

        // Same 12 bytes as the USB vendor command 0x9F. Answered even when
        // busy, like WHO_AM_I, so the master never waits for its data.
        case GET_VERSION:{
            uint8_t version[12];
            steami_i2c_set_tx_data(version, board_vendor_version(version));
            break;
        }

        case CLEAR_FLASH:
            if(is_busy()){
                steami_uart_write_string("ERROR I2C busy.\n");
                break;
            }

            start_task(TASK_CLEAR_FLASH);
            break;

        case SET_FILENAME: {
            if(is_busy()){
                steami_uart_write_string("ERROR I2C busy.\n");
                break;
            }

            start_task(TASK_SET_FILENAME_CLEAR);
            memcpy(task_rx, rx, rx_len);
            task_rx_len = rx_len;
            break;
        }

        case GET_FILENAME:
            if(is_busy()){
                steami_uart_write_string("ERROR I2C busy.\n");
                break;
            }

            memset(buffer_filename, 0x00, STEAMI_FLASH_NAME_SIZE);
            start_task(TASK_GET_FILENAME);
            break;

        case WRITE_DATA:
            if(is_busy()){
                steami_uart_write_string("ERROR I2C busy.\n");
                break;
            }

            // The length comes from the master: it must not go past the
            // bytes received, nor past task_rx.
            if(rx_len < 2 || rx[0] > rx_len - 1){
                error_status_bad_parameter(&status_error);
                break;
            }

            start_task(TASK_WRITE_DATA_COUNT);
            task_rx_len = rx[0];
            task_rx_offset = 0;
            memcpy(task_rx, rx + 1, task_rx_len);
            break;
        
        case READ_SECTOR:{
            if(is_busy()){
                steami_uart_write_string("ERROR I2C busy.\n");
                break;
            }

            start_task(TASK_READ_SECTOR);
            memcpy(task_rx, rx, rx_len);
            task_rx_len = rx_len;
            break;
        }

        case READ_CONFIG:{
            if(is_busy()){
                steami_uart_write_string("ERROR I2C busy.\n");
                break;
            }

            start_task(TASK_READ_CONFIG);
            memcpy(task_rx, rx, rx_len);
            task_rx_len = rx_len;
            break;
        }

        case WRITE_CONFIG:{
            if(is_busy()){
                steami_uart_write_string("ERROR I2C busy.\n");
                break;
            }

            if(rx_len < 3){
                error_status_bad_parameter(&status_error);
                break;
            }

            start_task(TASK_WRITE_CONFIG);
            memcpy(task_rx, rx, rx_len);
            task_rx_len = rx_len;
            break;
        }

        case CLEAR_CONFIG:{
            if(is_busy()){
                steami_uart_write_string("ERROR I2C busy.\n");
                break;
            }

            start_task(TASK_CLEAR_CONFIG);
            break;
        }

        case STATUS:{
            // Bit 0 (VERSION) is always set: it tells the master that this
            // firmware answers GET_VERSION. Older firmwares leave it at 0.
            uint8_t status = 0x01;

            if( is_busy() ){
                status |= 0x80;
            }

            steami_i2c_set_tx_data(&status, 1);
            break;
        }

        case ERROR_STATUS:
            steami_i2c_set_tx_data(&status_error, 1);
            error_status_clear(&status_error);
            break;
        
        default:
            error_status_set_last_command_fail(&status_error);
            break;
    }
}

void process_task()
{
    // steami_led_toggle_green();

    steami_i2c_process();
    steami_uart_send();


    // An I2C command received between the test and the write would be lost.
    cortex_int_state_t state = cortex_int_get_and_disable();
    if( current_task == TASK_NONE && is_user_delete_file_flash ){
        current_task = TASK_CLEAR_FLASH;
        is_user_delete_file_flash = false;
    }
    cortex_int_restore(state);

    if(current_task != TASK_NONE){

        steami_uart_write_string("Process task: ");
        steami_uart_write_number(current_task, HEX);
        steami_uart_write_string("\n");

        switch(current_task){

            case TASK_WHO_AM_I: {
                uint8_t id = 0x4C;
                steami_i2c_set_tx_data(&id, 1);
                current_task = TASK_NONE;
                break;
            }

            case TASK_CLEAR_FLASH:
                if( steami_flash_is_busy() ){
                    steami_uart_write_string("ERROR flash busy.\n");
                    break;
                }

                steami_flash_erase();
                error_status_reset_file_full(&status_error);
                current_task = TASK_WAIT_FLASH_BUSY;
                break;

            case TASK_GET_FILENAME:
                if( steami_flash_is_busy() ){
                    steami_uart_write_string("ERROR flash busy.\n");
                    break;
                }
                
                steami_flash_get_filename(buffer_filename);
                steami_i2c_set_task_data((uint8_t*)buffer_filename, 11);

                steami_uart_write_string("Filename: ");
                steami_uart_write_data(buffer_filename, 11);
                steami_uart_write_string("\n");

                current_task = TASK_WAIT_FLASH_BUSY;
                break;

            case TASK_SET_FILENAME_CLEAR: {
                if( steami_flash_is_busy() ){
                    steami_uart_write_string("ERROR flash busy.\n");
                    break;
                }
                
                if( task_rx_len != 11 ){
                    error_status_bad_parameter(&status_error);
                    steami_uart_write_string("ERROR Filename must have 11 chars.\n");
                    current_task = TASK_NONE;
                    break;
                }

                if( ! filename_valid(task_rx) ){
                    error_status_set_bad_filename(&status_error);
                    steami_uart_write_string("ERROR Invalid filename.\n");
                    current_task = TASK_NONE;
                    break;
                }

                if (!steami_flash_erase_filename_sector()){
                    error_status_set_last_command_fail(&status_error);
                    steami_uart_write_string("ERROR while deleting filename sector.\n");
                    current_task = TASK_NONE;
                    break;
                }

                current_task = TASK_SET_FILNAME_WRITE;
                break;
            }

            case TASK_SET_FILNAME_WRITE: {
                if( steami_flash_is_busy() ){
                    break;
                }

                if (!steami_flash_set_filename(task_rx)){
                    error_status_set_last_command_fail(&status_error);
                    steami_uart_write_string("ERROR Unable to write filename in flash.\n");
                }

                current_task = TASK_WAIT_FLASH_BUSY;
                break;
            }

            case TASK_WRITE_DATA_COUNT: {
                uint32_t current_size = steami_flash_get_size();

                if( current_size == STEAMI_FLASH_FILE_SIZE ){
                    error_status_set_file_full(&status_error);
                    steami_uart_write_string("ERROR flash file is full.\n");
                    current_task = TASK_NONE;
                }
                else{
                    current_task = TASK_WRITE_DATA_WRITE;
                }
                break;
            }

            case TASK_WRITE_DATA_WRITE:{
                if( steami_flash_is_busy() ){
                    steami_uart_write_string("ERROR flash busy.\n");
                    break;
                }

                if( task_rx_len == 0){
                    steami_uart_write_string("No more data in rx_len to write to flash.\n");
                    task_rx_offset = 0;
                    current_task = TASK_NONE;
                    break;
                }

                int16_t bytes_sent = steami_flash_append_file(task_rx + task_rx_offset, task_rx_len);

                if( bytes_sent == -1 ){
                    error_status_set_last_command_fail(&status_error);
                    steami_uart_write_string("ERROR Unable to write data to flash\n");
                    task_rx_offset = 0;
                    current_task = TASK_NONE;
                }
                else{
                    task_rx_len -= bytes_sent;
                    task_rx_offset += bytes_sent;
                    current_task = TASK_WRITE_DATA_WRITE;
                }
                break;
            }

            case TASK_READ_SECTOR:{

                if( task_rx_len == 2 ){
                    uint16_t sector = ((uint16_t)task_rx[0] << 8) | task_rx[1];
                    if( steami_flash_read_sector(sector, buffer_sector) ){
                        steami_i2c_set_task_data(buffer_sector, STEAMI_FLASH_SECTOR);
                    }
                    else{
                        error_status_set_last_command_fail(&status_error);
                        steami_uart_write_string("ERROR Unable to read sector (bad sector parameter ?)\n");
                    }
                }
                else{
                    error_status_bad_parameter(&status_error);
                    steami_uart_write_string("ERROR READ_SECTOR expects 2 bytes (sector number)\n");
                }

                current_task = TASK_WAIT_FLASH_BUSY;
                break;
            }


            case TASK_READ_CONFIG:{
                if( task_rx_len == 2 ){
                    uint16_t offset = ((uint16_t)task_rx[0] << 8) | task_rx[1];
                    if( steami_config_read(offset, buffer_sector, 256) ){
                        steami_i2c_set_task_data(buffer_sector, 256);
                    }
                    else{
                        error_status_set_last_command_fail(&status_error);
                        steami_uart_write_string("ERROR Unable to read config (bad offset)\n");
                    }
                }
                else{
                    error_status_bad_parameter(&status_error);
                    steami_uart_write_string("ERROR READ_CONFIG expects 2 bytes (offset)\n");
                }

                current_task = TASK_NONE;
                break;
            }

            case TASK_WRITE_CONFIG:{
                uint16_t offset = ((uint16_t)task_rx[0] << 8) | task_rx[1];
                uint8_t data_len = task_rx[2];
                uint8_t max_payload = task_rx_len - 3;

                if( data_len > max_payload ){
                    error_status_bad_parameter(&status_error);
                    steami_uart_write_string("ERROR WRITE_CONFIG data_len exceeds payload\n");
                    current_task = TASK_NONE;
                    break;
                }

                if( steami_config_write(offset, task_rx + 3, data_len) ){
                    steami_uart_write_string("Config written OK\n");
                }
                else{
                    error_status_set_last_command_fail(&status_error);
                    steami_uart_write_string("ERROR Unable to write config\n");
                }

                current_task = TASK_NONE;
                break;
            }

            case TASK_CLEAR_CONFIG:{
                if( steami_config_erase() ){
                    steami_uart_write_string("Config erased OK\n");
                }
                else{
                    error_status_set_last_command_fail(&status_error);
                    steami_uart_write_string("ERROR Unable to erase config\n");
                }

                current_task = TASK_NONE;
                break;
            }

            case TASK_WAIT_FLASH_BUSY:
                if( !steami_flash_is_busy() ){
                    current_task = TASK_NONE;
                }
                break;

            default:
                current_task = TASK_NONE;
                steami_uart_write_string("ERROR Unknown task.\n");
                break;
        }
    }
}

void vfs_user_build_filesystem_hook(){
    steami_flash_create_file();
    steami_error_file_create_file("STMI_ERRTXT");
}

static void prerun_board_config(void)
{
    steami_i2c_on_receive_command(on_I2C_receive_command);
    
    steami_led_init();

    if( ! steami_uart_init() ){
        steami_error_file_set_content( "UART init failed");
        return;
    }

    if( ! steami_i2c_init() ){
        steami_error_file_set_content("I2C init failed !");
        steami_uart_write_string("I2C init failed !");
        return;
    }

    if( ! steami_spi_init() ){
        steami_error_file_set_content("SPI init failed !");
        steami_uart_write_string("SPI init failed !");
        return;
    }

    if( ! w25q64_init() ){
        steami_error_file_set_content( "Flash init failed !");
        steami_uart_write_string( "Flash init failed !");
        return;
    }

    if( ! steami_flash_init() ){
        steami_error_file_set_content( "User file init failed !");
        steami_uart_write_string( "User file init failed !");
        return;
    }


    // steami_tim_set_callback(process_task);
    steami_uart_write_string("STeaMi DapLink: Ready\n");
}

uint32_t osRtxErrorNotify (uint32_t code, void *object_id){

    switch (code) {
        case osRtxErrorStackUnderflow:
            // Stack overflow detected for thread (thread_id=object_id)
            steami_uart_write_string("[OS RTX ERROR]: Stack Overflow (thread_id=");
            steami_uart_write_number(*((uint32_t*)object_id), HEX);
            steami_uart_write_string(")\n");
            break;

        case osRtxErrorISRQueueOverflow:
            // ISR Queue overflow detected when inserting object (object_id)
            steami_uart_write_string("[OS RTX ERROR]: ISR Queue Overflow\n");
            break;

        case osRtxErrorTimerQueueOverflow:
            // User Timer Callback Queue overflow detected for timer (timer_id=object_id)
            steami_uart_write_string("[OS RTX ERROR]: Timer Queue Overflow\n");
            break;

        case osRtxErrorClibSpace:
            // Standard C/C++ library libspace not available: increase OS_THREAD_LIBSPACE_NUM
            steami_uart_write_string("[OS RTX ERROR]: Standard C/C++ library libspace not available: increase OS_THREAD_LIBSPACE_NUM\n");
            for(;;);
            break;

        case osRtxErrorClibMutex:
            // Standard C/C++ library mutex initialization failed
            steami_uart_write_string("[OS RTX ERROR]: Standard C/C++ library mutex initialization failed\n");
            for(;;);
            break;

        default:
            steami_uart_write_string("[OS RTX ERROR]: Unknown error\n");
        break;
    }
}

bool vfs_user_magic_file_hook(const vfs_filename_t filename, bool *do_remount)
{
    return false;
}

bool vfs_user_file_change_handler_hook(const vfs_filename_t filename, vfs_file_change_t change, vfs_file_t file, vfs_file_t new_file_data)
{
    char mount_filename[11];
    steami_flash_get_filename_mount(mount_filename);

    if( strncmp(mount_filename, filename, 11) == 0 ){

        switch(change){
            case VFS_FILE_CREATED:
                steami_uart_write_string("[STEAMI FLASH] User file created\n");
                break;

            case VFS_FILE_CHANGED:
                steami_uart_write_string("[STEAMI FLASH] User file changed\n");
                break;

            case VFS_FILE_DELETED:
                steami_uart_write_string("[STEAMI FLASH] User file deleted\n");
                is_user_delete_file_flash = true;
                break;

            default:
                steami_uart_write_string("[STEAMI FLASH] Unknown change...\n");
                break;
        }

        return true;
    }


    return false;
}
void board_30ms_hook(void)
{
    process_task();
}

// DAP_ResetTarget (CMSIS-DAP 0x0A): pulse nRESET so that the STM32WB55
// restarts its program, the same pulse as after a drag-and-drop flash.
// The SWD pins are left as they are, so an open debug session is not
// switched off.
uint32_t board_reset_target(void)
{
    swd_set_target_reset(1);
    osDelay(2);
    swd_set_target_reset(0);
    return 1;
}

static uint8_t *put_u32_le(uint8_t *p, uint32_t value)
{
    for (int i = 0; i < 4; i++) {
        *p++ = (uint8_t)(value >> (8 * i));
    }
    return p;
}

// ID_DAP_SteamiVersion (CMSIS-DAP 0x9F): "STM1", then the release number and
// the release date YYYYMMDD, both uint32 little-endian (steami_release.h).
// The mark tells a reply from the leftovers of the response buffer that an
// older DAPLink sends back with the bare command ID.
uint8_t board_vendor_version(uint8_t *response)
{
    uint8_t *p = response;
    *p++ = 'S';
    *p++ = 'T';
    *p++ = 'M';
    *p++ = '1';
    p = put_u32_le(p, STEAMI_RELEASE_NUMBER);
    p = put_u32_le(p, STEAMI_RELEASE_DATE);
    return (uint8_t)(p - response);
}

const board_info_t g_board_info = {
    .info_version = kBoardInfoVersion,
    .board_id = "0839",
    .family_id = kStub_HWReset_FamilyID,
    .daplink_url_name   = "STEAMI  HTM",
    .daplink_drive_name = "STeaMi     ",
    .daplink_target_url = "https://www.steami.cc/",
    .prerun_board_config = prerun_board_config,
    .target_cfg = &target_device,
    .board_name = "STeaMi",
};
