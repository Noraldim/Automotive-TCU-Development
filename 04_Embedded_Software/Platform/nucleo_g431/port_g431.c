/** @file port_g431.c  tcu_port.h for the STM32G431RB, plus main(). */
#include <stdbool.h>
#include <string.h>
#include "board.h"
#include "tcu_app.h"
#include "tcu_port.h"

/* ------------------------------------------------------------------ UARTs */
#define RX_SIZE 1024u       /* powers of two */
#define TX_SIZE 1024u
typedef struct {
    USART_TypeDef *u;
    volatile uint16_t rx_w, rx_r, tx_w, tx_r;
    uint8_t rx[RX_SIZE], tx[TX_SIZE];
} uart_t;
static uart_t s_uart[3];    /* LTE, GNSS, console */

static void uart_isr(uart_t *p)
{
    uint32_t isr = p->u->ISR;
    if ((isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE)) != 0u) {
        p->u->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF;
    }
    if ((isr & USART_ISR_RXNE_RXFNE) != 0u) {
        uint8_t b = (uint8_t)p->u->RDR;
        if ((uint16_t)(p->rx_w - p->rx_r) < RX_SIZE) { p->rx[p->rx_w % RX_SIZE] = b; p->rx_w++; }
    }
    if (((isr & USART_ISR_TXE_TXFNF) != 0u) && ((p->u->CR1 & USART_CR1_TXEIE_TXFNFIE) != 0u)) {
        if (p->tx_r != p->tx_w) { p->u->TDR = p->tx[p->tx_r % TX_SIZE]; p->tx_r++; }
        else { p->u->CR1 &= ~USART_CR1_TXEIE_TXFNFIE; }
    }
}
void USART1_IRQHandler(void)  { uart_isr(&s_uart[0]); }
void USART3_IRQHandler(void)  { uart_isr(&s_uart[1]); }
void LPUART1_IRQHandler(void) { uart_isr(&s_uart[2]); }

static size_t uart_put(uart_t *p, const uint8_t *b, size_t n)
{
    size_t i = 0u;
    while ((i < n) && ((uint16_t)(p->tx_w - p->tx_r) < TX_SIZE)) { p->tx[p->tx_w % TX_SIZE] = b[i++]; p->tx_w++; }
    __disable_irq();        /* CR1 is also modified by the ISR */
    p->u->CR1 |= USART_CR1_TXEIE_TXFNFIE;
    __enable_irq();
    return i;
}

static void uart_open(uart_t *p, USART_TypeDef *u, uint32_t brr, IRQn_Type irq)
{
    p->u = u;
    u->CR1 = 0u;
    u->BRR = brr;
    u->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE_RXFNEIE | USART_CR1_UE;
    HAL_NVIC_SetPriority(irq, 5u, 0u);
    HAL_NVIC_EnableIRQ(irq);
}

size_t port_uart_read(port_uart_t u, uint8_t *b, size_t n)
{
    uart_t *p = &s_uart[u];
    size_t i = 0u;
    while ((i < n) && (p->rx_r != p->rx_w)) { b[i++] = p->rx[p->rx_r % RX_SIZE]; p->rx_r++; }
    return i;
}
size_t port_uart_write(port_uart_t u, const uint8_t *b, size_t n) { return uart_put(&s_uart[u], b, n); }
void port_log(const char *l)
{
    (void)uart_put(&s_uart[2], (const uint8_t *)l, strlen(l));
    (void)uart_put(&s_uart[2], (const uint8_t *)"\r\n", 2u);
}

/* --------------------------------------------------------------------- CAN */
static FDCAN_HandleTypeDef s_can;

