#pragma once

#include <atomic>

//#include "../global_state.h"

#include "../boards/board.h"
#include "esp_lcd_panel_io.h"
#include "ui.h"
#include "ui_helpers.h"
#include "button.h"
#include "ui_ipc.h"
#include "stratum/stratum_manager.h"
#include "hc_screens.h"

/* INCLUDES ------------------------------------------------------------------*/

/* MACROS --------------------------------------------------------------------*/

// GPIO for buttons
#define PIN_BUTTON_1 (gpio_num_t) 14 // Button 1 GPIO pin
#define PIN_BUTTON_2 (gpio_num_t) 0  // Button 2 GPIO pin

// Display settings
#define TDISPLAYS3_LCD_PIXEL_CLOCK_HZ (6528000)                             // Pixel clock for LCD in Hz (60 FPS, 170 x 320 pixels)
#define TDISPLAYS3_LCD_BK_LIGHT_ON_LEVEL 1                                  // Backlight ON level (1: ON, 0: OFF)
#define TDISPLAYS3_LCD_BK_LIGHT_OFF_LEVEL !TDISPLAYS3_LCD_BK_LIGHT_ON_LEVEL // Backlight OFF level

// GPIO pin numbers for LCD data lines
#define TDISPLAYS3_PIN_NUM_DATA0 (gpio_num_t) 39
#define TDISPLAYS3_PIN_NUM_DATA1 (gpio_num_t) 40
#define TDISPLAYS3_PIN_NUM_DATA2 (gpio_num_t) 41
#define TDISPLAYS3_PIN_NUM_DATA3 (gpio_num_t) 42
#define TDISPLAYS3_PIN_NUM_DATA4 (gpio_num_t) 45
#define TDISPLAYS3_PIN_NUM_DATA5 (gpio_num_t) 46
#define TDISPLAYS3_PIN_NUM_DATA6 (gpio_num_t) 47
#define TDISPLAYS3_PIN_NUM_DATA7 (gpio_num_t) 48

// Other LCD control pins
#define TDISPLAYS3_PIN_RD GPIO_NUM_9                // LCD read pin
#define TDISPLAYS3_PIN_PWR (gpio_num_t) 15          // LCD power control pin
#define TDISPLAYS3_PIN_NUM_PCLK GPIO_NUM_8          // LCD pixel clock (WR) pin
#define TDISPLAYS3_PIN_NUM_CS (gpio_num_t) 6        // LCD chip select pin
#define TDISPLAYS3_PIN_NUM_DC (gpio_num_t) 7        // LCD data/command pin
#define TDISPLAYS3_PIN_NUM_RST (gpio_num_t) 5       // LCD reset pin
#define TDISPLAYS3_PIN_NUM_BK_LIGHT (gpio_num_t) 38 // LCD backlight control pin

// LCD resolution and buffer size
#define TDISPLAYS3_LCD_H_RES 320                                            // Horizontal resolution
#define TDISPLAYS3_LCD_V_RES 170                                            // Vertical resolution
#define LVGL_LCD_BUF_SIZE (TDISPLAYS3_LCD_H_RES * TDISPLAYS3_LCD_V_RES) / 4 // Buffer size for display

// Bit sizes for LCD commands and parameters
#define TDISPLAYS3_LCD_CMD_BITS 8   // Bits for LCD commands
#define TDISPLAYS3_LCD_PARAM_BITS 8 // Bits for LCD parameters

// Alignment settings for PSRAM and SRAM transfers
#define LCD_PSRAM_TRANS_ALIGN 64 // Alignment for PSRAM transfers
#define LCD_SRAM_TRANS_ALIGN 4   // Alignment for SRAM transfers

// Display screen states
#define STATE_ONINIT 0    // Initial screen state
#define STATE_SPLASH1 1   // First splash screen
#define STATE_INIT_OK 2   // Initialization complete
#define SCREEN_PORTAL 3   // Portal screen
#define SCREEN_MINING 4   // Mining screen
#define SCREEN_BTCPRICE 5 // BTC price screen
#define SCREEN_SETTINGS 6 // Settings screen
#define SCREEN_LOG 7      // Log screen
#define SCREEN_GLBSTATS 8 // Global Mining stats screen

/* CLASS DECLARATION -----------------------------------------------------*/
class System;

class DisplayDriver {
  public:
    // display state machine
    enum class UiState : uint8_t {
        Splash1,
        Splash2,
        Wait,
        Portal,
        Mining,
        SettingsScreen,
        BTCScreen,
        GlobalStats,
        ShowQR,
        Identify,
        PowerOff,
        NOP,
        // hcukOS beta4: branded screens (only once built, see hc_lcd.h)
        HcHome,
        HcPools,
        HcTemps,
        HcBest,
        HcSplash,
        // v2: stats, coin price + height, big logo (auto-rotating)
        HcStats,
        HcPrice,
        HcLogo,
        HcQr
    };

