#include <algorithm>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "board.h"
#include "nvs_config.h"
#include "esp_log.h"
#include "w5500.h"
#include "../displays/displayDriver.h"

const static char* TAG = "board";

Board::Board() {
    m_absMaxAsicFrequency = 0;
    m_absMinAsicVoltageMillis = 0;
    m_absMaxAsicVoltageMillis = 0;
    m_vrFrequency = m_defaultVrFrequency = 0;
    m_hasHashCounter = false;
    m_ecoAsicFrequency = 0;
    m_ecoAsicVoltageMillis = 0;
    m_numFans = 1;
}

// True if a W5500 answers on this board's ethernet pins (false if the board has none).
bool Board::isEthConnected()
{
    const EthPins *pins = getEthPins();
    if (!pins) {
        return false;
    }
    return W5500::probe(pins->sclk, pins->mosi, pins->miso, pins->cs);
}

void Board::loadSettings()
{
    m_fanPerc = Config::getFanSpeed();

    // default values are initialized in the constructor of each board

    // clamp frequency and voltage to absMax values
    if (m_absMaxAsicFrequency) {
        m_asicFrequency = std::min((int) Config::getAsicFrequency(m_asicFrequency), m_absMaxAsicFrequency);
    } else {
        m_asicFrequency = (int) Config::getAsicFrequency(m_asicFrequency);
    }

    if (m_absMaxAsicVoltageMillis) {
        m_asicVoltageMillis = std::min((int) Config::getAsicVoltage(m_asicVoltageMillis), m_absMaxAsicVoltageMillis);
    } else {
        m_asicVoltageMillis = (int) Config::getAsicVoltage(m_asicVoltageMillis);
    }

    // HashChaser: remember the configured values, then apply a schedule override (if any)
    m_baseAsicFrequency = m_asicFrequency;
    m_baseAsicVoltageMillis = m_asicVoltageMillis;
    applyHcOverride();

    m_asicJobIntervalMs = Config::getAsicJobInterval(m_asicJobIntervalMs);
    m_fanInvertPolarity = Config::isFanPolarity(m_fanInvertPolarity);
    m_flipScreen = Config::isFlipScreenEnabled(m_flipScreen);
    m_vrFrequency = Config::getVrFrequency(m_defaultVrFrequency);
    if (!m_vrFrequency) {
        m_vrFrequency = m_defaultVrFrequency;
    }

    for (int ch = 0; ch < 2; ch++) {
        m_fanMode[ch] = Config::getFanMode(ch, m_fanMode[ch]);
        m_pidSettings[ch].targetTemp = Config::getFanPidTargetTemp(ch, m_pidSettings[ch].targetTemp);
        m_pidSettings[ch].p = Config::getFanPidP(ch, m_pidSettings[ch].p);
        m_pidSettings[ch].i = Config::getFanPidI(ch, m_pidSettings[ch].i);
        m_pidSettings[ch].d = Config::getFanPidD(ch, m_pidSettings[ch].d);
    }

    ESP_LOGI(TAG, "ASIC Frequency: %dMHz", m_asicFrequency);
    ESP_LOGI(TAG, "ASIC voltage: %dmV", m_asicVoltageMillis);
    ESP_LOGI(TAG, "ASIC job interval: %dms", m_asicJobIntervalMs);
    ESP_LOGI(TAG, "invert fan polarity: %s", m_fanInvertPolarity ? "true" : "false");
    ESP_LOGI(TAG, "fan speed: %d%%", (int) m_fanPerc);
}

bool Board::initBoard() {
    m_chipTemps = new float[m_asicCount]();
    return true;
}

void Board::setChipTemp(int nr, float temp) {
    if (nr < 0 || nr >= m_asicCount) {
        return;
    }
    m_chipTemps[nr] = temp;
}

float Board::getChipTemp(int nr) {
    if (nr < 0 || nr >= m_asicCount) {
        return 0.0f;
    }
    return m_chipTemps[nr];
}

void Board::requestChipTemps() {
    // NOP
}

float Board::getMaxChipTemp() {
    float maxTemp = 0.0f;
    for (int i=0;i<m_asicCount;i++) {
        maxTemp = std::max(maxTemp, m_chipTemps[i]);
    }
    return maxTemp;
}

const char *Board::getDeviceModel()
{
    return m_deviceModel;
}

const char *Board::getMiningAgent()
{
    return m_miningAgent;
}

int Board::getVersion()
{
    return m_version;
}

const char *Board::getAsicModel()
{
    return m_asicModel;
}

int Board::getAsicCount()
{
    return m_asicCount;
}