static void can_open(void)
{
    static const uint16_t ids[] = { 0x0C0u, 0x0D0u, 0x1A0u, 0x2F0u, 0x754u, 0x7DFu };
    s_can.Instance = FDCAN1;
    s_can.Init.ClockDivider = FDCAN_CLOCK_DIV1;
    s_can.Init.FrameFormat = FDCAN_FRAME_CLASSIC;
    s_can.Init.Mode = FDCAN_MODE_NORMAL;
    s_can.Init.AutoRetransmission = ENABLE;
    s_can.Init.NominalPrescaler = 20u;          /* 160 MHz / 20 = 8 MHz, 16 tq = 500 kbit/s */
    s_can.Init.NominalSyncJumpWidth = 2u;
    s_can.Init.NominalTimeSeg1 = 13u;           /* sample point 87.5 % */
    s_can.Init.NominalTimeSeg2 = 2u;
    s_can.Init.DataPrescaler = 5u;              /* CAN FD extension: 2 Mbit/s, unused in classic mode */
    s_can.Init.DataSyncJumpWidth = 3u;
    s_can.Init.DataTimeSeg1 = 12u;
    s_can.Init.DataTimeSeg2 = 3u;
    s_can.Init.StdFiltersNbr = sizeof ids / sizeof ids[0];
    s_can.Init.TxFifoQueueMode = FDCAN_TX_FIFO_OPERATION;
    (void)HAL_FDCAN_Init(&s_can);
    for (uint32_t i = 0u; i < (sizeof ids / sizeof ids[0]); i++) {
        FDCAN_FilterTypeDef f = {0};
        f.IdType = FDCAN_STANDARD_ID; f.FilterIndex = i; f.FilterType = FDCAN_FILTER_MASK;
        /* diagnostics get their own FIFO, so signal traffic cannot push them out */
        f.FilterConfig = (ids[i] >= 0x700u) ? FDCAN_FILTER_TO_RXFIFO1 : FDCAN_FILTER_TO_RXFIFO0;
        f.FilterID1 = ids[i]; f.FilterID2 = 0x7FFu;
        (void)HAL_FDCAN_ConfigFilter(&s_can, &f);
    }
    (void)HAL_FDCAN_ConfigGlobalFilter(&s_can, FDCAN_REJECT, FDCAN_REJECT, FDCAN_REJECT_REMOTE, FDCAN_REJECT_REMOTE);
    (void)HAL_FDCAN_Start(&s_can);
}

bool port_can_send(const can_frame_t *f)
{
    FDCAN_TxHeaderTypeDef h = {0};
    if ((port_can_state() == PORT_CAN_BUS_OFF) || (HAL_FDCAN_GetTxFifoFreeLevel(&s_can) == 0u)) { return false; }
    h.Identifier = f->id; h.IdType = FDCAN_STANDARD_ID; h.TxFrameType = FDCAN_DATA_FRAME;
    h.DataLength = FDCAN_DLC_BYTES_8; h.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
    h.BitRateSwitch = FDCAN_BRS_OFF; h.FDFormat = FDCAN_CLASSIC_CAN; h.TxEventFifoControl = FDCAN_NO_TX_EVENTS;
    return HAL_FDCAN_AddMessageToTxFifoQ(&s_can, &h, (uint8_t *)f->data) == HAL_OK;
}

bool port_can_recv(can_frame_t *f)
{
    FDCAN_RxHeaderTypeDef h;
    uint8_t d[64];
    uint32_t fifo;
    if (HAL_FDCAN_GetRxFifoFillLevel(&s_can, FDCAN_RX_FIFO1) > 0u) { fifo = FDCAN_RX_FIFO1; }
    else if (HAL_FDCAN_GetRxFifoFillLevel(&s_can, FDCAN_RX_FIFO0) > 0u) { fifo = FDCAN_RX_FIFO0; }
    else { return false; }
    if (HAL_FDCAN_GetRxMessage(&s_can, fifo, &h, d) != HAL_OK) { return false; }
    f->id = h.Identifier;
    f->dlc = (uint8_t)((h.DataLength <= FDCAN_DLC_BYTES_8) ? h.DataLength : 8u);
    memcpy(f->data, d, 8u);
    return true;
}

port_can_state_t port_can_state(void)
{
    uint32_t psr = FDCAN1->PSR;
    if ((psr & FDCAN_PSR_BO) != 0u) { return PORT_CAN_BUS_OFF; }
    return ((psr & FDCAN_PSR_EP) != 0u) ? PORT_CAN_PASSIVE : PORT_CAN_ACTIVE;
}
void port_can_restart(void) { CLEAR_BIT(FDCAN1->CCCR, FDCAN_CCCR_INIT); }  /* then 128 x 11 recessive bits */

/* --------------------------------------------------------------------- ADC */
static ADC_HandleTypeDef s_adc;

