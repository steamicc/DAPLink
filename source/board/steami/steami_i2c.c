#include "steami_i2c.h"

#include "stm32f1xx_hal.h"
#include "stm32f1xx_hal_rcc.h"
#include "stm32f1xx_hal_gpio.h"

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "cortex_m.h"
#include "steami_uart.h"
#include "steami_i2c_dma.h"

static uint32_t time_master_ask_data = 0;
static bool is_master_wait_data = false;
static bool is_listen_I2C = false;
static I2C_HandleTypeDef hi2c2;
static steami_cmd_callback on_cmd_recv = NULL;

static uint8_t rx_i2c_command = 0x00;
static uint8_t rx_i2c_argument[STEAMI_I2C_RX_BUFFER_SIZE] = {0};
static uint16_t rx_i2c_len_argument = 0;

static uint8_t tx_i2c_data[STEAMI_I2C_TX_BUFFER_SIZE] = {0};
static uint16_t tx_i2c_len_data = 0;
// Next answer: tx_i2c_data, or the buffer of a task.
static uint8_t* tx_i2c_source = tx_i2c_data;

static uint8_t stuck_calls = 0;

// Set by the HAL callbacks of an address or a STOP.
static bool is_event_handled = false;


static bool is_command_valid(uint8_t cmd){
    switch (cmd)
    {
        case WHO_AM_I:
        case GET_VERSION:
        case CLEAR_FLASH:
        case SET_FILENAME:
        case GET_FILENAME:
        case WRITE_DATA:
        case READ_SECTOR:
        case WRITE_CONFIG:
        case READ_CONFIG:
        case CLEAR_CONFIG:
        case STATUS:
        case ERROR_STATUS:
            return true;

        default:
            return false;
    }
}

static uint16_t get_argument_byte_number(uint8_t cmd){
    switch (cmd)
    {
        case WHO_AM_I:
            return 0;

        case GET_VERSION:
            return 0;

        case CLEAR_FLASH:
            return 0;

        case SET_FILENAME:
            return 11;

        case GET_FILENAME:
            return 0;

        case WRITE_DATA:
            return 31;

        case READ_SECTOR:
            return 2;

        case WRITE_CONFIG:
            return 31;

        case READ_CONFIG:
            return 2;

        case CLEAR_CONFIG:
            return 0;

        case STATUS:
            return 0;

        case ERROR_STATUS:
            return 0;

        default:
            return 0;
    }
}

static bool is_scl_held_low(){
    for(uint16_t i = 0; i < I2C_STEAMI_SCL_LOW_READS; i++){
        if( HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_10) == GPIO_PIN_SET ){
            return false;
        }
    }

    return true;
}

// A master that gives up in the middle of a read sends neither NACK nor STOP:
// the HAL then stays in BUSY_TX, no longer listens, and can hold SCL low.
// Calls are counted instead of milliseconds: a long flash erase between two
// calls must not count as a stuck bus.
static bool is_transfer_stuck(){
    if( is_master_wait_data || (HAL_I2C_GetState(&hi2c2) != HAL_I2C_STATE_BUSY_TX && !is_scl_held_low()) ){
        stuck_calls = 0;
        return false;
    }

    stuck_calls++;

    if( stuck_calls < I2C_STEAMI_STUCK_CALLS ){
        return false;
    }

    stuck_calls = 0;
    return true;
}

static void execute_command(){

    if( is_command_valid(rx_i2c_command) && on_cmd_recv != NULL ){
        on_cmd_recv( (steami_i2c_command)rx_i2c_command, rx_i2c_argument, rx_i2c_len_argument);
        rx_i2c_command = 0;
    }
}

// Once a transfer is complete, the HAL no longer accesses DR. If the master
// goes on, BTF stays set: SCL is held low and this interrupt restarts forever,
// so the main task never runs again. Send 0xFF until the master sends its NACK,
// or drop the byte received.
static void release_extra_byte(){
    if( (hi2c2.Instance->SR1 & (I2C_SR1_BTF | I2C_SR1_ADDR)) != I2C_SR1_BTF ){
        return;
    }

    if( READ_BIT(hi2c2.Instance->SR2, I2C_SR2_TRA) ){
        hi2c2.Instance->DR = 0xFF;
    }
    else{
        (void)hi2c2.Instance->DR;
    }
}

void I2C2_EV_IRQHandler(void){
    // Read before the HAL call, which may transfer the last byte itself.
    bool is_complete = (hi2c2.XferCount == 0);

    is_event_handled = false;
    HAL_I2C_EV_IRQHandler(&hi2c2);

    // After an address or a STOP, a new ADDR may already be set. Do not read SR1
    // then: the next HAL call starts by reading SR2, which would clear ADDR
    // unseen. In the other cases, SCL is held low (or the HAL has disabled the
    // address acknowledge), so ADDR cannot be set.
    if( is_complete && !is_event_handled ){
        release_extra_byte();
    }
}

void I2C2_ER_IRQHandler(void){
    HAL_I2C_ER_IRQHandler(&hi2c2);
}

