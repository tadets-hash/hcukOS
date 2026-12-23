#include "../hashchaser/hc_service.h"
#include "../hashchaser/hc_guard.h"
#include "../hashchaser/hc_lcd.h"
#include "../hashchaser/hc_splash.h"
#include "../hashchaser/hc_logo.h"
#include "../hashchaser/hc_config.h"
#include "../hashchaser/hc_core.h"
#include "../stratum/stratum_manager_fallback.h"
#include "esp_heap_caps.h"
#include "../stratum/stratum_manager_hc.h"
#include <inttypes.h>
#include <stdio.h>
#include <atomic>

#include "lv_conf.h"

#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "ui.h"
#include "ui_ipc.h"
#include "ui_helpers.h"
#include "global_state.h"
#include "system.h"
#include "macros.h"
#include "button.h"

#include "nvs_config.h"
#include "displayDriver.h"

#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

static const char *TAG = "TDisplayS3";

#ifdef NERDQX
#define SPLASH1_TIMEOUT_MS 3000
#define SPLASH2_TIMEOUT_MS 5000
#elif defined(Q1370) || defined(Q1373)
#define SPLASH1_TIMEOUT_MS 3000
#define SPLASH2_TIMEOUT_MS 5000
#else
#define SPLASH1_TIMEOUT_MS 3000
#define SPLASH2_TIMEOUT_MS 3000
#endif

// small helpers
static inline int64_t now_us() { return esp_timer_get_time(); }
static inline int32_t elapsed_ms(int64_t start_us, int64_t now) {
    return static_cast<int32_t>((now - start_us) / 1000);
}

static void formatHashrate(char *buf, int len, float hashrate) {
    if (hashrate >= 10000.0) {
        snprintf(buf, len, "%d", (int) (hashrate + 0.5f));
    } else {
        snprintf(buf, len, "%.1f", hashrate);
    }
}

