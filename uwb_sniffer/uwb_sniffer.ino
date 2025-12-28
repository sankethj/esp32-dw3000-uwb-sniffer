#include "dw3000.h"

#define APP_NAME "UWB Sniffer v1.0"

// connection pins
const uint8_t PIN_RST = 27; // reset pin
const uint8_t PIN_IRQ = 34; // irq pin
const uint8_t PIN_SS = 4;   // spi select pin

/* Default antenna delay values for 64 MHz PRF. See NOTE 2 below. */
#define TX_ANT_DLY 16385
#define RX_ANT_DLY 16385

/* Inter-ranging delay period, in milliseconds. */
#define RNG_DELAY_MS 1000
#define RNG_DELAY_MS1 200


#define REPORT_TIMESTAMP 1

// Nearby Interaction config
#define PCODE 3 // Preamble code
#define CHANNEL 9
#define STSMODE DWT_STS_MODE_1
#define STSLEN DWT_STS_LEN_64 // Length defined in 802.15.4z
#define SFD_TIMEOUT 256 + 64 // (maximum expected preamble length)
#define SFD_MODE 3 /*Should be 0 or 3 */

/* Default communication configuration. We use default non-STS DW mode. */
static dwt_config_t config = {
    5,                /* Channel number. */
    DWT_PLEN_128,     /* Preamble length. Used in TX only. */
    DWT_PAC8,         /* Preamble acquisition chunk size. Used in RX only. */
    9,                /* TX preamble code. Used in TX only. */
    9,                /* RX preamble code. Used in RX only. */
    1,                /* 0 to use standard 8 symbol SFD, 1 to use non-standard 8 symbol, 2 for non-standard 16 symbol SFD and 3 for 4z 8 symbol SDF type */
    DWT_BR_6M8,       /* Data rate. */
    DWT_PHRMODE_STD,  /* PHY header mode. */
    DWT_PHRRATE_STD,  /* PHY header rate. */
    (129 + 8 - 8),    /* SFD timeout (preamble length + 1 + SFD length - PAC size). Used in RX only. */
    DWT_STS_MODE_OFF, /* STS disabled */
    DWT_STS_LEN_64,   /* STS length see allowed values in Enum dwt_sts_lengths_e */
    DWT_PDOA_M0       /* PDOA mode off */
};

/* Buffer to store received frame. See NOTE 1 below. */
static uint8_t rx_buffer[FRAME_LEN_MAX];

/* Hold copy of status register state here for reference so that it can be examined at a debug breakpoint. */
uint32_t status_reg;
/* Hold copy of frame length of frame received (if good) so that it can be examined at a debug breakpoint. */
uint16_t frame_len;

extern dwt_txconfig_t txconfig_options;
extern dwt_txconfig_t txconfig_options_ch9;

char buf[100];

#define UUS_TO_DWT_TIME 63898
#define DWTU_MAX ((0xffffffffff / 63898))

#if REPORT_TIMESTAMP
uint64_t rx_last = UINT32_MAX;
uint64_t rx_total = 0;
#endif

#if REPORT_TIMESTAMP
/**
 * Reports a timestamp in uus when the last frame has been received. The timestamp starts at 0 for the first frame.
 */
uint64_t get_timestamp() {
	uint64_t rx_now_dtu = get_rx_timestamp_u64();
	uint64_t rx_now_uus = (rx_now_dtu / UUS_TO_DWT_TIME);


	if (rx_last == UINT32_MAX) {
		rx_last = rx_now_uus;
	}else {
		uint64_t rx_diff = 0;
		if (rx_now_uus >= rx_last) {
			 rx_diff = rx_now_uus - rx_last;
		}else {
			rx_diff = DWTU_MAX - rx_last + rx_now_uus;
		}

		rx_total += rx_diff;
		rx_last = rx_now_uus;
	}

	return rx_total;
}
#endif