void HAL_I2C_MspInit(I2C_HandleTypeDef *hi2c){
    __HAL_RCC_I2C2_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_AFIO_CLK_ENABLE();

    GPIO_InitTypeDef i2c_gpio = {0};

    i2c_gpio.Pin = GPIO_PIN_10 | GPIO_PIN_11;
    i2c_gpio.Mode = GPIO_MODE_AF_OD;
    i2c_gpio.Pull = GPIO_NOPULL;
    i2c_gpio.Speed = GPIO_SPEED_FREQ_HIGH;

    HAL_GPIO_Init(GPIOB, &i2c_gpio);

    HAL_NVIC_SetPriority(I2C2_EV_IRQn, 0, 0);
    HAL_NVIC_SetPriority(I2C2_ER_IRQn, 0, 0);
    HAL_NVIC_EnableIRQ(I2C2_EV_IRQn);
    HAL_NVIC_EnableIRQ(I2C2_ER_IRQn);
}

void HAL_I2C_MspDeInit(I2C_HandleTypeDef *hi2c){
    (void)hi2c;

    HAL_NVIC_DisableIRQ(I2C2_EV_IRQn);
    HAL_NVIC_DisableIRQ(I2C2_ER_IRQn);
    __HAL_RCC_I2C2_CLK_DISABLE();
}

void HAL_I2C_AddrCallback(I2C_HandleTypeDef *hi2c, uint8_t TransferDirection, uint16_t AddrMatchCode)
{
    is_event_handled = true;

    if(TransferDirection == I2C_DIRECTION_TRANSMIT)
	{
        // An extra byte of the previous write may still be in DR: drop it, or it
        // is taken as the command. SCL is held low until ADDR is cleared, so no
        // byte of this write can be there yet.
        (void)hi2c->Instance->DR;

        tx_i2c_len_data = 0;
        rx_i2c_len_argument = 0;
        HAL_I2C_Slave_Seq_Receive_IT(hi2c, &rx_i2c_command, 1, I2C_FIRST_FRAME);
    }
	else if(TransferDirection == I2C_DIRECTION_RECEIVE)
	{
        is_master_wait_data = true;
        time_master_ask_data = HAL_GetTick();
	}
}

void HAL_I2C_SlaveRxCpltCallback(I2C_HandleTypeDef *hi2c)
{
    if( rx_i2c_len_argument > 0 ){       
        execute_command();
    }
    else{
        rx_i2c_len_argument = get_argument_byte_number(rx_i2c_command);

        if( rx_i2c_len_argument > 0 ){
            HAL_I2C_Slave_Seq_Receive_IT(hi2c, rx_i2c_argument, rx_i2c_len_argument, I2C_NEXT_FRAME);
        }
        else{
            execute_command();
        }
    }
}

void HAL_I2C_SlaveTxCpltCallback(I2C_HandleTypeDef *hi2c){
    if( is_listen_I2C ) HAL_I2C_EnableListen_IT(hi2c);
}

void HAL_I2C_ListenCpltCallback(I2C_HandleTypeDef *hi2c){
    is_event_handled = true;

    if( is_listen_I2C ) HAL_I2C_EnableListen_IT(hi2c);
}

void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *hi2c){
    steami_uart_write_string("[I2C ERROR] ");
    steami_uart_write_number(hi2c->ErrorCode, HEX);

    switch( hi2c->ErrorCode ){

        case HAL_I2C_ERROR_NONE     :
            steami_uart_write_string(" (HAL_I2C_ERROR_NONE)\n");
            break;

        case HAL_I2C_ERROR_BERR     :
            steami_uart_write_string(" (HAL_I2C_ERROR_BERR)\n");
            steami_uart_write_string("Re-init I2C...\n");

            if( is_master_wait_data ){
                tx_i2c_data[0] = 0xFF;
                HAL_I2C_Slave_Seq_Transmit_IT(&hi2c2, tx_i2c_data, 1, I2C_LAST_FRAME);
                is_master_wait_data = false;
            }

            steami_i2c_deinit();
            steami_i2c_init();
            break;

        case HAL_I2C_ERROR_ARLO     :
            steami_uart_write_string(" (HAL_I2C_ERROR_ARLO)\n");
            break;

        case HAL_I2C_ERROR_AF       :
            steami_uart_write_string(" (HAL_I2C_ERROR_AF)\n");
            break;

        case HAL_I2C_ERROR_OVR      :
            steami_uart_write_string(" (HAL_I2C_ERROR_OVR)\n");
            break;

        case HAL_I2C_ERROR_DMA      :
            steami_uart_write_string(" (HAL_I2C_ERROR_DMA)\n");
            break;

        case HAL_I2C_ERROR_TIMEOUT  :
            steami_uart_write_string(" (HAL_I2C_ERROR_TIMEOUT)\n");
            break;

        case HAL_I2C_ERROR_SIZE     :
            steami_uart_write_string(" (HAL_I2C_ERROR_SIZE)\n");
            break;

        case HAL_I2C_ERROR_DMA_PARAM:
            steami_uart_write_string(" (HAL_I2C_ERROR_DMA_PARAM)\n");
            break;

        case HAL_I2C_WRONG_START    :
            steami_uart_write_string(" (HAL_I2C_WRONG_START)\n");
            break;

        default:
            steami_uart_write_string(" (UNKNOWN)\n");
            steami_i2c_deinit();
            steami_i2c_init();
            break;
    }

}
void HAL_I2C_AbortCpltCallback(I2C_HandleTypeDef *hi2c){
    steami_uart_write_string("[I2C ABORT]\n");
}