// ---------------------------------------------------------------------------------------------
// hcukOS beta3: the display must never block WiFi / web / mining.
// Every entry point used by other tasks (system task, HTTP handlers) takes the LVGL mutex with a
// timeout and simply skips the update when the display is not up yet, failed to initialise or the
// LVGL task hangs while holding the mutex. After one timeout further calls only try once (no
// waiting) until the mutex is obtainable again.
class LvglTryLock {
  public:
    LvglTryLock(pthread_mutex_t &m, bool ready, std::atomic<bool> &stuck) : m_mutex(m)
    {
        if (!ready) return;
        int waitMs = stuck.load() ? 0 : 2000;
        for (int t = 0;; t += 5) {
            if (pthread_mutex_trylock(&m_mutex) == 0) {
                m_ok = true;
                if (stuck.load()) {
                    stuck.store(false);
                    ESP_LOGW("display", "LVGL mutex free again");
                }
                return;
            }
            if (t >= waitMs) break;
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        if (!stuck.exchange(true)) ESP_LOGE("display", "LVGL mutex busy for 2 s: skipping display updates");
    }
    ~LvglTryLock()
    {
        if (m_ok) pthread_mutex_unlock(&m_mutex);
    }
    bool ok() const { return m_ok; }

  private:
    pthread_mutex_t &m_mutex;
    bool m_ok = false;
};

#define LVGL_TRY_LOCK_OR_RETURN(...)                                                                                 \
    LvglTryLock lvglLock(m_lvglMutex, m_ready.load(), m_lvglStuck);                                                  \
    if (!lvglLock.ok()) return __VA_ARGS__


DisplayDriver::DisplayDriver() {
    m_animationsEnabled = false;
    m_lastKeypressTime = 0;
    m_displayIsOn = false;
    m_countdownActive = false;
    m_countdownStartTime = 0;
    m_btcPrice = 0;
    m_blockHeight = 0;
    m_isActiveOverlay = false;
    m_lvglMutex = PTHREAD_MUTEX_INITIALIZER;
    m_isAutoScreenOffEnabled = false;
    m_tempControlMode = 0;
    m_fanSpeed = 0;
    m_shutdownCountdownActive = false;
    m_shutdownStartTime = 0;
    m_shutdownLabel = nullptr;
    m_buttonIgnoreUntil_us = 0;
}

void DisplayDriver::loadSettings() {
    // read the settings first (no lock needed for the plain fields; also works before init())
    bool autoOff = Config::isAutoScreenOffEnabled();
    int fanMode = SYSTEM_MODULE.getBoard()->getFanMode(0);
    int fanSpeed = Config::getFanSpeed();
    bool showBlock = Config::isShowBlockFoundEnabled();
    m_isAutoScreenOffEnabled = autoOff;
    m_tempControlMode = fanMode;
    m_fanSpeed = fanSpeed;
    m_showFoundBlockEnabled = showBlock;

    // when setting was changed, turn on the display LED (only if the display is up)
    LVGL_TRY_LOCK_OR_RETURN();
    if (!m_isAutoScreenOffEnabled) {
        displayTurnOn();
    }
}

bool DisplayDriver::notifyLvglFlushReady(esp_lcd_panel_io_handle_t panelIo, esp_lcd_panel_io_event_data_t* edata,
                                   void* userCtx) {
    lv_disp_drv_t* dispDriver = (lv_disp_drv_t*)userCtx;
    lv_disp_flush_ready(dispDriver);
    return false;
}

void DisplayDriver::lvglFlushCallback(lv_disp_drv_t* drv, const lv_area_t* area, lv_color_t* colorMap) {
    esp_lcd_panel_handle_t panelHandle = (esp_lcd_panel_handle_t)drv->user_data;
    int offsetx1 = area->x1;
    int offsetx2 = area->x2;
    int offsety1 = area->y1;
    int offsety2 = area->y2;
    // Copy buffer content to the display
    esp_lcd_panel_draw_bitmap(panelHandle, offsetx1, offsety1, offsetx2 + 1, offsety2 + 1, colorMap);
}

/************ DISPLAY TURN ON/OFF FUNCTIONS *************/
bool DisplayDriver::displayTurnOff(void) {
    if (!m_displayIsOn) {
        return false;
    }
    gpio_set_level(TDISPLAYS3_PIN_NUM_BK_LIGHT, TDISPLAYS3_LCD_BK_LIGHT_OFF_LEVEL);
    gpio_set_level(TDISPLAYS3_PIN_PWR, false);
    ESP_LOGI(TAG, "Screen off");
    m_displayIsOn = false;
    return true;
}

bool DisplayDriver::displayTurnOn(void) {
    if (m_displayIsOn) {
        return false;
    }
    gpio_set_level(TDISPLAYS3_PIN_PWR, true);
    gpio_set_level(TDISPLAYS3_PIN_NUM_BK_LIGHT, TDISPLAYS3_LCD_BK_LIGHT_ON_LEVEL);
    ESP_LOGI(TAG, "Screen on");
    m_displayIsOn = true;
    return true;
}

/************ AUTO TURN OFF DISPLAY FUNCTIONS *************/
void DisplayDriver::startCountdown(void) {
    m_countdownActive = true;
    m_countdownStartTime = esp_timer_get_time();

    if (m_countdownLabel == NULL) {
        lv_obj_t* currentScreen = lv_scr_act();
        lv_obj_t* blackBox = lv_obj_create(currentScreen);
        lv_obj_set_size(blackBox, 200, 100);
        lv_obj_set_style_bg_color(blackBox, lv_color_black(), LV_PART_MAIN);
        lv_obj_set_style_border_width(blackBox, 0, LV_PART_MAIN);
        lv_obj_align(blackBox, LV_ALIGN_CENTER, 0, 0);

        m_countdownLabel = lv_label_create(blackBox);
        lv_label_set_text(m_countdownLabel, "Turning screen off...");
        lv_obj_set_style_text_color(m_countdownLabel, lv_color_white(), LV_PART_MAIN);
        lv_obj_center(m_countdownLabel);
    }
}

void DisplayDriver::displayHideCountdown(void) {
    if (m_countdownLabel) {
        lv_obj_del(lv_obj_get_parent(m_countdownLabel));
        m_countdownLabel = NULL;
    }
}

void DisplayDriver::checkAutoTurnOffScreen(void) {
    if (!m_displayIsOn)
        return;

    int64_t currentTime = esp_timer_get_time();

    if ((currentTime - m_lastKeypressTime) > 30000000) {  // 30 seconds timeout
        if (!m_countdownActive) {
            startCountdown();
        }

        int64_t elapsedTime = (currentTime - m_countdownStartTime) / 1000000;  // Convert to seconds

        if (elapsedTime > 5) {
            displayHideCountdown();
            displayTurnOff();
            m_countdownActive = false;
        }

    } else {
        if (m_countdownActive) {
            displayHideCountdown();
            m_countdownActive = false;
        }
    }
}

void DisplayDriver::startShutdownCountdown() {
    if (m_shutdownCountdownActive) return;

    m_shutdownCountdownActive = true;
    m_isActiveOverlay = true;
    m_shutdownStartTime = esp_timer_get_time();

    lv_obj_t* scr = lv_scr_act();
    lv_obj_t* box = lv_obj_create(scr);
    lv_obj_set_size(box, 200, 100);
    lv_obj_set_style_bg_color(box, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_border_width(box, 0, LV_PART_MAIN);
    lv_obj_align(box, LV_ALIGN_CENTER, 0, 0);

    m_shutdownLabel = lv_label_create(box);
    lv_label_set_text(m_shutdownLabel, "Shutdown in 5");
    lv_obj_set_style_text_color(m_shutdownLabel, lv_color_white(), LV_PART_MAIN);
    lv_obj_center(m_shutdownLabel);
}

void DisplayDriver::updateShutdownCountdown() {
    if (!m_shutdownCountdownActive) return;

    int elapsed = (esp_timer_get_time() - m_shutdownStartTime) / 1000000;
    int remaining = 5 - elapsed;
    if (remaining < 0) remaining = 0;

    if (m_shutdownLabel) {
        char buf[32];
        snprintf(buf, sizeof(buf), "Shutdown in %d", remaining);
        lv_label_set_text(m_shutdownLabel, buf);
    }

    // After 5s → trigger shutdown
    if (elapsed >= 5) {
        hideShutdownCountdown();
        enterState(UiState::PowerOff, esp_timer_get_time());
    }
}

void DisplayDriver::hideShutdownCountdown() {
    if (m_shutdownLabel) {
        lv_obj_del(lv_obj_get_parent(m_shutdownLabel));
        m_shutdownLabel = nullptr;
    }
    m_shutdownCountdownActive = false;
    m_isActiveOverlay = false;
}


void DisplayDriver::increaseLvglTick() {
    lv_tick_inc(TDISPLAYS3_LVGL_TICK_PERIOD_MS);
}

// Refresh screen values
void DisplayDriver::refreshScreen(void) {
    // NOP
}

void DisplayDriver::showError(const char *error_message, uint32_t error_code) {
    LVGL_TRY_LOCK_OR_RETURN();
    // hide the overlay and free the memory in case it was open
    m_ui->hideErrorOverlay();

    // now show the (new) error overlay
    m_ui->showErrorOverlay(error_message, error_code);
    m_isActiveOverlay = true;
    refreshScreen();
}

void DisplayDriver::hideError() {
    LVGL_TRY_LOCK_OR_RETURN();
    // hide the overlay and free the memory
    m_ui->hideErrorOverlay();
    m_isActiveOverlay = false;
}

void DisplayDriver::showFoundBlockOverlay() {
    LVGL_TRY_LOCK_OR_RETURN();
    // hide the overlay and free the memory in case it was open
    m_ui->hideImageOverlay();

    // not enabled?
    if (!m_showFoundBlockEnabled) {
        return;
    }

    // now show the (new) image overlay
    m_ui->showImageOverlay(&ui_img_found_block_png);
    m_foundBlockOverlay = true;
    refreshScreen();
}

void DisplayDriver::hideFoundBlockOverlay() {
    // called from the LVGL task (button press) while the system task may show a new
    // one for another block
    PThreadGuard lock(m_lvglMutex);
    // hide the overlay and free the memory
    m_ui->hideImageOverlay();
    m_foundBlockOverlay = false;
}

void DisplayDriver::lvglTimerTaskWrapper(void *param) {
    DisplayDriver *display = (DisplayDriver*) param;
    display->lvglTimerTask(NULL);
}

void DisplayDriver::safe_screen_change(lv_obj_t * new_scr, lv_scr_load_anim_t anim_type, uint32_t speed, uint32_t delay)
{
    m_screenAnimationRunning = true;
    _ui_screen_change(new_scr, anim_type, speed, delay);

}

bool DisplayDriver::enterState(UiState s, int64_t now)
{
    // we already are in this state
    if (m_state == s) {
        return true;
    }
    UiState previousState = m_state;

    m_state = s;
    m_stateStart_us = now;

    switch (m_state) {
    case UiState::NOP:
        // NOP
        break;
    case UiState::Splash1:
        ESP_LOGI(TAG, "enter state splash1");
        enableLvglAnimations(true);
        break;

    case UiState::Splash2:
        ESP_LOGI(TAG, "enter state splash2");
        enableLvglAnimations(true);
        safe_screen_change(m_ui->ui_Splash2, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0);
        if (m_ui->ui_Splash1) { lv_obj_clean(m_ui->ui_Splash1); m_ui->ui_Splash1 = NULL; }
        break;

    case UiState::Wait:
        ESP_LOGI(TAG, "enter state wait");
        // Keep Splash2 visible — system task decides next screen (Portal or Mining).
        // Cleaning Splash2 here would leave an empty (white) screen with no replacement.
        break;

    case UiState::Portal:
        ESP_LOGI(TAG, "enter state portal");
        if (m_ui->ui_Splash2) { lv_obj_clean(m_ui->ui_Splash2); m_ui->ui_Splash2 = NULL; }
        enableLvglAnimations(true);
        safe_screen_change(m_ui->ui_PortalScreen, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0);
        break;

    case UiState::Mining:
        ESP_LOGI(TAG, "enter state mining");
        if (m_ui->ui_Splash2) { lv_obj_clean(m_ui->ui_Splash2); m_ui->ui_Splash2 = NULL; }
        enableLvglAnimations(true);
        if (previousState == UiState::GlobalStats) {
            safe_screen_change(m_ui->ui_MiningScreen, LV_SCR_LOAD_ANIM_MOVE_LEFT, 350, 0);
        } else {
            safe_screen_change(m_ui->ui_MiningScreen, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0);
        }
        break;

    case UiState::SettingsScreen:
        ESP_LOGI(TAG, "enter state settings screen");
        enableLvglAnimations(true);
        safe_screen_change(m_ui->ui_SettingsScreen, LV_SCR_LOAD_ANIM_MOVE_LEFT, 350, 0);
        break;

    case UiState::BTCScreen:
        ESP_LOGI(TAG, "enter state btc screen");
        enableLvglAnimations(true);
        safe_screen_change(m_ui->ui_BTCScreen, LV_SCR_LOAD_ANIM_MOVE_LEFT, 350, 0);
        break;

    case UiState::GlobalStats:
        ESP_LOGI(TAG, "enter state global stats");
        enableLvglAnimations(true);
        safe_screen_change(m_ui->ui_GlobalStats, LV_SCR_LOAD_ANIM_MOVE_LEFT, 350, 0);
        break;
    case UiState::ShowQR:
        ESP_LOGI(TAG, "enter qr state");
        enableLvglAnimations(true);
        safe_screen_change(m_ui->ui_qrScreen, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0);
        break;
    case UiState::Identify:
        ESP_LOGI(TAG, "enter state identify (blink %lums)", m_identifyDuration_ms);
        break;
    case UiState::HcHome:
    case UiState::HcPools:
    case UiState::HcTemps:
    case UiState::HcBest:
    case UiState::HcSplash:
    case UiState::HcStats:
    case UiState::HcPrice:
    case UiState::HcLogo:
    case UiState::HcQr: {
        // hcukOS beta4 branded screens
        lv_obj_t *scr = nullptr;
        if (m_hc) {
            scr = s == UiState::HcHome ? m_hc->home
                : s == UiState::HcPools ? m_hc->pools
                : s == UiState::HcTemps ? m_hc->temps
                : s == UiState::HcBest ? m_hc->best
                : s == UiState::HcStats ? m_hc->stats
                : s == UiState::HcPrice ? m_hc->price
                : s == UiState::HcLogo ? m_hc->logoHr
                : s == UiState::HcQr ? (m_hc->qrShown() ? m_hc->qr : nullptr) : m_hc->splash;
        }
        if (!scr) {
            m_state = previousState;
            return enterState(UiState::Mining, now);
        }
        if (m_ui->ui_Splash2) { lv_obj_clean(m_ui->ui_Splash2); m_ui->ui_Splash2 = NULL; }
        ESP_LOGI(TAG, "enter hcukOS screen %d", (int) s);
        if (s == UiState::HcPrice) { m_hcPricePage = 0; m_hc->setPricePage(0, m_hcApplied); }
        enableLvglAnimations(true);
        if (s == UiState::HcSplash) {
            m_hcSplShown = 0;
            m_hcSplNextUs = 0; // show the next image right away
        }
        bool fade = s == UiState::HcSplash || previousState == UiState::HcSplash || previousState == UiState::Mining ||
                    s == UiState::HcLogo || previousState == UiState::HcLogo ||
                    (int) previousState < (int) UiState::Mining;
        safe_screen_change(scr, fade ? LV_SCR_LOAD_ANIM_FADE_ON : LV_SCR_LOAD_ANIM_MOVE_LEFT, fade ? 400 : 350, 0);
        break;
    }
    case UiState::PowerOff:
        if (!m_ui->ui_PowerOffScreen) {
            m_ui->powerOffScreenInit();
        }
        enableLvglAnimations(false);
        safe_screen_change(m_ui->ui_PowerOffScreen, LV_SCR_LOAD_ANIM_NONE, 0, 0);
        // v2.1.0-rc4: only call shutdown() if not already shut down (during GitHub OTA,
        // the OTA task already holds POWER_MANAGEMENT_MODULE's lock while calling shutdown()).
        if (!POWER_MANAGEMENT_MODULE.isShutdown()) {
            POWER_MANAGEMENT_MODULE.shutdown();
        }
        break;
    }
    return true;
}


void DisplayDriver::updateState(int64_t now, bool btn1Press, bool btn2Press, bool btnBothLongPress)
{
    const int ms = elapsed_ms(m_stateStart_us, now);

    if (btnBothLongPress) {
        enterState(UiState::PowerOff, now);
        return;
    }

    switch (m_state) {
    case UiState::NOP:
        // NOP
        break;
    case UiState::Splash1:
        if (ms >= SPLASH1_TIMEOUT_MS) {
            // v2.0.0-alpha.4: hcukOS screens expected -> keep this splash (status line) instead of
            // Splash2 + the stock mining screen; the system task still waits the usual time
            if (!m_hcHoldDecided) {
                m_hcHoldDecided = true;
                if (hcHoldWanted()) hcHoldBegin();
            }
            if (!m_hcHold) {
                enterState(UiState::Splash2, now);
            } else if (ms >= SPLASH1_TIMEOUT_MS + SPLASH2_TIMEOUT_MS) {
                enterState(UiState::Wait, now);
            }
        }
        break;

    case UiState::Splash2:
        if (ms >= SPLASH2_TIMEOUT_MS) {
            enterState(UiState::Wait, now);
        }
        break;

    case UiState::Wait:
        // NOP
        break;

    case UiState::Portal:
        enterState(UiState::Portal, now);
        break;

    case UiState::Mining:
        if (ledControl(btn1Press, btn2Press)) {
            break;
        }
        if (btn1Press) {
            APIs_FETCHER.enableFetching();
            enterState(UiState::SettingsScreen, now);
        } else {
            enterState(UiState::Mining, now);
        }
        break;
    case UiState::SettingsScreen:
        if (ledControl(btn1Press, btn2Press)) {
            break;
        }
        if (btn1Press) {
            enterState(UiState::BTCScreen, now);
            APIs_FETCHER.enableFetching();
        }
        break;
    case UiState::BTCScreen:
        if (ledControl(btn1Press, btn2Press)) {
            break;
        }
        if (btn1Press) {
            enterState(UiState::GlobalStats, now);
        }
        break;
    case UiState::GlobalStats:
        if (ledControl(btn1Press, btn2Press)) {
            break;
        }
        if (btn1Press) {
            enterState(m_hc ? UiState::HcStats : UiState::Mining, now);
        }
        break;
    // v2: HcStats -> HcPrice -> HcLogo (auto-rotating while no button is pressed) -> HcHome -> ...
    case UiState::HcStats:
    case UiState::HcPrice:
    case UiState::HcLogo:
    case UiState::HcQr: {
        if (ledControl(btn1Press, btn2Press)) {
            break;
        }
        bool qr = m_hc && m_hc->qrShown();
        if (m_state == UiState::HcQr && !qr) { // link removed while shown
            enterState(UiState::HcStats, now);
            break;
        }
        UiState next = m_state == UiState::HcStats ? UiState::HcPrice
                     : m_state == UiState::HcPrice ? UiState::HcLogo
                     : (m_state == UiState::HcLogo && qr) ? UiState::HcQr : UiState::HcHome;
        bool rotDue = m_hcRotSec > 0 && !m_isActiveOverlay && !m_foundBlockOverlay && ms >= m_hcRotSec * 1000 &&
                      (now - m_lastKeypressTime) >= (int64_t) m_hcRotSec * 1000000LL;
        // v2.0.0-alpha.2: the price screen has a second page when 4..6 coins are mined (button and auto-rotate step through it)
        if (m_state == UiState::HcPrice && m_hc && (btn1Press || rotDue) && m_hcPricePage + 1 < m_hc->pricePages()) {
            m_hcPricePage++;
            m_hc->setPricePage(m_hcPricePage, m_hcApplied);
            m_stateStart_us = now;
            break;
        }
        if (btn1Press) {
            enterState(next, now);
        } else if (rotDue) {
            enterState(next == UiState::HcHome ? UiState::HcStats : next, now);
        }
        break;
    }
    // hcukOS beta4: HcHome -> HcPools -> HcTemps -> HcBest -> [images] -> stock screens -> HcStats
    case UiState::HcHome:
        if (ledControl(btn1Press, btn2Press)) {
            break;
        }
        if (btn1Press) {
            enterState(UiState::HcPools, now);
        } else if (m_hcRunMode == hc::RUN_IDLE && hc::splashRuntimeCount() > 0 && !m_isActiveOverlay &&
                   !m_foundBlockOverlay && ms >= m_hcIdleSec * 1000 &&
                   (now - m_lastKeypressTime) >= (int64_t) m_hcIdleSec * 1000000LL) {
            m_hcSplAuto = true;
            enterState(UiState::HcSplash, now);
        }
        break;
    case UiState::HcPools:
        if (ledControl(btn1Press, btn2Press)) {
            break;
        }
        if (btn1Press) enterState(UiState::HcTemps, now);
        break;
    case UiState::HcTemps:
        if (ledControl(btn1Press, btn2Press)) {
            break;
        }
        if (btn1Press) enterState(UiState::HcBest, now);
        break;
    case UiState::HcBest:
        if (ledControl(btn1Press, btn2Press)) {
            break;
        }
        if (btn1Press) {
            if (m_hcRunMode != hc::RUN_OFF && hc::splashRuntimeCount() > 0) {
                m_hcSplAuto = false;
                enterState(UiState::HcSplash, now);
            } else {
                enterState(m_hc ? UiState::HcStats : UiState::Mining, now);
            }
        }
        break;
    case UiState::HcSplash:
        if (m_hcSplAuto) {
            // idle slideshow: any button returns to the home screen
            if (btn1Press || btn2Press) {
                displayTurnOn();
                m_hcSplAuto = false;
                enterState(UiState::HcHome, now);
            } else if (hc::splashRuntimeCount() == 0 ||
                       m_hcSplShown > hc::splashRuntimeCount()) {
                m_hcSplAuto = false;
                enterState(UiState::HcHome, now);
            }
            break;
        }
        if (ledControl(btn1Press, btn2Press)) {
            break;
        }
        if (btn1Press || hc::splashRuntimeCount() == 0) enterState(m_hc ? UiState::HcStats : UiState::Mining, now);
        break;
    case UiState::ShowQR:
        if (btn1Press || btn2Press) {
            // abort enrollment
            otp.disableEnrollment();
            enterState(m_hc ? UiState::HcStats : UiState::Mining, now);
        }
        break;
    case UiState::Identify:
        if (btn1Press || btn2Press || (uint32_t) ms >= m_identifyDuration_ms) {
            m_isActiveOverlay = false;
            displayTurnOn();
            enterState(m_hc ? UiState::HcStats : UiState::Mining, now);
        } else {
            // blink: 500ms on, 500ms off
            if ((ms / 500) % 2 == 0) {
                displayTurnOn();
            } else {
                displayTurnOff();
            }
        }
        break;
    case UiState::PowerOff:
        // NOP
        break;
    }

}



void DisplayDriver::waitForSplashs() {
    // wait until state is not Splash1 or Splash2
    // hcukOS beta3: bounded (the splashes take ~5 s); a display that is not up / hangs never
    // blocks the system task
    for (int t = 0; (int) m_state < (int) UiState::Wait; t += 100) {
        if (t >= 20000) {
            ESP_LOGE(TAG, "display splash not finished after 20 s, continuing without it");
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

bool DisplayDriver::ledControl(bool btn1, bool btn2) {
    // btn1 turns it on
    if (btn1) {
        return displayTurnOn();
    }

    // btn2 toggles the LED
    if (btn2) {
        if (!m_displayIsOn) {
            return displayTurnOn();
        }
        return displayTurnOff();
    }
    return false;
}

uint32_t DisplayDriver::handleLvglTick(int32_t &elapsed_Ani_cycles)
{
    uint32_t wait_ms = 0;

    {
        PThreadGuard lock(m_lvglMutex);
        increaseLvglTick();
        wait_ms = lv_timer_handler();
    }
    hc::heartbeat(hc::HB_LVGL); // hcukOS: watched by the guard task (display fault detection)

    if (m_animationsEnabled) {
        const uint32_t fast_cap = 5; // ~200 FPS
        if (++elapsed_Ani_cycles > 80) {
            m_animationsEnabled = false;
            elapsed_Ani_cycles = 0;
        }
        uint32_t sleep_ms = std::min(wait_ms, fast_cap);
        vTaskDelay(pdMS_TO_TICKS(sleep_ms));
        return sleep_ms;
    }

    const uint32_t idle_cap = 50;
    uint32_t sleep_ms = (wait_ms > 0 && wait_ms < idle_cap) ? wait_ms : idle_cap;
    vTaskDelay(pdMS_TO_TICKS(sleep_ms));
    return sleep_ms;
}

void DisplayDriver::processButtons(Button &btn1, Button &btn2, int64_t tnow,
                                   bool &btn1Press, bool &btn2Press, bool &btnBothLongPress)
{
    btn1.update();
    btn2.update();

    uint32_t evt1 = btn1.getEvent();
    uint32_t evt2 = btn2.getEvent();
    bool bothPressed = (evt1 & BTN_EVENT_PRESSED) && (evt2 & BTN_EVENT_PRESSED);
    bool anyPressed = (evt1 & BTN_EVENT_PRESSED) || (evt2 & BTN_EVENT_PRESSED);

    if (anyPressed) {
        m_lastKeypressTime = tnow;
    }

    // Ignore all button events within 200ms of both released
    if (esp_timer_get_time() < m_buttonIgnoreUntil_us) {
        btn1.clearEvent();
        btn2.clearEvent();
        return;
    }

    // hcukOS beta5: any button closes the alert overlay (and does nothing else)
    if ((evt1 & BTN_EVENT_SHORTPRESS || evt2 & BTN_EVENT_SHORTPRESS) && m_hc && m_hc->alertShown()) {
        {
            PThreadGuard lock(m_lvglMutex);
            m_hc->hideAlert();
        }
        m_hcAlertUntilUs = 0;
        m_hcAlertType = 0;
        hc::lcdAlertSetShown(hc::ALERT_NONE, 0); // rc.2: dismissed with the button
        btn1.clearEvent();
        btn2.clearEvent();
        return;
    }

    // Hide found-block overlay if active (own flag: other overlays such as errors
    // come and go independently and must not make it undismissable)
    if ((evt1 & BTN_EVENT_SHORTPRESS || evt2 & BTN_EVENT_SHORTPRESS) && m_foundBlockOverlay) {
        hideFoundBlockOverlay();
        btn1.clearEvent();
        btn2.clearEvent();
        return;
    }

    // --- Shutdown countdown handling ---
    if (bothPressed) {
        if (!m_shutdownCountdownActive) {
            startShutdownCountdown();
        } else {
            updateShutdownCountdown();
        }
        return;
    }

    if (m_shutdownCountdownActive && !bothPressed) {
        hideShutdownCountdown();
        m_buttonIgnoreUntil_us = esp_timer_get_time() + 200 * 1000; // 200ms ignore
        btn1.clearEvent();
        btn2.clearEvent();
        return;
    }

    // Normal button events
    if ((evt1 & BTN_EVENT_LONGPRESS) && (evt2 & BTN_EVENT_LONGPRESS)) {
        btnBothLongPress = true;
        btn1.clearEvent();
        btn2.clearEvent();
    } else {
        if (evt1 & BTN_EVENT_SHORTPRESS) {
            m_lastKeypressTime = tnow;
            btn1Press = true;
            btn1.clearEvent();
        }
        if (evt2 & BTN_EVENT_SHORTPRESS) {
            m_lastKeypressTime = tnow;
            btn2Press = true;
            btn2.clearEvent();
        }
    }
}

void DisplayDriver::handleUiQueueMessages(ui_msg_t &msg, int64_t tnow)
{
    if (xQueueReceive(g_ui_queue, &msg, 0) != pdTRUE) return;

    switch (msg.type) {
        case UI_CMD_SHOW_QR: {
            if (!otp.isEnrollmentActive()) {
                ESP_LOGE(TAG, "no otp enrollment active");
                break;
            }
            int size = 0;
            uint8_t* qrBuf = otp.getQrCode(&size);
            m_ui->createQRScreen(qrBuf, size);
            if (m_ui->ui_qrScreen)
                enterState(UiState::ShowQR, tnow);
            m_isActiveOverlay = true;
            break;
        }
        case UI_CMD_HIDE_QR:
            m_isActiveOverlay = false;
            enterState(UiState::Mining, tnow);
            break;
        case UI_CMD_IDENTIFY:
            m_identifyDuration_ms = msg.param;
            m_isActiveOverlay = true;
            enterState(UiState::Identify, tnow);
            break;
    }

    if (msg.payload) {
        free(msg.payload);
        msg.payload = nullptr;
    }
}

void DisplayDriver::handleAutoOffAndOverlays()
{
    bool alert = m_hc && m_hc->alertShown();
    // hcukOS beta5: quiet hours switch the LCD off (a button press shows it for 30 s)
    bool quiet = hc::quietNow();
    // v2.1 fix: check wakeOnBlock / wakeOnBest BEFORE clearing alert (previously line 862 cleared alert=false before checking wakeOnBest)
    if (alert && quiet) {
        bool keepLit = (m_hcAlertType == hc::ALERT_POSSIBLE_BLOCK && hc::quietWakeOnBlock()) ||
                       (m_hcAlertType == hc::ALERT_BEST_ALL && hc::quietWakeOnBest()) ||
                       (m_hcAlertType == hc::ALERT_TEST && hc::quietWakeOnBlock());
        alert = keepLit;
    }
    if (FACTORY_OTA_UPDATER.isActive()) {
        // v2.1.0-rc4: keep LCD cleanly awake during OTA (never sleep into Quiet Hours mid-flash)
        m_lastKeypressTime = esp_timer_get_time();
        displayTurnOn();
    } else if (m_isActiveOverlay || m_foundBlockOverlay || alert) {
        displayTurnOn();
    } else if (quiet) {
        if (esp_timer_get_time() - m_lastKeypressTime > 30000000LL) displayTurnOff();
    } else if (m_hcQuietPrev) {
        displayTurnOn(); // quiet hours ended
    } else if (m_isAutoScreenOffEnabled) {
        checkAutoTurnOffScreen();
    }
    m_hcQuietPrev = quiet;
}

void DisplayDriver::hcAlertService(int64_t now)
{
    if (!m_hc) return;
    // rc.2 (item 9): "Dismiss" from the web UI
    bool dismiss = hc::lcdAlertDismissTake();
    if (m_hc->alertShown() && (dismiss || (m_hcAlertUntilUs && now >= m_hcAlertUntilUs))) {
        PThreadGuard lock(m_lvglMutex);
        m_hc->hideAlert();
        m_hcAlertUntilUs = 0;
        if (dismiss && hc::quietNow()) m_lastKeypressTime = now - 31000000LL; // v2.1: return cleanly to Quiet Hours sleep
    }
    if (!m_hc->alertShown() && (m_hcAlertType || hc::lcdAlertShown())) {
        m_hcAlertType = 0;
        hc::lcdAlertSetShown(hc::ALERT_NONE, 0);
    }
    static hc::AlertLcd a; // LVGL task only
    if (!hc::alertLcdLatest(m_hcAlertSeq, a)) return;
    m_hcAlertSeq = a.seq;
    if (!hc::alertLcdWake(a.type)) return; // quiet hours: new-best alerts stay on the web only
    // rc.2: a latched POSSIBLE BLOCK! is never covered by a best-share alert (block > all-time best > 24 h / test)
    if (m_hc->alertShown() && !hc::alertMayReplace(m_hcAlertType, a.type)) return;
    char hdr[48];
    snprintf(hdr, sizeof(hdr), "%s%s%s", m_hcApplied.sched, m_hcApplied.sched[0] ? "  " : "", a.clock);
    bool ok;
    {
        PThreadGuard lock(m_lvglMutex);
        ok = m_hc->showAlert(a, hdr);
    }
    if (!ok) {
        ESP_LOGW(TAG, "alert overlay could not be created");
        return;
    }
    // rc.2 (item 9): POSSIBLE BLOCK! and NEW ALL-TIME BEST stay until dismissed (button or web), others 2 minutes
    m_hcAlertUntilUs = hc::alertLatches(a.type) ? 0 : now + 120LL * 1000000LL;
    m_hcAlertType = a.type;
    hc::lcdAlertSetShown(a.type, a.seq);
    m_lastKeypressTime = now; // keeps the LCD on (auto screen off / quiet hours) while it is shown
    displayTurnOn();
}

void DisplayDriver::lvglTimerTask(void *param)
{
    displayTurnOn();
    m_lastKeypressTime = now_us();
    enterState(UiState::Splash1, now_us());

    int32_t elapsed_Ani_cycles = 0;
    Button btn1(PIN_BUTTON_1, 5000);
    Button btn2(PIN_BUTTON_2, 5000);
    ui_msg_t msg;

    while (true) {
        const int64_t tnow = now_us();
        uint32_t wait_ms = handleLvglTick(elapsed_Ani_cycles);
        hcLvglService(tnow); // hcukOS beta4: lazy build / data / slideshow (cheap when idle)
        hcAlertService(tnow); // hcukOS beta5: POSSIBLE BLOCK! / NEW BEST overlay

        if (POWER_MANAGEMENT_MODULE.isShutdown()) {
            // switch into poweroff state
            enterState(UiState::PowerOff, tnow);
            vTaskDelay(pdMS_TO_TICKS(wait_ms));
            continue;
        }

        // --- Handle buttons ---
        bool btn1Press = false, btn2Press = false, btnBothLongPress = false;
        processButtons(btn1, btn2, tnow, btn1Press, btn2Press, btnBothLongPress);

        // animation is running, ignore buttons
        if (m_screenAnimationRunning) {
            btn1Press = false;
            btn2Press = false;
            btnBothLongPress = false;
        }

        // --- Handle queued UI messages ---
        handleUiQueueMessages(msg, tnow);

        // --- Handle auto turn-off and overlays ---
        handleAutoOffAndOverlays();

        // --- Update FSM state ---
        updateState(tnow, btn1Press, btn2Press, btnBothLongPress);
    }
}


// Función para activar las actualizaciones
void DisplayDriver::enableLvglAnimations(bool enable)
{
    m_animationsEnabled = enable;
}

bool DisplayDriver::mainCreatSysteTasks(void)
{
    // hcukOS beta3: result checked (no LVGL task = no display, everything else keeps running)
    // hcukOS beta4: 10 KB internal stack (branded screens: gradients, recoloured labels, images);
    // falls back to the stock 6000 bytes (and no branded screens) when internal RAM is short
    if (xTaskCreatePinnedToCore(lvglTimerTaskWrapper, "lvgl Timer", 10240, (void*) this, 4, NULL, 1) == pdPASS) {
        return true;
    }
    ESP_LOGW(TAG, "LVGL task with 10 KB stack not possible, using 6000 bytes (stock screens only)");
    m_hcTried = true;
    hc::lcdSetState(hc::LCD_FALLBACK, "no internal RAM for the display task");
    if (xTaskCreatePinnedToCore(lvglTimerTaskWrapper, "lvgl Timer", 6000, (void*) this, 4, NULL, 1) != pdPASS) {
        ESP_LOGE(TAG, "could not create the LVGL task: display disabled");
        return false;
    }
    return true;
}

lv_obj_t *DisplayDriver::initTDisplayS3(void)
{
    static lv_disp_draw_buf_t disp_buf; // contains internal graphic buffer(s) called draw buffer(s)
    static lv_disp_drv_t disp_drv;      // contains callback functions
    // GPIO configuration
    ESP_LOGI(TAG, "Turn off LCD backlight");
    gpio_config_t bk_gpio_config = {.pin_bit_mask = 1ULL << TDISPLAYS3_PIN_NUM_BK_LIGHT, .mode = GPIO_MODE_OUTPUT};
    ESP_ERROR_CHECK(gpio_config(&bk_gpio_config));

    gpio_pad_select_gpio(TDISPLAYS3_PIN_NUM_BK_LIGHT);
    gpio_pad_select_gpio(TDISPLAYS3_PIN_RD);
    gpio_pad_select_gpio(TDISPLAYS3_PIN_PWR);
    // esp_rom_gpio_pad_select_gpio(TDISPLAYS3_PIN_NUM_BK_LIGHT);
    // esp_rom_gpio_pad_select_gpio(TDISPLAYS3_PIN_RD);
    // esp_rom_gpio_pad_select_gpio(TDISPLAYS3_PIN_PWR);

    gpio_set_direction(TDISPLAYS3_PIN_NUM_BK_LIGHT, GPIO_MODE_OUTPUT);
    gpio_set_direction(TDISPLAYS3_PIN_RD, GPIO_MODE_OUTPUT);
    gpio_set_direction(TDISPLAYS3_PIN_PWR, GPIO_MODE_OUTPUT);

    gpio_set_level(TDISPLAYS3_PIN_RD, true);
    gpio_set_level(TDISPLAYS3_PIN_NUM_BK_LIGHT, TDISPLAYS3_LCD_BK_LIGHT_OFF_LEVEL);

    ESP_LOGI(TAG, "Initialize Intel 8080 bus");
    esp_lcd_i80_bus_handle_t i80_bus = NULL;
    esp_lcd_i80_bus_config_t bus_config = {.dc_gpio_num = TDISPLAYS3_PIN_NUM_DC,
                                           .wr_gpio_num = TDISPLAYS3_PIN_NUM_PCLK,
                                           .clk_src = LCD_CLK_SRC_DEFAULT,
                                           .data_gpio_nums =
                                               {
                                                   TDISPLAYS3_PIN_NUM_DATA0,
                                                   TDISPLAYS3_PIN_NUM_DATA1,
                                                   TDISPLAYS3_PIN_NUM_DATA2,
                                                   TDISPLAYS3_PIN_NUM_DATA3,
                                                   TDISPLAYS3_PIN_NUM_DATA4,
                                                   TDISPLAYS3_PIN_NUM_DATA5,
                                                   TDISPLAYS3_PIN_NUM_DATA6,
                                                   TDISPLAYS3_PIN_NUM_DATA7,
                                               },
                                           .bus_width = 8,
                                           .max_transfer_bytes = LVGL_LCD_BUF_SIZE * sizeof(uint16_t),
                                           .psram_trans_align = LCD_PSRAM_TRANS_ALIGN,
                                           .sram_trans_align = LCD_SRAM_TRANS_ALIGN};
    ESP_ERROR_CHECK(esp_lcd_new_i80_bus(&bus_config, &i80_bus));
    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_io_i80_config_t io_config = {
        .cs_gpio_num = TDISPLAYS3_PIN_NUM_CS,
        .pclk_hz = TDISPLAYS3_LCD_PIXEL_CLOCK_HZ,
        .trans_queue_depth = 20,
        .on_color_trans_done = notifyLvglFlushReady,
        .user_ctx = &disp_drv,
        .lcd_cmd_bits = TDISPLAYS3_LCD_CMD_BITS,
        .lcd_param_bits = TDISPLAYS3_LCD_PARAM_BITS,
        .dc_levels =
            {
                .dc_idle_level = 0,
                .dc_cmd_level = 0,
                .dc_dummy_level = 0,
                .dc_data_level = 1,
            }
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i80(i80_bus, &io_config, &io_handle));

    ESP_LOGI(TAG, "Install LCD driver of st7789");
    esp_lcd_panel_handle_t panel_handle = NULL;

    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = TDISPLAYS3_PIN_NUM_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };

    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io_handle, &panel_config, &panel_handle));

    esp_lcd_panel_reset(panel_handle);
    esp_lcd_panel_init(panel_handle);
    esp_lcd_panel_invert_color(panel_handle, true);

    esp_lcd_panel_swap_xy(panel_handle, true);

    Board *board = SYSTEM_MODULE.getBoard();
    if (!board->isFlipScreenEnabled()) {
        esp_lcd_panel_mirror(panel_handle, true, false);
    } else {
        esp_lcd_panel_mirror(panel_handle, false, true);
    }

    // the gap is LCD panel specific, even panels with the same driver IC, can have different gap value
    esp_lcd_panel_set_gap(panel_handle, 0, 35);

    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_handle, true));