void setup()
{
  UART_init();
  test_run_info((unsigned char *)APP_NAME);

  /* Configure SPI rate, DW3000 supports up to 38 MHz */
  /* Reset DW IC */
  spiBegin(PIN_IRQ, PIN_RST);
  spiSelect(PIN_SS);

  delay(200); // Time needed for DW3000 to start up (transition from INIT_RC to IDLE_RC, or could wait for SPIRDY event)

  while (!dwt_checkidlerc()) // Need to make sure DW IC is in IDLE_RC before proceeding
  {
    UART_puts("IDLE FAILED\r\n");
    while (1)
      ;
  }

  dwt_softreset();
  delay(200);

  if (dwt_initialise(DWT_DW_INIT) == DWT_ERROR)
  {
    UART_puts("INIT FAILED\r\n");
    while (1)
      ;
  }

  // Enabling LEDs here for debug so that for each TX the D1 LED will flash on DW3000 red eval-shield boards.
  dwt_setleds(DWT_LEDS_ENABLE | DWT_LEDS_INIT_BLINK);

  // Configure DW IC. See NOTE 5 below.
  if (dwt_configure(&config)) // if the dwt_configure returns DWT_ERROR either the PLL or RX calibration has failed the host should reset the device
  {
    UART_puts("CONFIG FAILED\r\n");
    while (1)
      ;
  }

  /* Configure the TX spectrum parameters (power, PG delay and PG count) */
  if(config_options.chan == 5)
  {
      dwt_configuretxrf(&txconfig_options);
  }
  else
  {
      dwt_configuretxrf(&txconfig_options_ch9);
  }

    /* Apply default antenna delay value. See NOTE 2 below. */
  dwt_setrxantennadelay(RX_ANT_DLY);
  dwt_settxantennadelay(TX_ANT_DLY);

  /* Next can enable TX/RX states output on GPIOs 5 and 6 to help diagnostics, and also TX/RX LEDs */
  dwt_setlnapamode(DWT_LNA_ENABLE | DWT_PA_ENABLE);
}

void loop()
{
  
  /* Activate reception immediately. See NOTE 2 below. */
  dwt_rxenable(DWT_START_RX_IMMEDIATE);

  /* Poll until a frame is properly received or an error/timeout occurs. See NOTE 3 below.
   * STATUS register is 5 bytes long but, as the event we are looking at is in the first byte of the register, we can use this simplest API
   * function to access it. */
  while (!((status_reg = dwt_read32bitreg(SYS_STATUS_ID)) & (SYS_STATUS_RXFCG_BIT_MASK | SYS_STATUS_ALL_RX_ERR)))
  {
  };


  if ((status_reg & SYS_STATUS_RXFCG_BIT_MASK))
  {
    /* A frame has been received, copy it to our local buffer. */
    frame_len = dwt_read32bitreg(RX_FINFO_ID) & RX_FINFO_RXFLEN_BIT_MASK;

    if (frame_len <= FRAME_LEN_MAX)
    {
      dwt_readrxdata(rx_buffer, frame_len, 0); /* No need to read the FCS/CRC. */
      //if (USING_CRC_LEN) frame_len-=FCS_LEN; /* No need to read the CRC. This example uses CRC */ ---> dwt_readrxdata(rx_buffer, frame_len - FCS_LEN, 0);
    }

    /* Clear good RX frame event in the DW IC status register. */
    dwt_write32bitreg(SYS_STATUS_ID, SYS_STATUS_RXFCG_BIT_MASK);

    #if REPORT_TIMESTAMP
      uint64_t timestamp = get_timestamp();
      // sensniff_rx_frame_timestamp(empty_buffer, 1, timestamp);
  // #else
  //     sensniff_rx_frame(empty_buffer, 1);
    #endif

    test_run_info((unsigned char *)"Frame Received");
    snprintf(buf, sizeof(buf), "Timestamp: %llu  Frame_Length: %u\r\n", (unsigned long long)timestamp, frame_len);
    UART_puts(buf);

    char out[256];
    int pos = 0;

    for (uint16_t i = 0; i < frame_len && pos < (int)sizeof(out) - 4; i++) {
        pos += snprintf(out + pos, sizeof(out) - pos, "%02X ", rx_buffer[i]);
    }

    out[pos++] = '\r';
    out[pos++] = '\n';
    out[pos++] = '\n';
    out[pos]   = '\0';

    UART_puts(out);

    /* Clear RX error events in the DW IC status register. */
    dwt_write32bitreg(SYS_STATUS_ID, SYS_STATUS_ALL_RX_GOOD | SYS_STATUS_ALL_RX_TO | SYS_STATUS_ALL_RX_ERR);

    Sleep(RNG_DELAY_MS1);

  }
  else
  {
    /* Clear RX error events in the DW IC status register. */
    dwt_write32bitreg(SYS_STATUS_ID, SYS_STATUS_ALL_RX_GOOD | SYS_STATUS_ALL_RX_TO | SYS_STATUS_ALL_RX_ERR);

    Sleep(RNG_DELAY_MS);
  }
}
/*****************************************************************************************************************************************************
 * NOTES:
 *
 * 1. In this example, maximum frame length is set to 127 bytes which is 802.15.4 UWB standard maximum frame length. DW IC supports an extended
 *    frame length (up to 1023 bytes long) mode which is not used in this example.
 * 2. Manual reception activation is performed here but DW IC offers several features that can be used to handle more complex scenarios or to
 *    optimise system's overall performance (e.g. timeout after a given time, automatic re-enabling of reception in case of errors, etc.).
 * 3. We use polled mode of operation here to keep the example as simple as possible, but RXFCG and error/timeout status events can be used to generate
 *    interrupts. Please refer to DW IC User Manual for more details on "interrupts".
 ****************************************************************************************************************************************************/