  protected:
    UiState m_state = UiState::NOP;
    int64_t m_stateStart_us = 0;

    pthread_mutex_t m_lvglMutex;
    std::atomic<bool> m_ready{false};      // hcukOS beta3: init() finished, LVGL task running
    std::atomic<bool> m_lvglStuck{false};  // hcukOS beta3: last try-lock timed out
    bool m_animationsEnabled;   // Flag for enabling animations
    int64_t m_lastKeypressTime; // Time of the last keypress event
    bool m_displayIsOn;         // Flag indicating if the display is currently on
    int m_nextScreen;           // The next screen to display
    bool m_isActiveOverlay;     // flag if we have an overlay. LED light is forced to be on
    bool m_foundBlockOverlay = false; // found-block image is shown, closed by a button press
    uint32_t m_identifyDuration_ms = 60000;
    char m_portalWifiName[30];  // WiFi name displayed on the portal screen

    // cache settings to not hammer the NVS
    bool m_isAutoScreenOffEnabled;
    uint16_t m_tempControlMode;
    uint16_t m_fanSpeed;

    bool m_showFoundBlockEnabled = true;

    lv_obj_t *m_countdownLabel = nullptr; // Label object for the countdown timer
    bool m_countdownActive = false;       // Flag for countdown timer activity
    int64_t m_countdownStartTime = 0;     // Start time for the countdown

    unsigned int m_btcPrice; // Current Bitcoin price
    uint32_t m_blockHeight; // Current Bitcoin price

    // Shutdown countdown state
    bool m_shutdownCountdownActive;
    int64_t m_shutdownStartTime;
    lv_obj_t* m_shutdownLabel;
    int64_t m_buttonIgnoreUntil_us;
    bool m_screenAnimationRunning = false;

    UI *m_ui;

    // hcukOS beta4: branded screens, built lazily by the LVGL task (never by other tasks)
    HcScreens *m_hc = nullptr;
    bool m_hcTried = false;
    int64_t m_hcCheckUs = 0;
    pthread_mutex_t m_hcDataMutex = PTHREAD_MUTEX_INITIALIZER; // guards m_hcPending only
    HcLcdData m_hcPending;           // written by the system task
    HcLcdData m_hcApplied;           // LVGL task copy (members: off the task stacks)
    bool m_hcPausedShown = false;
    uint32_t m_hcQrGen = 0;          // v2: pool QR link generation applied
    int8_t m_hcCh[STRATUM_MAX_CONN] = {}; // v2: connection of each LCD pool row    // v2: "HASHING PAUSED" banner (LVGL task)
    int m_hcPricePage = 0;           // v2.0.0-alpha.2: page of the multi-coin price screen
    int m_hcRotSec = 10;             // v2: LCD rotation interval (0 = off)
    bool m_hcFollowTheme = false;
    char m_hcWebTheme[24] = "hcukos";
    volatile bool m_hcDataNew = false;
    char m_hcNames[6][24] = {};
    int64_t m_hcNamesUs = 0;
    uint32_t m_hcSplGen = 0xffffffff;
    int m_hcSplIdx = 0;
    int64_t m_hcSplNextUs = 0;
    bool m_hcSplAuto = false;        // idle slideshow (returns to home)
    int m_hcSplShown = 0;
    int m_hcLogoIdx = 0;
    uint32_t m_hcApplySeq = 0;    // beta6: splashApply requests seen
    uint32_t m_hcLogoGen = 0xffffffff; // beta6: custom home logo changes
    int64_t m_hcLogoNextUs = 0;
    int m_hcRunMode = 1, m_hcRunSec = 10, m_hcIdleSec = 60;
    bool m_hcLogoTile = true;
    int64_t m_hcSettingsUs = 0;
    void hcLvglService(int64_t now);  // LVGL task: build / update / slideshow
    // beta5: LCD alert overlay + quiet hours
    uint32_t m_hcAlertSeq = 0;
    int64_t m_hcAlertUntilUs = 0; // 0 = no timeout (rc.2: POSSIBLE BLOCK! / NEW ALL-TIME BEST latch)
    uint8_t m_hcAlertType = 0;    // rc.2: type of the alert on screen
    bool m_hcQuietPrev = false;
    void hcAlertService(int64_t now);
    bool hcBuild();
    bool hcActive() const { return m_hc != nullptr; }
    // v2.0.0-alpha.4: boot hold. With the hcukOS screens expected, the boot splash (Splash1) stays up
    // with a small status line until they are built, instead of Splash2 + the stock mining screen.
    bool m_hcHoldDecided = false;
    volatile bool m_hcHold = false;
    volatile bool m_hcMiningReq = false;   // the system task asked for the mining screen (has an IP)
    int64_t m_hcMiningReqUs = 0;
    int64_t m_hcHoldStatusUs = 0;
    int64_t m_hcSplash1CleanUs = 0;
    bool m_hcSwitchPending = false;        // built while the stock screens were up: switch once
    lv_obj_t *m_hcHoldLabel = nullptr;
    char m_hcHoldText[64] = {};
    char m_hcIp[20] = {};
    bool hcHoldWanted();
    void hcHoldBegin();
    void hcHoldEnd(int64_t now, bool toStock);
    void hcHoldService(int64_t now);
    static void hcScreenLoaded(lv_event_t *e);

