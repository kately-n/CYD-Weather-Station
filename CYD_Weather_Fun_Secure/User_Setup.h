// TFT_eSPI User_Setup.h for the ESP32 "Cheap Yellow Display" (ESP32-2432S028)
// Replace the file Arduino/libraries/TFT_eSPI/User_Setup.h with this one.
//
// Troubleshooting:
//  - Blank/white screen: swap ILI9341_2_DRIVER for ILI9341_DRIVER,
//    or try ST7789_DRIVER + TFT_INVERSION_ON
//  - Colors look inverted: add  #define TFT_INVERSION_ON

#define ILI9341_2_DRIVER   // some CYDs need this; use ILI9341_DRIVER if colors/orientation look off
#define TFT_WIDTH  240
#define TFT_HEIGHT 320
#define TFT_MISO 12
#define TFT_MOSI 13
#define TFT_SCLK 14
#define TFT_CS   15
#define TFT_DC   2
#define TFT_RST  -1
#define TFT_BL   21
#define TFT_BACKLIGHT_ON HIGH
#define USE_HSPI_PORT
#define SPI_FREQUENCY  55000000
#define SPI_READ_FREQUENCY 20000000
#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4
#define LOAD_FONT6
#define LOAD_FONT7
#define LOAD_FONT8
#define SMOOTH_FONT