    ESP_LOGI(TAG, "Turn on LCD backlight");
    gpio_set_level(TDISPLAYS3_PIN_PWR, true);
    gpio_set_level(TDISPLAYS3_PIN_NUM_BK_LIGHT, TDISPLAYS3_LCD_BK_LIGHT_ON_LEVEL);

    ESP_LOGI(TAG, "Initialize LVGL library");
    lv_init();
    // alloc draw buffers used by LVGL
    // it's recommended to choose the size of the draw buffer(s) to be at least 1/10 screen sized
    lv_color_t *buf1 = (lv_color_t*) MALLOC_DMA(LVGL_LCD_BUF_SIZE * sizeof(lv_color_t));
    assert(buf1);
    // initialize LVGL draw buffers
    lv_disp_draw_buf_init(&disp_buf, buf1, NULL, LVGL_LCD_BUF_SIZE);

    ESP_LOGI(TAG, "Register display driver to LVGL");
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = TDISPLAYS3_LCD_H_RES;
    disp_drv.ver_res = TDISPLAYS3_LCD_V_RES;
    disp_drv.flush_cb = lvglFlushCallback;
    disp_drv.draw_buf = &disp_buf;
    disp_drv.user_data = panel_handle;
    lv_disp_t *disp = lv_disp_drv_register(&disp_drv);

