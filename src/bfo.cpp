// Experimental BFO for SSB on the DP-666, without wires.
//
// The TEF6686 has an AM envelope detector only. SSB becomes audible on such a detector when a carrier (BFO) is
// added at the RF input. Here the ESP32 makes that carrier: the audio PLL (APLL) clocks I2S0, and its master clock is
// sent to GPIO0 (CLK_OUT1). GPIO0 goes only to the BOOT button on the DP-666; the trace radiates a weak signal that
// the SW input picks up. The pin is driven at the weakest strength, so pressing BOOT meanwhile does no harm.
// Frequency resolution is a few hertz (APLL fractional divider); accuracy follows the ESP32 crystal.
#include <Arduino.h>
#include "soc/rtc.h"
#include "soc/i2s_struct.h"
#include "soc/io_mux_reg.h"
#include "soc/gpio_periph.h"
#include "esp_private/periph_ctrl.h"
#include "driver/gpio.h"
#include "speech.h"
#include "soc/gpio_struct.h"

static uint32_t bfoHz = 0;
static gpio_drive_cap_t bfoDrive = GPIO_DRIVE_CAP_0;

// The converter test asks for full strength for a few seconds; normally the weakest (BOOT may be pressed).
void bfoSetStrong(bool strong) {
  bfoDrive = strong ? GPIO_DRIVE_CAP_3 : GPIO_DRIVE_CAP_0;
  gpio_set_drive_capability(GPIO_NUM_0, bfoDrive);
}
static bool bfoOn = false;

uint32_t bfoFrequency() { return bfoOn ? bfoHz : 0; }

// APLL: f = 40 MHz * (4 + sdm2 + sdm1 / 256 + sdm0 / 65536) / (2 * (o_div + 2)), VCO 350 - 500 MHz.
// The I2S0 master clock is f / div. Picks div and o_div so that the VCO is in range, then the fraction for hz.
static bool bfoProgram(uint32_t hz, uint32_t &real) {
  const double xtal = 40e6;
  for (uint32_t div = 2; div <= 255; div++) {
    for (uint32_t odiv = 0; odiv <= 31; odiv++) {
      double vco = (double)hz * div * 2.0 * (odiv + 2);
      if (vco < 350e6 || vco > 500e6) continue;
      double mult = vco / xtal - 4.0;
      uint32_t sdm2 = (uint32_t)mult;
      uint32_t frac = (uint32_t)((mult - sdm2) * 65536.0 + 0.5);
      if (frac >= 65536) { frac -= 65536; sdm2++; }
      if (sdm2 > 63) continue;
      rtc_clk_apll_enable(true);
      rtc_clk_apll_coeff_set(odiv, frac & 0xff, frac >> 8, sdm2);
      I2S0.clkm_conf.clka_en = 1;          // I2S0 clock from the APLL
      I2S0.clkm_conf.clkm_div_a = 1;
      I2S0.clkm_conf.clkm_div_b = 0;
      I2S0.clkm_conf.clkm_div_num = div;
      real = (uint32_t)(xtal * (4.0 + sdm2 + frac / 65536.0) / (2.0 * (odiv + 2)) / div + 0.5);
      return true;
    }
  }
  return false;
}

void bfoStart(uint32_t hz) {
  if (bfoOn && hz == bfoHz) return;
  if (!bfoOn) {
    periph_module_enable(PERIPH_I2S0_MODULE);
    PIN_FUNC_SELECT(PERIPHS_IO_MUX_GPIO0_U, FUNC_GPIO0_CLK_OUT1);
    WRITE_PERI_REG(PIN_CTRL, (READ_PERI_REG(PIN_CTRL) & ~0xF) | 0x0);   // CLK_OUT1 = I2S0 master clock
    gpio_set_drive_capability(GPIO_NUM_0, bfoDrive);
  }
  uint32_t real = 0;
  if (!bfoProgram(hz, real)) { DBG("[bfo] %lu Hz out of range\n", (unsigned long)hz); return; }
  bfoHz = hz;
  bfoOn = true;
  DBG("[bfo] %lu Hz (APLL gives %lu Hz)\n", (unsigned long)hz, (unsigned long)real);
}

void bfoStop() {
  if (!bfoOn) return;
  PIN_FUNC_SELECT(PERIPHS_IO_MUX_GPIO0_U, PIN_FUNC_GPIO);
  gpio_reset_pin(GPIO_NUM_0);
  pinMode(0, INPUT_PULLUP);
  rtc_clk_apll_enable(false);
  bfoOn = false;
  DBG("[bfo] off\n");
}

// Switches the BFO output on and off without reprogramming the APLL (used as AM modulation in the detector test).
void bfoGate(bool on) {
  if (!bfoOn) return;
  if (on) PIN_FUNC_SELECT(PERIPHS_IO_MUX_GPIO0_U, FUNC_GPIO0_CLK_OUT1);
  else { PIN_FUNC_SELECT(PERIPHS_IO_MUX_GPIO0_U, PIN_FUNC_GPIO); GPIO.enable_w1ts = 1; GPIO.out_w1tc = 1; }
}