bool steami_i2c_init(){
    hi2c2.Instance = I2C2;
    hi2c2.Init.ClockSpeed = 100000;
    hi2c2.Init.OwnAddress1 = I2C_STEAMI_ADDRESS;
    hi2c2.Init.OwnAddress2 = 0x00;
    hi2c2.Init.DutyCycle = I2C_DUTYCYCLE_2;
    hi2c2.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    hi2c2.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    hi2c2.Init.GeneralCallMode = I2C_GENERALCALL_DISABLED;
    hi2c2.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;

    if( HAL_I2C_Init(&hi2c2) != HAL_OK ){
        return false;
    }

    if( HAL_I2C_EnableListen_IT(&hi2c2) != HAL_OK ){
        return false;
    }

    is_listen_I2C = true;
    return steami_i2c_dma_init(&hi2c2);
}

void steami_i2c_deinit(){
    is_listen_I2C = false;

    // The HAL leaves an unfinished DMA transfer armed. Stop it, or its remaining
    // bytes could be sent as the start of the next answer: do not rely on
    // SWRST to clear DMAEN.
    CLEAR_BIT(hi2c2.Instance->CR2, I2C_CR2_DMAEN);
    if( hi2c2.hdmatx != NULL ){
        HAL_DMA_Abort(hi2c2.hdmatx);
    }

    HAL_I2C_DisableListen_IT(&hi2c2);
    HAL_I2C_DeInit(&hi2c2);
}

void steami_i2c_on_receive_command( steami_cmd_callback callback ){
    on_cmd_recv = callback;
}

void steami_i2c_set_tx_data(uint8_t* data, uint16_t len){
    tx_i2c_len_data = (len > STEAMI_I2C_TX_BUFFER_SIZE) ? STEAMI_I2C_TX_BUFFER_SIZE : len;
    memcpy(tx_i2c_data, data, tx_i2c_len_data);
    tx_i2c_source = tx_i2c_data;
}

void steami_i2c_set_task_data(uint8_t* data, uint16_t len){
    // Only a pointer is stored: no copy with the interrupts disabled, and an
    // answer being sent from tx_i2c_data is not overwritten.
    cortex_int_state_t state = cortex_int_get_and_disable();
    if( tx_i2c_len_data == 0 ){
        tx_i2c_source = data;
        tx_i2c_len_data = len;
    }
    cortex_int_restore(state);
}

void steami_i2c_process(){
    if( is_listen_I2C && READ_BIT(hi2c2.Instance->CR1, I2C_CR1_PE) == 0){
        steami_i2c_init();
        return;
    }

    if( is_listen_I2C && is_transfer_stuck() ){
        steami_uart_write_string("[I2C] Transfer stuck, re-init I2C...\n");
        steami_i2c_deinit();
        steami_i2c_init();
        return;
    }

    if( is_master_wait_data && (HAL_GetTick() - time_master_ask_data) >= I2C_STEAMI_MASTER_READ_TIMEOUT_MS){

        // One byte, and release_extra_byte() sends the next ones: it also releases
        // SCL and keeps listening if the master is already gone.
        tx_i2c_data[0] = 0xFF;
        is_master_wait_data = false;
        tx_i2c_len_data = 0;
        HAL_I2C_Slave_Seq_Transmit_IT(&hi2c2, tx_i2c_data, 1, I2C_LAST_FRAME);

        steami_uart_write_string("[I2C] Send data timeout...\n");
    }
    else if( is_master_wait_data && tx_i2c_len_data > 0 ){

        // The master holds here until the transfer starts. Clear the request
        // before: once it has its answer, it may already send the next one.
        uint16_t len = tx_i2c_len_data;
        is_master_wait_data = false;
        tx_i2c_len_data = 0;

        HAL_I2C_DisableListen_IT(&hi2c2);
        switch( HAL_I2C_Slave_Transmit_DMA(&hi2c2, tx_i2c_source, len) ){
            case HAL_OK:
                // steami_uart_write_string("I2C DMA Success\n");
                break;

            case HAL_ERROR:
                steami_uart_write_string("I2C DMA ERROR\n");
                break;

            case HAL_BUSY:
                steami_uart_write_string("I2C DMA BUSY\n");
                break;

            case HAL_TIMEOUT:
                steami_uart_write_string("I2C DMA TIMEOUT\n");
                break;


            default:
                steami_uart_write_string("I2C DMA DEFAULT ??\n");
                break;
        }
    }
}