    // Configuration is completed.

    ESP_LOGI(TAG, "Install LVGL tick timer");
    // Tick interface for LVGL (using esp_timer to generate 2ms periodic event)
    /*const esp_timer_create_args_t lvgl_tick_timer_args = {
        .callback = &example_increaseLvglTick,
        .name = "lvgl_tick"
    };*/
    esp_timer_handle_t lvgl_tick_timer = NULL;
    // ESP_ERROR_CHECK(esp_timer_create(&lvgl_tick_timer_args, &lvgl_tick_timer));
    // ESP_ERROR_CHECK(esp_timer_start_periodic(lvgl_tick_timer, TDISPLAYS3_LVGL_TICK_PERIOD_MS * 1000));

    ESP_LOGI(TAG, "Display LVGL animation");
    lv_obj_t *scr = lv_disp_get_scr_act(disp);

    return scr;
}

void DisplayDriver::updateHashrate(System *module, StratumManager* manager, float power, int pool)
{
    char strData[20];
    char strDataActive[20];

    float hr = SYSTEM_MODULE.getCurrentHashrate() / 1000.0f;
    float efficiency = (hr > 0) ? power / hr : 10000.0f;
    float hashrate = SYSTEM_MODULE.getCurrentHashrate();
    formatHashrate(strData, sizeof(strData), hashrate);

    lv_label_set_text(m_ui->ui_lbHashrate, strData);    // Update hashrate

    // let it toggle on the pool view page
    if (manager && manager->isDualPool()) {
        auto *m = static_cast<StratumManagerDualPool*>(manager);
        float activeHashrate = m->getActivePoolHashrate(pool);
        formatHashrate(strDataActive, sizeof(strDataActive), activeHashrate);
        lv_label_set_text(m_ui->ui_lbHashrateSet, strDataActive); // Update hashrate
    }

    if (manager && manager->isFallback()) {
        lv_label_set_text(m_ui->ui_lbHashrateSet, strData); // Update hashrate
    }

    lv_label_set_text(m_ui->ui_lblHashPrice, strData);  // Update hashrate

    snprintf(strData, sizeof(strData), "%.1f", efficiency);
    lv_label_set_text(m_ui->ui_lbEficiency, (efficiency < 10000.0f) ? strData : "n/a"); // Update eficiency label

    snprintf(strData, sizeof(strData), "%.3fW", power);
    lv_label_set_text(m_ui->ui_lbPower, strData); // Actualiza el label
}