    // Helper methods for LVGL handling
    static bool notifyLvglFlushReady(esp_lcd_panel_io_handle_t panelIo, esp_lcd_panel_io_event_data_t *edata, void *userCtx);
    static void lvglFlushCallback(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *colorMap);

    // Enables or disables animations for LVGL
    void enableLvglAnimations(bool enable);

    void updateBTCprice(void);

    // Display-related functions
    bool displayTurnOff();         // Turn off the display
    bool displayTurnOn();          // Turn on the display
    void startCountdown();         // Start the screen countdown timer
    void displayHideCountdown();   // Hide the countdown overlay
    void checkAutoTurnOffScreen(); // Check if the screen should auto-turn off
    void increaseLvglTick();       // Increments the LVGL tick counter

    // Button initialization and handling
    void buttonsInit();                    // Initialize GPIO buttons


    // Screen switching logic
    void changeScreen(uint64_t now);   // Change between screens
    void updateBtcPrice();             // Update Bitcoin price on the screen
    void updateGlobalMiningStats();    // Update Global mining stats

    // LVGL task handling
    bool mainCreatSysteTasks();                    // Creates system tasks for LVGL (false = failed)
    static void lvglTimerTaskWrapper(void *param); // Wrapper for LVGL timer task
    void lvglTimerTask(void *param);               // LVGL timer task implementation

    // display state machine
    bool enterState(UiState s, int64_t now);
    void updateState(int64_t now, bool btn1Press, bool btn2Press, bool btnBothLongPress);

    bool ledControl(bool btn1, bool btn2);        // returns true if LED was switched on/off

    // Display initialization
    lv_obj_t *initTDisplayS3(); // Initialize the TDisplay S3

    void updateHashrate(System *module, StratumManager *manager, float power, int pool);               // Update the hashrate display
    void updateShares(StratumManager *manager, int pool);                              // Update the shares information on the display
    void updateTime(System *module);                                // Update the time display
    void lvglAnimations(bool enable);                               // Enable or disable LVGL animations

    void hideFoundBlockOverlay();

    void startShutdownCountdown();
    void updateShutdownCountdown();
    void hideShutdownCountdown();

    void handleAutoOffAndOverlays();
    void handleUiQueueMessages(ui_msg_t &msg, int64_t tnow);
    void processButtons(Button &btn1, Button &btn2, int64_t tnow, bool &btn1Press, bool &btn2Press, bool &btnBothLongPress);
    uint32_t handleLvglTick(int32_t &elapsed_Ani_cycles);

    void safe_screen_change(lv_obj_t * new_scr, lv_scr_load_anim_t anim_type, uint32_t speed, uint32_t delay);
  public:
    // Constructor
    DisplayDriver();
    // Public methods
    void init(Board *board);                                        // Initialize the display system
    bool isReady() const { return m_ready.load(); }                // hcukOS beta3
    void updateWifiStatus(const char *message);                     // Update the WiFi status on the display
    void portalScreen(const char *message);                         // Switch to the portal screen
    void showError(const char *error_message, uint32_t error_code); // Show generic error
    void hideError();                                               // Hide error overlay
    void miningScreen();                                            // Switch to the mining screen
    void updateIpAddress(const char *ipAddressStr);                 // Update the displayed IP address
    void showFoundBlockOverlay();
    void updateGlobalState(int pool);                               // Update the global state on the display
    void updateCurrentSettings(int pool);                           // Update the current settings screen
    void updateHcScreens();                                         // hcukOS beta4: gather data for the branded screens
    void refreshScreen();                                           // Refresh the display
    void logMessage(const char *message);                           // Log a message to the display
    void waitForSplashs();
    void loadSettings();                                            // (re)load settings

    void setNetworkIcon(bool eth_connected);
    void setCanIcon();

    void setScreenAnimationRunning(bool state) {
      m_screenAnimationRunning = state;
    }

    UiState getState() {
      return m_state;
    }
};
