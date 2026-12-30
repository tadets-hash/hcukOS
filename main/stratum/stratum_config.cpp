#include <cstring>
#include <cstdlib>
#pragma once
#include "stratum_config.h"
#include "ArduinoJson.h"
#include "esp_log.h"
#include "nvs_config.h"
#include "psram_allocator.h"
#include "hashchaser/hc_v2fw.h"

static const char *TAG = "StratumConfig";

static bool strEq(const char *a, const char *b)
{
    if (a == b)
        return true;
    if (!a || !b)
        return false;
    return strcmp(a, b) == 0;
}

StratumConfig::StratumConfig(int pool)
{
    if (!pool) {
        m_primary = true;
        m_host = Config::getStratumURL();
        m_port = Config::getStratumPortNumber();
        m_user = hc::v2UserWithName(Config::getStratumUser());
        m_password = Config::getStratumPass();
        m_enonceSub = Config::isStratumEnonceSubscribe();
        m_tls = Config::isStratumTLS();
        m_protocol = (StratumProtocol) Config::getStratumProtocol();
    } else {
        m_primary = false;
        m_host = Config::getStratumFallbackURL();
        m_port = Config::getStratumFallbackPortNumber();
        m_user = hc::v2UserWithName(Config::getStratumFallbackUser());
        m_password = Config::getStratumFallbackPass();
        m_enonceSub = Config::isStratumFallbackEnonceSubscribe();
        m_tls = Config::isStratumFallbackTLS();
        m_protocol = (StratumProtocol) Config::getFallbackStratumProtocol();
    }
}

bool StratumConfig::reload()
{
    // Load new values
    char *newHost = m_primary ? Config::getStratumURL() : Config::getStratumFallbackURL();
    int newPort   = m_primary ? Config::getStratumPortNumber() : Config::getStratumFallbackPortNumber();
    char *newUser = hc::v2UserWithName(m_primary ? Config::getStratumUser() : Config::getStratumFallbackUser());
    char *newPass = m_primary ? Config::getStratumPass() : Config::getStratumFallbackPass();
    bool newEnsub = m_primary ? Config::isStratumEnonceSubscribe() : Config::isStratumFallbackEnonceSubscribe();
    bool newTLS   = m_primary ? Config::isStratumTLS() : Config::isStratumFallbackTLS();
    StratumProtocol newProto = (StratumProtocol)(m_primary ? Config::getStratumProtocol() : Config::getFallbackStratumProtocol());
    // Compare
    bool same =
        strEq(m_host, newHost) &&
        m_port == newPort &&
        strEq(m_user, newUser) &&
        strEq(m_password, newPass) &&
        m_enonceSub == newEnsub &&
        m_tls == newTLS &&
        m_protocol == newProto;

    if (same) {
        // Free temporary values (they were newly allocated by Config::get)
        safe_free(newHost);
        safe_free(newUser);
        safe_free(newPass);
        return false;
    }

    // Update fields: first free old values
    safe_free(m_host);
    safe_free(m_user);
    safe_free(m_password);

    m_host       = newHost;
    m_port       = newPort;
    m_user       = newUser;
    m_password   = newPass;
    m_enonceSub  = newEnsub;
    m_tls        = newTLS;
    m_protocol   = newProto;

    return true;
}

bool StratumConfig::assign(const char *host, int port, const char *user, const char *password, bool enonceSub, bool tls,
                           StratumProtocol protocol)
{
    if (!host) host = "";
    if (!user) user = "";
    if (!password) password = "";

    bool same = strEq(m_host, host) && m_port == port && strEq(m_user, user) && strEq(m_password, password) &&
                m_enonceSub == enonceSub && m_tls == tls && m_protocol == protocol;
    if (same) {
        return false;
    }

    safe_free(m_host);
    safe_free(m_user);
    safe_free(m_password);

    m_host = strdup(host);
    m_port = port;
    m_user = strdup(user);
    m_password = strdup(password);
    m_enonceSub = enonceSub;
    m_tls = tls;
    m_protocol = protocol;
    return true;
}

void StratumConfig::copyInto(StratumConfig *dst)
{
    safe_free(dst->m_host);
    safe_free(dst->m_user);
    safe_free(dst->m_password);

    dst->m_primary   = m_primary;
    dst->m_host      = m_host ? strdup(m_host) : nullptr;
    dst->m_port      = m_port;
    dst->m_user      = m_user ? strdup(m_user) : nullptr;
    dst->m_password  = m_password ? strdup(m_password) : nullptr;
    dst->m_enonceSub = m_enonceSub;
    dst->m_tls       = m_tls;
    dst->m_protocol  = m_protocol;
    dst->m_suggestDiff = m_suggestDiff;
    dst->setSv2Opts(m_sv2Auth, m_sv2Channel, m_sv2RequireAuth);
}

void StratumConfig::setSv2Opts(const char *auth, uint16_t channel, bool requireAuth)
{
    if (!auth) auth = "";
    if (!m_sv2Auth || strcmp(m_sv2Auth, auth) != 0) {
        safe_free(m_sv2Auth);
        m_sv2Auth = strdup(auth);
    }
    m_sv2Channel = channel;
    m_sv2RequireAuth = requireAuth;
}


/*
void StratumConfig::toLog(const StratumConfig &cfg, const char* prefix) {
    char c = cfg.m_primary ? 'P' : 'S';
    ESP_LOGE(TAG, "%s [%c] host: %s", prefix, c, cfg.m_host ? cfg.m_host : "null");
    ESP_LOGE(TAG, "%s [%c] port: %d", prefix, c, cfg.m_port);
    ESP_LOGE(TAG, "%s [%c] user: %s", prefix, c, cfg.m_user ? cfg.m_user : "null");
    ESP_LOGE(TAG, "%s [%c] pass: %s", prefix, c, cfg.m_password ? cfg.m_password : "null");
    ESP_LOGE(TAG, "%s [%c] esub:  %s", prefix, c, cfg.m_enonceSub ? "true" : "false");
}
*/