void DisplayDriver::updateShares(StratumManager *manager, int pool)
{
    if (!manager) return;

    char strData[20];

    if (manager->isDualPool()) {
        auto *manager = static_cast<StratumManagerDualPool*>(STRATUM_MANAGER);
        snprintf(strData, sizeof(strData), "%lld/%lld", manager->getSharesAccepted(pool), manager->getSharesRejected(pool));
        lv_label_set_text(m_ui->ui_lbShares, strData); // Update shares
    }

    if (manager->isFallback()) {
        auto *manager = static_cast<StratumManagerFallback*>(STRATUM_MANAGER);
        snprintf(strData, sizeof(strData), "%lld/%lld", manager->getSharesAccepted(), manager->getSharesRejected());
        lv_label_set_text(m_ui->ui_lbShares, strData); // Update shares
    }

    lv_label_set_text(m_ui->ui_lbBestDifficulty, manager->getBestDiffString());    // Update Bestdifficulty
    lv_label_set_text(m_ui->ui_lbBestDifficultySet, manager->getBestDiffString()); // Update Bestdifficulty
}
void DisplayDriver::updateTime(System *module)
{
    char strData[20];

    // Calculate the uptime in seconds
    // int64_t currentTimeTest = esp_timer_get_time() + (8 * 3600 * 1000000LL) + (1800 * 1000000LL);//(8 * 60 * 60 * 10000);
    double uptime_in_seconds = (esp_timer_get_time() - module->getStartTime()) / 1000000;
    int uptime_in_days = uptime_in_seconds / (3600 * 24);
    int remaining_seconds = (int) uptime_in_seconds % (3600 * 24);
    int uptime_in_hours = remaining_seconds / 3600;
    remaining_seconds %= 3600;
    int uptime_in_minutes = remaining_seconds / 60;
    int current_seconds = remaining_seconds % 60;

    snprintf(strData, sizeof(strData), "%dd %ih %im %is", uptime_in_days, uptime_in_hours, uptime_in_minutes, current_seconds);
    lv_label_set_text(m_ui->ui_lbTime, strData); // Update label
}

void DisplayDriver::updateCurrentSettings(int pool)
{
    // hcukOS: everything that takes the stratum manager lock is read BEFORE the LVGL lock
    // (never hold the LVGL mutex while waiting for another module's lock)
    char hcRoleStr[20] = "";
    char hcSched[24] = "";
    int poolNr = pool + 1;
    if (STRATUM_MANAGER && STRATUM_MANAGER->isHcManager()) {
        auto *hcm = static_cast<StratumManagerHC *>(STRATUM_MANAGER);
        int slot = hcm->getActiveSlot(pool);
        if (slot >= 0) poolNr = slot + 1;
        int eff = 0;
        bool onBackup = false;
        int st = slot >= 0 ? hcm->slotStatus(slot, &eff, &onBackup) : hc::ST_IDLE;
        if (st == hc::ST_REDISTRIBUTED) {
            snprintf(hcRoleStr, sizeof(hcRoleStr), "REDIST");
        } else if (st == hc::ST_OFFLINE) {
            snprintf(hcRoleStr, sizeof(hcRoleStr), "OFFLINE");
        } else if (slot >= 0) {
            snprintf(hcRoleStr, sizeof(hcRoleStr), onBackup ? "%d%% BKP" : "%d%%", (eff + 5) / 10);
        }
        snprintf(hcSched, sizeof(hcSched), "%s", hc::activeScheduleName());
    } else if (hc::safeMode()) {
        snprintf(hcSched, sizeof(hcSched), "SAFE MODE");
    }

    // pool host/port (manager locks) also before the LVGL lock
    char host[64] = "";
    int port = 0;
    bool havePool = false, dual = false;
    if (STRATUM_MANAGER && STRATUM_MANAGER->isDualPool()) {
        auto *manager = static_cast<StratumManagerDualPool*>(STRATUM_MANAGER);
        manager->getPoolHost(pool, host, 20); // stock label width
        port = manager->getPoolPort(pool);
        havePool = dual = true;
    } else if (STRATUM_MANAGER && STRATUM_MANAGER->isFallback()) {
        auto *manager = static_cast<StratumManagerFallback*>(STRATUM_MANAGER);
        manager->getCurrentPoolHost(host, sizeof(host));
        port = manager->getCurrentPoolPort();
        havePool = true;
    }

    LVGL_TRY_LOCK_OR_RETURN();
    char strData[20];
    if (m_ui->ui_SettingsScreen == NULL || !STRATUM_MANAGER)
        return;

    Board *board = SYSTEM_MODULE.getBoard();

    if (havePool) {
        lv_label_set_text(m_ui->ui_lbPoolSet, host); // Update label
        snprintf(strData, sizeof(strData), "%d", port);
        lv_label_set_text(m_ui->ui_lbPortSet, strData); // Update label
        if (dual) {
            snprintf(strData, sizeof(strData), "%d", poolNr);
            lv_label_set_text(m_ui->ui_lbPoolNr, strData);
        }
    }

    snprintf(strData, sizeof(strData), "%d", board->getAsicFrequency());
    lv_label_set_text(m_ui->ui_lbFreqSet, strData); // Update label

    // hcukOS: pool role + active schedule
    if (m_ui->ui_lbHcRole) {
        lv_label_set_text(m_ui->ui_lbHcRole, hcRoleStr);
    }
    if (m_ui->ui_lbHcSched) {
        lv_label_set_text(m_ui->ui_lbHcSched, hcSched);
    }

    snprintf(strData, sizeof(strData), "%d", board->getAsicVoltageMillis());
    lv_label_set_text(m_ui->ui_lbVcoreSet, strData); // Update label

    switch (m_tempControlMode) {
        case 1:
            lv_label_set_text(m_ui->ui_lbFanSet, "AUTO"); // Update label
            break;
        case 2:
            lv_label_set_text(m_ui->ui_lbFanSet, "PID"); // Update label
            break;
        default:
            snprintf(strData, sizeof(strData), "%d", m_fanSpeed);
            lv_label_set_text(m_ui->ui_lbFanSet, strData); // Update label
            break;
    }
}