int Board::getAsicJobIntervalMs()
{
    return m_asicJobIntervalMs;
}

bool Board::selfTest(){

    // Initialize the display
    DisplayDriver *temp_display;
    temp_display = new DisplayDriver();
    temp_display->init(this);

    temp_display->logMessage("Self test not supported on this board...");
    ESP_LOGI("board", "Self test not supported on this board");
    vTaskDelay(pdMS_TO_TICKS(1000));

    return false;
}

// requires loadSettings to update the variables
bool Board::setAsicFrequency(float frequency) {
    if (!validateFrequency(frequency)) {
        return false;
    }

    // not initialized
    if (!m_asics) {
        return false;
    }

    return m_asics->setAsicFrequency(frequency);
}

// set and get version rolling frequency
// requires loadSettings to update the variables
void Board::setVrFrequency(uint32_t freq) {
    if (!m_asics) {
        return;
    }
    m_asics->setVrFrequency(freq);
}

bool Board::validateVoltage(float core_voltage) {
    if (core_voltage == 0.0f) {
        return true;  // 0V = disable output
    }
    int millis = (int) (core_voltage * 1000.0f);
    // we allow m_absMaxAsicVoltageMillis = 0 for no limit to not break what was
    // working before on nerdaxe and nerdaxegamma
    if (m_absMinAsicVoltageMillis && millis < m_absMinAsicVoltageMillis) {
        ESP_LOGE(TAG, "Validation error. ASIC voltage %d is lower than absolute minimum value %d", millis, m_absMinAsicVoltageMillis);
        return false;
    }
    if (m_absMaxAsicVoltageMillis && millis > m_absMaxAsicVoltageMillis) {
        ESP_LOGE(TAG, "Validation error. ASIC voltage %d is higher than absolute maximum value %d", millis, m_absMaxAsicVoltageMillis);
        return false;
    }
    return true;
}

bool Board::validateFrequency(float frequency) {
    // we allow m_absMaxAsicFrequency = 0 for no limit to not break what was
    // working before on nerdaxe and nerdaxegamma
    if (m_absMaxAsicFrequency && frequency > (float) m_absMaxAsicFrequency) {
        ESP_LOGE(TAG, "Validation error. ASIC Frequency %.3f is higher than absolute maximum value %.3f", frequency, (float) m_absMaxAsicFrequency);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- HashChaser
int Board::getHcMaxFrequency()
{
    if (m_absMaxAsicFrequency) return m_absMaxAsicFrequency;
    // no board limit: largest frequency offered in the UI
    int maxF = m_defaultAsicFrequency;
    for (uint32_t f : m_asicFrequencies) maxF = std::max(maxF, (int) f);
    return maxF;
}

int Board::getHcMaxVoltageMillis()
{
    if (m_absMaxAsicVoltageMillis) return m_absMaxAsicVoltageMillis;
    int maxV = m_defaultAsicVoltageMillis;
    for (uint32_t v : m_asicVoltages) maxV = std::max(maxV, (int) v);
    return maxV;
}

int Board::getHcMinVoltageMillis()
{
    if (m_absMinAsicVoltageMillis) return m_absMinAsicVoltageMillis;
    if (m_ecoAsicVoltageMillis) return m_ecoAsicVoltageMillis;
    int minV = m_defaultAsicVoltageMillis;
    for (uint32_t v : m_asicVoltages) minV = std::min(minV, (int) v);
    return minV;
}

void Board::applyHcOverride()
{
    int f = m_hcOverrideFreq;
    int v = m_hcOverrideMv;
    int minF = m_ecoAsicFrequency ? m_ecoAsicFrequency : 100;
    m_asicFrequency = f ? std::max(minF, std::min(f, getHcMaxFrequency())) : m_baseAsicFrequency;
    m_asicVoltageMillis = v ? std::max(getHcMinVoltageMillis(), std::min(v, getHcMaxVoltageMillis())) : m_baseAsicVoltageMillis;
}

void Board::setHcOverride(int freqMHz, int voltageMv)
{
    if (!m_baseAsicFrequency) {
        m_baseAsicFrequency = m_asicFrequency;
        m_baseAsicVoltageMillis = m_asicVoltageMillis;
    }
    m_hcOverrideFreq = freqMHz > 0 ? freqMHz : 0;
    m_hcOverrideMv = voltageMv > 0 ? voltageMv : 0;
    applyHcOverride();
    ESP_LOGI(TAG, "HashChaser override: %dMHz / %dmV (base %dMHz / %dmV)", m_asicFrequency, m_asicVoltageMillis,
             m_baseAsicFrequency, m_baseAsicVoltageMillis);
}
