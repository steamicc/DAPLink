#include "steami_flash.h"
#include "w25q64.h"

#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "virtual_fs.h"
#include "stm32f1xx_hal.h"

#include "steami_uart.h"
#include "steami_led.h"

static char user_filename[STEAMI_FLASH_NAME_SIZE] = {'\0'};
static uint8_t stream_buffer[STEAMI_FLASH_MAX_DATA_SIZE] = {0};

void wait_w25q64_busy(){
    while(w25q64_is_busy());
}

void wait_w25q64_wel(){
    while(!w25q64_is_WEL());
}

static uint32_t steami_read_file(uint32_t sector_offset, uint8_t* data, uint32_t num_sector){

    UNUSED(num_sector);

    uint32_t read_offset = sector_offset * VFS_SECTOR_SIZE;

    for(uint16_t i = 0; i < VFS_SECTOR_SIZE / STEAMI_FLASH_MAX_DATA_SIZE; i++){
        uint16_t available = steami_flash_read_file(stream_buffer, STEAMI_FLASH_MAX_DATA_SIZE, read_offset);

        if( available > 0 ){
            memcpy(data + (STEAMI_FLASH_MAX_DATA_SIZE * i), stream_buffer, available);
        }

        read_offset += STEAMI_FLASH_MAX_DATA_SIZE;
    }

    return VFS_SECTOR_SIZE;
}

bool steami_flash_init(){
    memset(user_filename, '\0', STEAMI_FLASH_NAME_SIZE);
    memset(stream_buffer, '\0', STEAMI_FLASH_MAX_DATA_SIZE);

    return true;
}

void steami_flash_create_file(){
    if( steami_flash_get_size() > 0 ){
        steami_flash_get_filename(user_filename);
        vfs_file_t file_handle = vfs_create_file(user_filename, steami_read_file, NULL, steami_flash_get_size());
        vfs_file_set_attr(file_handle, VFS_FILE_ATTR_READ_ONLY);
    }
}

void steami_flash_erase(){
    steami_led_turn_on_blue();
    uint32_t size = steami_flash_get_size();

    // End of the last 4K sector used by the file.
    uint32_t end = (size + STEAMI_FLASH_4K - 1) / STEAMI_FLASH_4K * STEAMI_FLASH_4K;

    // Erase from the end: if the power is cut, a shorter but contiguous file is
    // left, and the next erase finds all of it.
    while( end > 0 ){
        wait_w25q64_busy();
        w25q64_write_enable();
        wait_w25q64_busy();

        if( end % STEAMI_FLASH_64K == 0 ){
            end -= STEAMI_FLASH_64K;
            w25q64_block_64k_erase(STEAMI_FLASH_FILE_ADDR + end);
        }
        else if( end % STEAMI_FLASH_32K == 0 ){
            end -= STEAMI_FLASH_32K;
            w25q64_block_32k_erase(STEAMI_FLASH_FILE_ADDR + end);
        }
        else{
            end -= STEAMI_FLASH_4K;
            w25q64_sector_erase(STEAMI_FLASH_FILE_ADDR + end);
        }
    }

    steami_led_turn_off_blue();
}

bool steami_flash_erase_filename_sector(){

    steami_led_turn_on_blue();

    w25q64_write_enable();
    wait_w25q64_wel();

    wait_w25q64_busy();
    bool result = w25q64_sector_erase(STEAMI_FLASH_NAME_ADDR);

    steami_led_turn_off_blue();

    return result;
}

bool steami_flash_set_filename(char* filename){

    steami_led_turn_on_blue();

    w25q64_write_enable();
    wait_w25q64_wel();

    wait_w25q64_busy();
    bool result = w25q64_page_program(filename, STEAMI_FLASH_NAME_ADDR, STEAMI_FLASH_NAME_SIZE);


    steami_led_turn_off_blue();
    return result;
}