void DisplayDriver::updateBTCprice(void)
{
    char price_str[32];

    if ((m_state != UiState::BTCScreen) && (m_btcPrice != 0))
        return;

    m_btcPrice = APIs_FETCHER.getPrice();
    snprintf(price_str, sizeof(price_str), "%u$", m_btcPrice);
    lv_label_set_text(m_ui->ui_lblBTCPrice, price_str); // Update label
}

void DisplayDriver::updateGlobalMiningStats(void)
{
    char strData[32];

    if ((m_state != UiState::GlobalStats) && (m_blockHeight != 0))
        return;


    m_blockHeight = APIs_FETCHER.getBlockHeight();
    snprintf(strData, sizeof(strData), "%lu", m_blockHeight);
    lv_label_set_text(m_ui->ui_lblBlock, strData); // Update label

    snprintf(strData, sizeof(strData), "%lu", APIs_FETCHER.getBlocksToHalving());
    lv_label_set_text(m_ui->ui_lblBlocksToHalving, strData); // Update label

    snprintf(strData, sizeof(strData), "%lu%%", APIs_FETCHER.getHalvingPercent());
    lv_label_set_text(m_ui->ui_lblHalvingPercent, strData); // Update label

    snprintf(strData, sizeof(strData), "%llu", APIs_FETCHER.getNetHash());
    lv_label_set_text(m_ui->ui_lblGlobalHash, strData); // Update label

    snprintf(strData, sizeof(strData), "%lluT", APIs_FETCHER.getNetDifficulty());
    lv_label_set_text(m_ui->ui_lblDifficulty, strData); // Update label

    snprintf(strData, sizeof(strData), "%lu", APIs_FETCHER.getLowestFee());
    lv_label_set_text(m_ui->ui_lbllowFee, strData); // Update label

    snprintf(strData, sizeof(strData), "%lu", APIs_FETCHER.getMidFee());
    lv_label_set_text(m_ui->ui_lblmedFee, strData); // Update label

    snprintf(strData, sizeof(strData), "%lu", APIs_FETCHER.getFastestFee());
    lv_label_set_text(m_ui->ui_lblhighFee, strData); // Update label
}

void DisplayDriver::updateGlobalState(int pool)
{
    LVGL_TRY_LOCK_OR_RETURN();
    char strData[20];

    if (m_ui->ui_MiningScreen == NULL)
        return;
    if (m_ui->ui_SettingsScreen == NULL)
        return;

    // snprintf(strData, sizeof(strData), "%.0f", power_management->chip_temp);
    snprintf(strData, sizeof(strData), "%.0f", POWER_MANAGEMENT_MODULE.getChipTempMax());
    lv_label_set_text(m_ui->ui_lbTemp, strData);       // Update label
    lv_label_set_text(m_ui->ui_lblTempPrice, strData); // Update label

    snprintf(strData, sizeof(strData), "%d", POWER_MANAGEMENT_MODULE.getFanRPM(0));
    lv_label_set_text(m_ui->ui_lbRPM, strData); // Update label

    snprintf(strData, sizeof(strData), "%.3fW", POWER_MANAGEMENT_MODULE.getPower());
    lv_label_set_text(m_ui->ui_lbPower, strData); // Update label

    snprintf(strData, sizeof(strData), "%imA", (int) POWER_MANAGEMENT_MODULE.getCurrent());
    lv_label_set_text(m_ui->ui_lbIntensidad, strData); // Update label

    snprintf(strData, sizeof(strData), "%imV", (int) POWER_MANAGEMENT_MODULE.getVoltage());
    lv_label_set_text(m_ui->ui_lbVinput, strData); // Update label

    updateTime(&SYSTEM_MODULE);
    updateShares(STRATUM_MANAGER, pool);
    updateHashrate(&SYSTEM_MODULE, STRATUM_MANAGER, POWER_MANAGEMENT_MODULE.getPower(), pool);
    updateBTCprice();
    updateGlobalMiningStats();

    Board *board = SYSTEM_MODULE.getBoard();
    uint16_t vcore = (int) (board->getVout() * 1000.0f);
    snprintf(strData, sizeof(strData), "%umV", vcore);
    lv_label_set_text(m_ui->ui_lbVcore, strData); // Update label
}

void DisplayDriver::updateIpAddress(const char *ip_address_str)
{
    strlcpy(m_hcIp, ip_address_str ? ip_address_str : "", sizeof(m_hcIp)); // alpha.4: boot status line
    LVGL_TRY_LOCK_OR_RETURN();
    if (m_ui->ui_MiningScreen == NULL)
        return;
    if (m_ui->ui_SettingsScreen == NULL)
        return;

    lv_label_set_text(m_ui->ui_lbIP, ip_address_str);    // Update label
    lv_label_set_text(m_ui->ui_lbIPSet, ip_address_str); // Update label
}

void DisplayDriver::setNetworkIcon(bool eth_connected)
{
    LVGL_TRY_LOCK_OR_RETURN();
    if (m_ui->ui_imgNet == nullptr)
        return;

    if (eth_connected)
    {
        lv_img_set_src(m_ui->ui_imgNet, &ui_img_eth_png);
    }
    else
    {
        lv_img_set_src(m_ui->ui_imgNet, &ui_img_wifi_png);
    }
}

void DisplayDriver::setCanIcon()
{
    LVGL_TRY_LOCK_OR_RETURN();
    if (m_ui->ui_imgNet == nullptr)
        return;

    lv_img_set_src(m_ui->ui_imgNet, &ui_img_can_png);
}

void DisplayDriver::logMessage(const char *message)
{
    LVGL_TRY_LOCK_OR_RETURN();
    if (m_ui->ui_LogScreen == NULL)
        m_ui->logScreenInit();
    lv_label_set_text(m_ui->ui_LogLabel, message);
    enableLvglAnimations(true);
    _ui_screen_change(m_ui->ui_LogScreen, LV_SCR_LOAD_ANIM_NONE, 500, 0);
}

void DisplayDriver::miningScreen(void)
{
    // v2.0.0-alpha.4: during the boot hold the splash stays up; the LVGL task moves on to the
    // hcukOS screens (or to this stock screen when they cannot be built / time out)
    if (m_hcHold) {
        if (!m_hcMiningReq) m_hcMiningReqUs = now_us();
        m_hcMiningReq = true;
        return;
    }
    LVGL_TRY_LOCK_OR_RETURN();
    m_hcMiningReq = true;
    if (m_hc && (int) m_state >= (int) UiState::HcHome) return; // already on the hcukOS screens
    enterState(UiState::Mining, now_us());
}


void DisplayDriver::portalScreen(const char *message)
{
    LVGL_TRY_LOCK_OR_RETURN();
    strlcpy(m_portalWifiName, message, sizeof(m_portalWifiName));
    lv_label_set_text(m_ui->ui_lbSSID, m_portalWifiName);
    // v2.0.0-alpha.4: WiFi usually connects a few seconds after the splash; the setup portal is
    // shown from 25 s after power-up during the boot hold (stock: from ~8 s)
    if (m_hcHold && now_us() < 25LL * 1000000LL) return;
    enterState(UiState::Portal, now_us());
}

void DisplayDriver::updateWifiStatus(const char *message)
{
    LVGL_TRY_LOCK_OR_RETURN();
    if (m_ui->ui_lbConnect != NULL)
        lv_label_set_text(m_ui->ui_lbConnect, message); // Actualiza el label
    refreshScreen();
}

void DisplayDriver::buttonsInit(void)
{
    gpio_pad_select_gpio(PIN_BUTTON_1);
    gpio_set_direction(PIN_BUTTON_1, GPIO_MODE_INPUT);
    gpio_set_pull_mode(PIN_BUTTON_1, GPIO_PULLUP_ONLY);

    gpio_pad_select_gpio(PIN_BUTTON_2);
    gpio_set_direction(PIN_BUTTON_2, GPIO_MODE_INPUT);
    gpio_set_pull_mode(PIN_BUTTON_2, GPIO_PULLUP_ONLY);
}

/**
 * @brief Program starts from here
 *
 */
void DisplayDriver::init(Board* board)
{
    ESP_LOGI("INFO", "Setting Up TDisplayS3 Screen");

    // Inicializa el GPIO para el botón
    buttonsInit();

    // init the ipc
    ui_ipc_init();

    lv_obj_t *scr = initTDisplayS3();
    (void) scr;

    m_ui = new UI();
    m_ui->init(board, this);
    // manual_lvgl_update();

    // startUpdateScreenTask(); //Start screen update task
    // hcukOS beta3: other tasks only touch the display once it is fully initialised
    if (mainCreatSysteTasks()) {
        m_ready.store(true);
    }
}

// =============================================================================================
// hcukOS beta4: branded screens

bool DisplayDriver::hcBuild()
{
    // LVGL mutex held by the caller (LVGL task)
    HcScreens *h = new (std::nothrow) HcScreens();
    if (!h) return false;
    if (!h->init()) {
        // partial build: delete what was created, keep the stock screens
        lv_obj_t *scr[9] = {h->home, h->pools, h->temps, h->best, h->splash, h->stats, h->price, h->logoHr, h->qr};
        for (int i = 0; i < 9; i++)
            if (scr[i]) lv_obj_del(scr[i]);
        delete h;
        return false;
    }
    m_hc = h;
    // v2.0.0-alpha.4: the stock screens clear the "screen animation running" flag when they are
    // loaded (on_screen_loaded); the hcukOS screens never did, so button presses were dropped
    // while they were shown
    lv_obj_t *scr[9] = {h->home, h->pools, h->temps, h->best, h->splash, h->stats, h->price, h->logoHr, h->qr};
    for (int i = 0; i < 9; i++)
        if (scr[i]) lv_obj_add_event_cb(scr[i], hcScreenLoaded, LV_EVENT_SCREEN_LOADED, this);
    return true;
}

void DisplayDriver::hcScreenLoaded(lv_event_t *e)
{
    DisplayDriver *d = static_cast<DisplayDriver *>(lv_event_get_user_data(e));
    if (d) d->setScreenAnimationRunning(false);
}

// ---- v2.0.0-alpha.4: boot hold ------------------------------------------------------------------

bool DisplayDriver::hcHoldWanted()
{
    if (m_hcTried || m_hc || !m_ui || !m_ui->ui_Splash1) return false;
    Board *board = SYSTEM_MODULE.getBoard();
    if (!board || board->isCanSlave()) return false;
    if (hc::safeMode() || hc::displayFallback()) return false; // stock screens, as before
    if (!hc::lcdScreensEnabled()) return false;                // switched off: stock screens
    return hc::lcdBuildExpected();
}