static uint32_t adc_mv(uint32_t channel)
{
    ADC_ChannelConfTypeDef c = {0};
    c.Channel = channel; c.Rank = ADC_REGULAR_RANK_1; c.SamplingTime = ADC_SAMPLETIME_247CYCLES_5;
    c.SingleDiff = ADC_SINGLE_ENDED; c.OffsetNumber = ADC_OFFSET_NONE;
    (void)HAL_ADC_ConfigChannel(&s_adc, &c);
    (void)HAL_ADC_Start(&s_adc);
    if (HAL_ADC_PollForConversion(&s_adc, 2u) != HAL_OK) { return 0u; }
    return (HAL_ADC_GetValue(&s_adc) * 3300u) / 4095u;
}

/* one conversion per 10 ms is enough and keeps the callers fast */
static int32_t s_vbat, s_temp;
static void adc_task(void)
{
    /* NTC 10k B3435 to GND with 10k pull-up: voltage at 3.3 V from -40 to +125 degC */
    static const uint16_t mv[] = { 3180, 3088, 2942, 2737, 2474, 2167, 1841, 1525, 1240, 996, 795, 633, 505, 405, 326, 264, 215, 195 };
    static const int16_t  dc[] = { -400, -300, -200, -100, 0, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000, 1100, 1200, 1250 };
    static uint32_t t;
    uint32_t now = HAL_GetTick();
    if ((now - t) < 10u) { return; }
    t = now;
    int32_t v = (int32_t)adc_mv(ADC_CHANNEL_1) * VBAT_DIV_NUM + VBAT_DIODE_MV;
    s_vbat = (s_vbat == 0) ? v : (s_vbat + ((v - s_vbat) / 8));
    int32_t n = (int32_t)adc_mv(ADC_CHANNEL_2);
    uint8_t i = 1u;
    while ((i < 17u) && (n < (int32_t)mv[i])) { i++; }
    if (n > (int32_t)mv[0]) { n = mv[0]; }
    s_temp = dc[i - 1u] + (((int32_t)mv[i - 1u] - n) * (dc[i] - dc[i - 1u])) / ((int32_t)mv[i - 1u] - (int32_t)mv[i]);
}
int32_t port_vbat_mv(void) { return s_vbat; }
int32_t port_temp_dc(void) { return s_temp; }

/* ------------------------------------------------------------- small stuff */
static port_reset_t s_reason;
static bool     s_sleep;
static uint32_t s_awake_since;
static volatile bool s_can_edge;

