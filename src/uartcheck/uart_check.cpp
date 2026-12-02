// UART check on the gen 1 board with USART2 <-> USART3 crossed (Candas1/simplefoc-work#63).
// Both USARTs are on APB1: a loop between them works even with a wrong clock. The baud rate is checked by timing
// each transfer with the DWT cycle counter (CPU frequency checked against the host separately).
// Results in the global `uc` (read with pyOCD, tools are in the issue); nothing is printed.
#include <Arduino.h>

static HardwareSerial uart2(PA3, PA2);   // RX, TX (hoverboard-board-tester board_f103_gen1_dual.h)
static HardwareSerial uart3(PB11, PB10);

static const uint32_t BAUDS[] = {9600, 115200, 460800, 921600};
static const int NB = sizeof(BAUDS) / sizeof(BAUDS[0]);
static const int N = 32;  // bytes per transfer (RX ring buffer holds 63)

struct Result {
  uint32_t baud;
  uint32_t brr2, brr3;           // USART2 / USART3 BRR
  uint32_t good23, good32;       // bytes received correctly, 2 -> 3 and 3 -> 2 (N = all)
  uint32_t cycles23, cycles32;   // DWT cycles from the first write to the end of the last frame (TC)
};
struct UartCheck {
  uint32_t magic;       // 0x55A7C0DE when done
  uint32_t core_clock;  // SystemCoreClock
  uint32_t pclk1;
  uint32_t n_bytes;
  uint32_t runs;
  Result r[NB];
};
volatile UartCheck uc;

static uint32_t transfer(HardwareSerial &tx, USART_TypeDef *txreg, HardwareSerial &rx, uint32_t *cycles) {
  while (rx.available()) rx.read();
  // send directly through the register: HardwareSerial uses an interrupt, timing it would add its latency
  uint32_t t0 = DWT->CYCCNT;
  for (int i = 0; i < N; i++) {
    while (!(txreg->SR & USART_SR_TXE)) {}
    txreg->DR = (uint8_t)(i * 37 + 5);
  }
  while (!(txreg->SR & USART_SR_TC)) {}
  *cycles = DWT->CYCCNT - t0;
  delay(2);
  uint32_t good = 0;
  for (int i = 0; i < N && rx.available(); i++) {
    if (rx.read() == (uint8_t)(i * 37 + 5)) good++;
  }
  while (rx.available()) rx.read();
  return good;
}

void setup() {
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  uc.core_clock = SystemCoreClock;
  uc.pclk1 = HAL_RCC_GetPCLK1Freq();
  uc.n_bytes = N;
}

void loop() {
  // again at every run: a debugger disconnect (pyOCD) clears DEMCR.TRCENA, the counter then stops
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  for (int k = 0; k < NB; k++) {
    uart2.begin(BAUDS[k]);
    uart3.begin(BAUDS[k]);
    delay(5);
    uint32_t c23, c32;
    uint32_t g23 = transfer(uart2, USART2, uart3, &c23);
    uint32_t g32 = transfer(uart3, USART3, uart2, &c32);
    uc.r[k].baud = BAUDS[k];
    uc.r[k].brr2 = USART2->BRR;
    uc.r[k].brr3 = USART3->BRR;
    uc.r[k].good23 = g23;
    uc.r[k].good32 = g32;
    uc.r[k].cycles23 = c23;
    uc.r[k].cycles32 = c32;
    uart2.end();
    uart3.end();
  }
  uc.runs = uc.runs + 1;
  uc.magic = 0x55A7C0DE;
  delay(500);
}