void DisplayDriver::hcHoldBegin()
{
    // LVGL task, Splash1 shown
    PThreadGuard lock(m_lvglMutex);
    m_hcHoldLabel = lv_label_create(m_ui->ui_Splash1);
    if (m_hcHoldLabel) {
        lv_obj_set_style_text_font(m_hcHoldLabel, &ui_font_OpenSansBold13, LV_PART_MAIN);
        lv_obj_set_style_text_color(m_hcHoldLabel, lv_color_hex(0xF2F2F2), LV_PART_MAIN);
        lv_obj_set_style_bg_color(m_hcHoldLabel, lv_color_hex(0x000000), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(m_hcHoldLabel, 170, LV_PART_MAIN);
        lv_obj_set_style_radius(m_hcHoldLabel, 8, LV_PART_MAIN);
        lv_obj_set_style_pad_hor(m_hcHoldLabel, 8, LV_PART_MAIN);
        lv_obj_set_style_pad_ver(m_hcHoldLabel, 2, LV_PART_MAIN);
        lv_label_set_long_mode(m_hcHoldLabel, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_max_width(m_hcHoldLabel, 300, LV_PART_MAIN);
        lv_label_set_text(m_hcHoldLabel, "Starting...");
        lv_obj_align(m_hcHoldLabel, LV_ALIGN_BOTTOM_MID, 0, -4);
    }
    m_hcHold = true;
    m_hcHoldStatusUs = 0;
    ESP_LOGI(TAG, "boot hold: splash stays until the hcukOS screens are ready");
}

void DisplayDriver::hcHoldEnd(int64_t now, bool toStock)
{
    // LVGL task. toStock: leave the splash for the stock screens (Mining once the system task
    // asked for it, else Splash2 "Connecting..." exactly as stock)
    if (!m_hcHold) return;
    m_hcHold = false;
    m_hcSplash1CleanUs = now + 2000000LL; // after the fade
    ESP_LOGI(TAG, "boot hold ended at %lld s (%s)", (long long) (now / 1000000LL), toStock ? "stock screens" : "hcukOS screens");
    if (toStock && (m_state == UiState::Splash1 || m_state == UiState::Wait)) {
        if (m_hcMiningReq) {
            enterState(UiState::Mining, now);
        } else if (m_state == UiState::Splash1) {
            enterState(UiState::Splash2, now);
        } else if (m_ui->ui_Splash2) {
            enableLvglAnimations(true);
            safe_screen_change(m_ui->ui_Splash2, LV_SCR_LOAD_ANIM_FADE_ON, 500, 0); // state stays Wait
        }
    }
}

void DisplayDriver::hcHoldService(int64_t now)
{
    // LVGL task
    if (m_hcSplash1CleanUs && now >= m_hcSplash1CleanUs) {
        m_hcSplash1CleanUs = 0;
        PThreadGuard lock(m_lvglMutex);
        if (m_ui->ui_Splash1 && lv_scr_act() != m_ui->ui_Splash1) {
            lv_obj_clean(m_ui->ui_Splash1);
            m_ui->ui_Splash1 = NULL;
            m_hcHoldLabel = nullptr;
        } else if (m_ui->ui_Splash1) {
            m_hcSplash1CleanUs = now + 2000000LL; // still shown (animation): later
        }
    }
    if (!m_hcHold) {
        // the system task asked for the mining screen while the hold was ending (it saw the hold
        // still on and only left the request): show the stock mining screen now
        if (m_hcHoldDecided && m_hcMiningReq && m_state == UiState::Wait) enterState(UiState::Mining, now);
        return;
    }
    // something else took the screen (portal, identify, OTP QR, power off): the hold is over
    if (m_state != UiState::Splash1 && m_state != UiState::Wait) {
        hcHoldEnd(now, false);
        return;
    }
    // the screens will not be built this boot (fallback, memory, switched off ...)
    if (m_hcTried && !m_hc) {
        hcHoldEnd(now, true);
        return;
    }
    // safety nets: 120 s after the system task asked for the mining screen, 240 s after power-up
    if ((m_hcMiningReq && now - m_hcMiningReqUs > 120LL * 1000000LL) || now > 240LL * 1000000LL) {
        ESP_LOGW(TAG, "boot hold: hcukOS screens not ready in time, showing the stock screen");
        hcHoldEnd(now, true);
        return;
    }
    if (now < m_hcHoldStatusUs) return;
    m_hcHoldStatusUs = now + 500000LL;
    char t[64];
    if (!m_hcMiningReq) {
        snprintf(t, sizeof(t), "Connecting to WiFi...");
    } else if (!hc::lcdMiningStarted()) {
        snprintf(t, sizeof(t), "%s%s  Starting miner...", m_hcIp[0] ? "WiFi " : "WiFi OK", m_hcIp);
    } else if (!hc::lcdIsHashing() && !hc::lcdBuildReady()) {
        snprintf(t, sizeof(t), "%s%s  Waiting for hashrate...", m_hcIp[0] ? "WiFi " : "WiFi OK", m_hcIp);
    } else if (!hc::lcdBuildReady()) {
        snprintf(t, sizeof(t), "%s%s  Connecting to pools...", m_hcIp[0] ? "WiFi " : "WiFi OK", m_hcIp);
    } else {
        snprintf(t, sizeof(t), "Loading hcukOS screens...");
    }
    if (strcmp(t, m_hcHoldText) == 0) return;
    strlcpy(m_hcHoldText, t, sizeof(m_hcHoldText));
    PThreadGuard lock(m_lvglMutex);
    if (m_hcHoldLabel) lv_label_set_text(m_hcHoldLabel, m_hcHoldText);
}

void DisplayDriver::hcLvglService(int64_t now)
{
    hcHoldService(now); // v2.0.0-alpha.4
    if (!m_hc) {
        if (m_hcTried || now < m_hcCheckUs) return;
        m_hcCheckUs = now + (m_hcHold ? 250000LL : 1000000LL);
        // only from the stock mining screens or the boot hold (splash): never during portal / QR /
        // identify / power off
        bool holding = m_hcHold && m_state == UiState::Wait;
        if (!holding && m_state != UiState::Mining && m_state != UiState::SettingsScreen &&
            m_state != UiState::BTCScreen && m_state != UiState::GlobalStats)
            return;
        if (hc::safeMode() || hc::displayFallback()) {
            m_hcTried = true;
            hc::lcdSetState(hc::LCD_SAFE, hc::safeMode() ? "safe mode" : "display fault on an earlier boot");
            return;
        }
        if (!hc::lcdScreensEnabled()) {
            m_hcTried = true;
            hc::lcdSetState(hc::LCD_DISABLED, "switched off on the Splash page");
            return;
        }
        if (!hc::lcdBuildReady()) return; // web server up and mining started >= 5 s ago (alpha.4)
        m_hcTried = true;
        if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < 512 * 1024 ||
            heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) < 8 * 1024) {
            hc::lcdSetState(hc::LCD_FALLBACK, "not enough free memory");
            return;
        }
        if (!hc::lcdBuildBegin()) return;
        int64_t t0 = esp_timer_get_time();
        bool ok;
        {
            PThreadGuard lock(m_lvglMutex);
            ok = hcBuild();
        }
        hc::lcdBuildDone(ok, ok ? "" : "LVGL object creation failed");
        ESP_LOGI(TAG, "hcukOS screens %s in %lld ms, LVGL task stack free %u bytes", ok ? "built" : "NOT built",
                 (long long) ((esp_timer_get_time() - t0) / 1000), (unsigned) uxTaskGetStackHighWaterMark(NULL));
        if (!ok) return;
        m_hcSettingsUs = 0;
        m_hcDataNew = true; // apply the latest data right away
        {
            m_hcFollowTheme = hc::lcdFollowTheme();
            hc::webThemeCopy(m_hcWebTheme, sizeof(m_hcWebTheme));
            if (m_hcFollowTheme) {
                PThreadGuard lock(m_lvglMutex);
                m_hc->applyTheme(m_hcWebTheme, true);
            }
        }
        // switch to the branded screens once (v2: the stats screen): straight from the boot splash,
        // or from the stock mining screen (alpha.3 only tried at this very moment; a running
        // animation / overlay then left the stock screen up until a button press)
        if (m_hcHold && m_state == UiState::Wait) {
            hcHoldEnd(now, false);
            enterState(UiState::HcStats, now);
        } else {
            m_hcSwitchPending = true;
        }
        return;
    }
    if (m_hcSwitchPending) {
        if (m_state != UiState::Mining || (now - m_lastKeypressTime) < 15000000LL) {
            // the user is browsing the stock screens: leave them alone
            if (m_state != UiState::Mining && (int) m_state >= (int) UiState::HcHome) m_hcSwitchPending = false;
        } else if (!m_isActiveOverlay && !m_foundBlockOverlay && !m_screenAnimationRunning) {
            m_hcSwitchPending = false;
            enterState(UiState::HcStats, now);
        }
    }

    // settings (RAM config) every 5 s
    if (now >= m_hcSettingsUs) {
        m_hcSettingsUs = now + 5000000LL;
        m_hcRunMode = hc::splashRunMode();
        m_hcRunSec = hc::splashRunSeconds();
        m_hcIdleSec = hc::splashIdleSeconds();
        m_hcLogoTile = hc::splashLogoTile();
        m_hcRotSec = hc::v2LcdRotate() ? hc::v2LcdRotateSec() : 0;
        bool follow = hc::lcdFollowTheme();
        char wt[24] = "hcukos";
        hc::webThemeCopy(wt, sizeof(wt));
        if (follow != m_hcFollowTheme || strcmp(wt, m_hcWebTheme) != 0) {
            m_hcFollowTheme = follow;
            strlcpy(m_hcWebTheme, wt, sizeof(m_hcWebTheme));
            if (m_hc) {
                PThreadGuard lock(m_lvglMutex);
                m_hc->applyTheme(m_hcWebTheme, m_hcFollowTheme);
            }
        }
    }
    // v2: pool QR link (Settings): rebuilt when saved
    uint32_t qg = hc::v2PoolQrGen();
    if (qg != m_hcQrGen) {
        m_hcQrGen = qg;
        static char url[204];
        hc::v2PoolQrCopy(url, sizeof(url));
        PThreadGuard lock(m_lvglMutex);
        m_hc->setQr(url);
    }
    // v2: pause schedules stop the system task, so the banner is driven from here
    bool paused = hc::v2Paused();
    if (paused != m_hcPausedShown) {
        PThreadGuard lock(m_lvglMutex);
        m_hc->setPaused(paused, hc::v2PauseInfo());
        m_hcPausedShown = paused;
        if (paused) m_lastKeypressTime = now; // the LCD stays on to show it
    }

    bool needLock = false;
    bool newData = false;
    if (m_hcDataNew) {
        PThreadGuard g(m_hcDataMutex);
        m_hcApplied = m_hcPending;
        m_hcDataNew = false;
        newData = true;
        needLock = true;
    }
    int nImg = hc::splashRuntimeCount();
    uint32_t gen = hc::splashRuntimeGen();
    bool genChanged = gen != m_hcSplGen;
    // beta6: "Apply to running screen" and a changed / removed custom home logo
    uint32_t applySeq = hc::splashApplySeq();
    bool applyNow = applySeq != m_hcApplySeq;
    uint32_t lgen = hc::logoRuntimeGen();
    bool logoGenChanged = lgen != m_hcLogoGen;
    bool logoDue = now >= m_hcLogoNextUs || logoGenChanged;
    bool splashDue = m_state == UiState::HcSplash && now >= m_hcSplNextUs;
    bool applyDo = applyNow && genChanged && nImg > 0; // the reload (service task) has finished
    if (!newData && !genChanged && !logoDue && !splashDue) return;

    PThreadGuard lock(m_lvglMutex);
    if (newData) m_hc->update(m_hcApplied);
    if (logoGenChanged) {
        m_hcLogoGen = lgen;
        m_hc->setDefaultLogo(hc::logoHomeImage()); // nullptr = HashChaserUK
    }
    if (applyDo) {
        m_hcApplySeq = applySeq;
        m_hcLogoIdx = hc::splashApplyIndex() % nImg;
        m_hcSplIdx = m_hcLogoIdx;
        m_hc->setSplash(hc::splashRuntimeImage(m_hcSplIdx)); // the Image screen shows it from now on
    }
    if (genChanged || logoDue) {
        m_hcSplGen = gen;
        m_hcLogoNextUs = now + (int64_t) m_hcRunSec * 1000000LL;
        // A custom LCD Home logo always wins over the splash "logo tile" slideshow.
        // Before beta6.1 the rotating thumbs hid a successfully uploaded home logo.
        if (m_hcLogoTile && nImg > 0 && !hc::logoHomeImage()) {
            m_hcLogoIdx = (m_hcLogoIdx + (genChanged ? 0 : 1)) % nImg;
            m_hc->setLogo(hc::splashRuntimeThumb(m_hcLogoIdx));
        } else {
            m_hc->setLogo(nullptr);
        }
    }
    if (!applyDo && (splashDue || (genChanged && m_state == UiState::HcSplash))) {
        m_hcSplNextUs = now + (int64_t) m_hcRunSec * 1000000LL;
        if (nImg > 0) {
            m_hcSplIdx = (m_hcSplIdx + 1) % nImg;
            m_hc->setSplash(hc::splashRuntimeImage(m_hcSplIdx));
            m_hcSplShown++;
        }
    }
    (void) needLock;
}