uint32_t port_millis(void) { return HAL_GetTick(); }
port_reset_t port_reset_reason(void) { return s_reason; }
void port_reset(void) { NVIC_SystemReset(); }
void port_led(port_led_t l, bool on)
{
    static const uint16_t pin[3] = { LED_STATUS_PIN, LED_LINK_PIN, LED_FAULT_PIN };
    HAL_GPIO_WritePin(LED_PORT, pin[l], on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
void port_modem_power(bool on) { HAL_GPIO_WritePin(MDM_EN_PORT, MDM_EN_PIN, on ? GPIO_PIN_SET : GPIO_PIN_RESET); }
void port_modem_pwrkey(bool p) { HAL_GPIO_WritePin(MDM_KEY_PORT, MDM_KEY_PIN, p ? GPIO_PIN_SET : GPIO_PIN_RESET); }

bool port_nvm_read(uint8_t slot, void *buf, size_t len)
{
    memcpy(buf, (const void *)(FLASH_NVM_ADDR + ((uint32_t)slot * FLASH_PAGE_SIZE)), len);
    return true;
}
bool port_nvm_write(uint8_t slot, const void *buf, size_t len)
{
    uint8_t tmp[PORT_NVM_SLOT_SIZE];
    uint32_t a = FLASH_NVM_ADDR + ((uint32_t)slot * FLASH_PAGE_SIZE);
    if (len > sizeof tmp) { return false; }
    memset(tmp, 0xFF, sizeof tmp);
    memcpy(tmp, buf, len);
    return board_flash_erase(a, FLASH_PAGE_SIZE) && board_flash_write(a, tmp, (uint32_t)((len + 7u) & ~7u));
}

/* -------------------------------------------------- sleep (STOP 1 + RTC) */
static RTC_HandleTypeDef s_rtc;
void RTC_WKUP_IRQHandler(void) { HAL_RTCEx_WakeUpTimerIRQHandler(&s_rtc); }
void EXTI15_10_IRQHandler(void)
{
    if (__HAL_GPIO_EXTI_GET_IT(GPIO_PIN_11) != 0u) { __HAL_GPIO_EXTI_CLEAR_IT(GPIO_PIN_11); s_can_edge = true; }
}

static void rtc_open(void)
{
    RCC_PeriphCLKInitTypeDef c = {0};
    HAL_PWR_EnableBkUpAccess();
    c.PeriphClockSelection = RCC_PERIPHCLK_RTC; c.RTCClockSelection = RCC_RTCCLKSOURCE_LSI;
    (void)HAL_RCCEx_PeriphCLKConfig(&c);
    __HAL_RCC_RTC_ENABLE();
    __HAL_RCC_RTCAPB_CLK_ENABLE();
    s_rtc.Instance = RTC;
    s_rtc.Init.HourFormat = RTC_HOURFORMAT_24;
    s_rtc.Init.AsynchPrediv = 127u; s_rtc.Init.SynchPrediv = 249u;     /* 32 kHz -> 1 Hz */
    s_rtc.Init.OutPut = RTC_OUTPUT_DISABLE;
    (void)HAL_RTC_Init(&s_rtc);
    HAL_NVIC_SetPriority(RTC_WKUP_IRQn, 3u, 0u);
    HAL_NVIC_EnableIRQ(RTC_WKUP_IRQn);
}

void port_sleep(bool enter)
{
    GPIO_InitTypeDef g = {0};
    s_sleep = enter;
    s_awake_since = HAL_GetTick();
    HAL_GPIO_WritePin(CAN_STBY_PORT, CAN_STBY_PIN, enter ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GNSS_EN_PORT, GNSS_EN_PIN, enter ? GPIO_PIN_RESET : GPIO_PIN_SET);
    if (enter) {
        (void)HAL_RTCEx_SetWakeUpTimer_IT(&s_rtc, 3u, RTC_WAKEUPCLOCK_CK_SPRE_16BITS);    /* every 4 s */
        g.Pin = GPIO_PIN_11; g.Mode = GPIO_MODE_IT_FALLING;     /* EXTI on the CAN RX pin */
        g.Pull = GPIO_PULLUP;
        HAL_GPIO_Init(GPIOA, &g);
        g.Mode = GPIO_MODE_AF_PP; g.Alternate = GPIO_AF9_FDCAN1;    /* EXTI routing stays active */
        HAL_GPIO_Init(GPIOA, &g);
        SET_BIT(EXTI->IMR1, GPIO_PIN_11);
        SET_BIT(EXTI->FTSR1, GPIO_PIN_11);
        HAL_NVIC_SetPriority(EXTI15_10_IRQn, 3u, 0u);
        HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
    } else {
        HAL_NVIC_DisableIRQ(EXTI15_10_IRQn);
        CLEAR_BIT(EXTI->IMR1, GPIO_PIN_11);
        (void)HAL_RTCEx_DeactivateWakeUpTimer(&s_rtc);
    }
}

static void sleep_task(void)
{
    if (!s_sleep) { return; }
    if (s_can_edge) {
        /* give the application 2 s of normal reception to look at the ignition */
        s_can_edge = false;
        s_awake_since = HAL_GetTick();
        HAL_NVIC_DisableIRQ(EXTI15_10_IRQn);
        HAL_GPIO_WritePin(CAN_STBY_PORT, CAN_STBY_PIN, GPIO_PIN_RESET);
    }
    if ((HAL_GetTick() - s_awake_since) < 2000u) { return; }
    HAL_GPIO_WritePin(CAN_STBY_PORT, CAN_STBY_PIN, GPIO_PIN_SET);
    __HAL_GPIO_EXTI_CLEAR_IT(GPIO_PIN_11);
    HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
    do {
        port_wdg_kick();
        HAL_SuspendTick();
        HAL_PWREx_EnterSTOP1Mode(PWR_STOPENTRY_WFI);
        board_clock_init();
        HAL_ResumeTick();
        if (!s_can_edge) { uwTick += 4000u; }   /* RTC period; GNSS restores exact time later */
    } while (!s_can_edge);
}

/* ------------------------------------------------------------------- setup */
static void io_init(void)
{
    GPIO_InitTypeDef g = {0};
    RCC_PeriphCLKInitTypeDef c = {0};
    __HAL_RCC_GPIOA_CLK_ENABLE(); __HAL_RCC_GPIOB_CLK_ENABLE(); __HAL_RCC_GPIOC_CLK_ENABLE();
    c.PeriphClockSelection = RCC_PERIPHCLK_FDCAN | RCC_PERIPHCLK_ADC12 | RCC_PERIPHCLK_LPUART1;
    c.FdcanClockSelection = RCC_FDCANCLKSOURCE_PCLK1;
    c.Adc12ClockSelection = RCC_ADC12CLKSOURCE_SYSCLK;
    c.Lpuart1ClockSelection = RCC_LPUART1CLKSOURCE_PCLK1;
    (void)HAL_RCCEx_PeriphCLKConfig(&c);
    __HAL_RCC_FDCAN_CLK_ENABLE(); __HAL_RCC_USART1_CLK_ENABLE(); __HAL_RCC_USART3_CLK_ENABLE();
    __HAL_RCC_LPUART1_CLK_ENABLE(); __HAL_RCC_ADC12_CLK_ENABLE();

    g.Speed = GPIO_SPEED_FREQ_LOW;
    g.Mode = GPIO_MODE_OUTPUT_PP;
    g.Pin = CAN_STBY_PIN; HAL_GPIO_Init(CAN_STBY_PORT, &g);
    g.Pin = MDM_EN_PIN | MDM_KEY_PIN | GNSS_EN_PIN | LED_STATUS_PIN | LED_LINK_PIN | LED_FAULT_PIN; HAL_GPIO_Init(GPIOC, &g);
    HAL_GPIO_WritePin(GNSS_EN_PORT, GNSS_EN_PIN, GPIO_PIN_SET);
    g.Mode = GPIO_MODE_ANALOG; g.Pin = GPIO_PIN_0 | GPIO_PIN_1; HAL_GPIO_Init(GPIOA, &g);
    g.Mode = GPIO_MODE_AF_PP; g.Pull = GPIO_PULLUP;
    g.Alternate = GPIO_AF9_FDCAN1;  g.Pin = GPIO_PIN_11 | GPIO_PIN_12; HAL_GPIO_Init(GPIOA, &g);
    g.Alternate = GPIO_AF7_USART1;  g.Pin = GPIO_PIN_9 | GPIO_PIN_10;  HAL_GPIO_Init(GPIOA, &g);
    g.Alternate = GPIO_AF12_LPUART1; g.Pin = GPIO_PIN_2 | GPIO_PIN_3;  HAL_GPIO_Init(GPIOA, &g);
    g.Alternate = GPIO_AF7_USART3;  g.Pin = GPIO_PIN_10 | GPIO_PIN_11; HAL_GPIO_Init(GPIOB, &g);

    uart_open(&s_uart[0], USART1, 160000000u / 115200u, USART1_IRQn);
    uart_open(&s_uart[1], USART3, 160000000u / 9600u, USART3_IRQn);
    uart_open(&s_uart[2], LPUART1, (uint32_t)((160000000ull * 256u) / 115200u), LPUART1_IRQn);

    s_adc.Instance = ADC1;
    s_adc.Init.ClockPrescaler = ADC_CLOCK_ASYNC_DIV4;
    s_adc.Init.Resolution = ADC_RESOLUTION_12B;
    s_adc.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    s_adc.Init.ScanConvMode = ADC_SCAN_DISABLE;
    s_adc.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
    s_adc.Init.NbrOfConversion = 1u;
    s_adc.Init.ExternalTrigConv = ADC_SOFTWARE_START;
    s_adc.Init.Overrun = ADC_OVR_DATA_OVERWRITTEN;
    (void)HAL_ADC_Init(&s_adc);
    (void)HAL_ADCEx_Calibration_Start(&s_adc, ADC_SINGLE_ENDED);
}

void SysTick_Handler(void) { HAL_IncTick(); }

int main(void)
{
    SCB->VTOR = FLASH_APP_ADDR;
    __enable_irq();
    s_reason = ((RCC->CSR & RCC_CSR_IWDGRSTF) != 0u) ? PORT_RST_WATCHDOG :
               (((RCC->CSR & RCC_CSR_SFTRSTF) != 0u) ? PORT_RST_SOFTWARE : PORT_RST_POWER);
    RCC->CSR |= RCC_CSR_RMVF;
    HAL_Init();
    board_clock_init();
    board_iwdg_start();
    io_init();
    board_xflash_init();
    can_open();
    rtc_open();
    adc_task();
    tcu_init();
    for (;;) {
        adc_task();
        tcu_task();
        sleep_task();
        if (!s_sleep) { __WFI(); }      /* next SysTick or UART interrupt */
    }
}