void steami_flash_get_filename(char* filename){ 
    
    memset(filename, '\0', STEAMI_FLASH_NAME_SIZE);
    
    wait_w25q64_busy();
    w25q64_read_data(filename, STEAMI_FLASH_NAME_ADDR, STEAMI_FLASH_NAME_SIZE);
}

static bool is_file_byte_erased(uint32_t offset){
    // A failed read leaves 0xFF and counts as an erased byte.
    uint8_t byte = 0xFF;
    w25q64_read_data(&byte, STEAMI_FLASH_FILE_ADDR + offset, 1);

    return byte == 0xFF;
}

uint32_t steami_flash_get_size(){
    // The file is contiguous and ends at the first erased byte (0xFF): a binary
    // search takes a few ms at most whatever the size. Reading the file from its
    // start took about 2.7 ms per page, long enough for the I2C master to give up.
    uint32_t low = 0;
    uint32_t high = 0;

    // Look for an erased byte from the start (0, 1, 3, 7... 4095, 8191...) rather
    // than from the middle of the flash: an erase interrupted with an older
    // firmware may have left data further on. Probing 4095 and 8191, the last bytes
    // of their sectors, keeps a new file that fits in the erased part right.
    while( high < STEAMI_FLASH_FILE_SIZE && !is_file_byte_erased(high) ){
        low = high + 1;
        high = 2 * high + 1;
    }

    if( high > STEAMI_FLASH_FILE_SIZE ){
        high = STEAMI_FLASH_FILE_SIZE;
    }

    while( low < high ){
        uint32_t middle = low + (high - low) / 2;

        if( is_file_byte_erased(middle) ){
            high = middle;
        }
        else{
            low = middle + 1;
        }
    }

    return low;
}

void steami_flash_get_filename_mount(char* filename){
    if( user_filename[0] == '\0' ){
        steami_flash_get_filename(user_filename);
    }

    memcpy(filename, user_filename, STEAMI_FLASH_NAME_SIZE);
}

int16_t steami_flash_append_file(uint8_t* data, uint16_t data_len){

    steami_led_turn_on_blue();

    uint32_t offset = steami_flash_get_size();
    uint8_t block = offset / STEAMI_FLASH_64K;
    uint16_t address_block = offset % STEAMI_FLASH_64K;
    uint16_t page = address_block / 256;
    uint16_t offset_page = address_block % 256;
    uint16_t available_space = 256 - offset_page;
    uint16_t bytes_wrote = 0;

    if( available_space > data_len ){
        available_space = data_len;
    }


    w25q64_write_enable();
    wait_w25q64_wel();

    wait_w25q64_busy();
    if( w25q64_page_program(data, offset, available_space) ){

        bytes_wrote = available_space;
    }
    else{
        bytes_wrote = -1;
    }

    steami_led_turn_off_blue();
    return bytes_wrote;
}

bool steami_flash_read_sector(uint32_t sector_number, uint8_t* data){

    if( sector_number >= STEAMI_FLASH_FILE_SIZE / STEAMI_FLASH_SECTOR ){
        return false;
    }

    return w25q64_read_data(data, STEAMI_FLASH_FILE_ADDR + (sector_number * STEAMI_FLASH_SECTOR), STEAMI_FLASH_SECTOR);
}

uint16_t steami_flash_read_file(uint8_t* data, uint16_t data_len, uint32_t offset){
    uint32_t filesize = steami_flash_get_size();

    if( offset >= filesize ){
        return 0;
    }

    uint32_t available_to_read = filesize - offset;
    uint32_t data_to_read = (available_to_read >= data_len) ? data_len : available_to_read;

    if( data_to_read == 0 ){
        return 0;
    }

    wait_w25q64_busy();
    w25q64_read_data(data, STEAMI_FLASH_FILE_ADDR + offset, data_to_read);

    return data_to_read;
}

bool steami_flash_is_busy(){
    return w25q64_is_busy();
}