void DisplayDriver::updateHcScreens()
{
    if (SYSTEM_MODULE.getCurrentHashrate() > 0.1f) hc::lcdMarkHashing();
    // system task (small PSRAM stack): gathers data without the LVGL lock; the LVGL task applies
    // it. Nothing here touches LVGL objects.
    if (!m_hc || !STRATUM_MANAGER) return;

    static HcLcdData d; // ~700 bytes: off the system task stack
    d = HcLcdData();
    Board *board = SYSTEM_MODULE.getBoard();
    int64_t now = esp_timer_get_time();

    d.hashGh = SYSTEM_MODULE.getCurrentHashrate();
    d.asicT = POWER_MANAGEMENT_MODULE.getChipTempMax();
    d.vrT = POWER_MANAGEMENT_MODULE.getVRTemp();
    d.fanPct = POWER_MANAGEMENT_MODULE.getFanPerc(0);
    d.fanRpm = POWER_MANAGEMENT_MODULE.getFanRPM(0);
    d.powerW = POWER_MANAGEMENT_MODULE.getPower();
    d.freq = board->getAsicFrequency();
    d.mv = board->getAsicVoltageMillis();
    d.safeMode = hc::safeMode();
    snprintf(d.ip, sizeof(d.ip), "%s", SYSTEM_MODULE.getIPAddress());
    // v2.0.0-alpha.2: the real SESSION best (0 after every boot); alpha.1 showed the all-time string here
    if (STRATUM_MANAGER->getBestSessionDiff() > 0) suffixString(STRATUM_MANAGER->getBestSessionDiff(), d.bestSession, sizeof(d.bestSession), 3);
    else d.bestSession[0] = 0;
    snprintf(d.bestAll, sizeof(d.bestAll), "%s", STRATUM_MANAGER->getBestDiffString());

    double up = (now - SYSTEM_MODULE.getStartTime()) / 1000000.0;
    int days = (int) (up / 86400), hours = ((int) up % 86400) / 3600, mins = ((int) up % 3600) / 60;
    snprintf(d.uptime, sizeof(d.uptime), "%dd %dh %dm", days, hours, mins);

    time_t t = 0;
    time(&t);
    if (t >= 1700000000) {
        hc::LocalTime lt = hc::ukLocal((int64_t) t);
        snprintf(d.clock, sizeof(d.clock), "%02d:%02d", lt.minuteOfDay / 60, lt.minuteOfDay % 60);
    }

    if (m_hcNamesUs == 0 || now - m_hcNamesUs > 30LL * 1000000LL) {
        for (int i = 0; i < 6; i++) hc::slotName(i, m_hcNames[i], sizeof(m_hcNames[i]));
        m_hcNamesUs = now;
    }

    if (STRATUM_MANAGER->isHcManager()) {
        auto *hcm = static_cast<StratumManagerHC *>(STRATUM_MANAGER);
        d.hcActive = true;
        snprintf(d.sched, sizeof(d.sched), "%s", hc::activeScheduleName());
        StratumManagerHC::LcdPool lp[STRATUM_MAX_CONN];
        int n = hcm->lcdSnapshot(lp, STRATUM_MAX_CONN);
        if (n < 0) return; // manager busy: keep the previous values on screen
        for (int i = 0; i < n; i++) {
            HcLcdPool &o = d.pools[i];
            o.pool = lp[i].pool;
            o.status = lp[i].status;
            o.effPermille = lp[i].eff;
            o.onBackup = lp[i].onBackup;
            o.gh = d.hashGh * (float) lp[i].eff / 1000.0f;
            int slot = lp[i].pool - 1;
            snprintf(o.name, sizeof(o.name), "%s", (slot >= 0 && slot < 6) ? m_hcNames[slot] : "");
            m_hcCh[i] = lp[i].ch;
        }
        d.nPools = n;
        for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) {
            d.accepted += hcm->getSharesAccepted(ch);
            d.rejected += hcm->getSharesRejected(ch);
        }
    } else if (STRATUM_MANAGER->isDualPool()) {
        auto *m = static_cast<StratumManagerDualPool *>(STRATUM_MANAGER);
        for (int i = 0; i < 2; i++) {
            HcLcdPool &o = d.pools[i];
            o.pool = i + 1;
            o.gh = m->getActivePoolHashrate(i);
            o.effPermille = d.hashGh > 0 ? (int) (o.gh * 1000.0f / d.hashGh) : 500;
            o.status = o.gh > 0 ? hc::ST_ONLINE : hc::ST_CONNECTING;
            m->getPoolHost(i, o.name, sizeof(o.name));
            d.accepted += m->getSharesAccepted(i);
            d.rejected += m->getSharesRejected(i);
        }
        d.nPools = 2;
    } else if (STRATUM_MANAGER->isFallback()) {
        auto *m = static_cast<StratumManagerFallback *>(STRATUM_MANAGER);
        HcLcdPool &o = d.pools[0];
        o.pool = 1;
        o.gh = d.hashGh;
        o.effPermille = 1000;
        o.status = d.hashGh > 0 ? hc::ST_ONLINE : hc::ST_CONNECTING;
        m->getCurrentPoolHost(o.name, sizeof(o.name));
        d.accepted = m->getSharesAccepted();
        d.rejected = m->getSharesRejected();
        d.nPools = 1;
    }

    // v2.0.0-alpha.2: coin rows (price, height, share) for every distinct coin that is being mined: the live
    // connections and the share of the hashrate each one gets
    {
        int cch[STRATUM_MAX_CONN], ceff[STRATUM_MAX_CONN], cn = 0;
        if (STRATUM_MANAGER->isHcManager()) {
            for (int i = 0; i < d.nPools && cn < STRATUM_MAX_CONN; i++) {
                if (d.pools[i].status == hc::ST_OFFLINE || d.pools[i].status == hc::ST_REDISTRIBUTED) continue;
                cch[cn] = m_hcCh[i];
                ceff[cn++] = d.pools[i].effPermille;
            }
        } else if (STRATUM_MANAGER->isFallback()) {
            cch[0] = static_cast<StratumManagerFallback *>(STRATUM_MANAGER)->isUsingFallback() ? 1 : 0;
            ceff[0] = 1000;
            cn = 1;
        } else {
            for (int i = 0; i < d.nPools && i < 2; i++) {
                if (!(d.pools[i].gh > 0)) continue;
                cch[cn] = i;
                ceff[cn++] = d.pools[i].effPermille;
            }
            if (cn == 0) { cch[0] = 0; ceff[0] = 1000; cn = 1; }
        }
        hc::v2SetCoinChannels(cch, ceff, cn);
        d.nCoins = hc::v2CoinRows(d.coins, hc::V2_COINS_MAX);
    }

    hc::bestSnapshot(d.best);
    for (int i = 0; i < 5; i++) {
        int slot = d.best.slot[i];
        const char *nm = (slot >= 0 && slot < 6) ? m_hcNames[slot] : "";
        size_t l = strnlen(nm, sizeof(d.bestPoolName[i]) - 1);
        memcpy(d.bestPoolName[i], nm, l);
        d.bestPoolName[i][l] = 0;
    }

    PThreadGuard g(m_hcDataMutex);
    m_hcPending = d;
    m_hcDataNew = true;
}
/**************************  Useful Electronics  ****************END OF FILE***/
