#pragma once

#include "ArduinoJson.h"
#include "nvs_config.h"
#include "psram_allocator.h"

class StratumManager;
class StratumTaskBase;
class StratumTaskV1;

enum StratumProtocol {
    STRATUM_V1 = 0,
    STRATUM_V2 = 1
};

class StratumConfig {
  protected:
    bool m_primary = false;
    char *m_host = nullptr;
    int m_port = 0;
    char *m_user = nullptr;
    char *m_password = nullptr;
    bool m_enonceSub = false;
    bool m_tls = false;
    StratumProtocol m_protocol = STRATUM_V1;
    uint32_t m_suggestDiff = 0;
    // rc6 (X-03): SV2 options of the endpoint this connection currently uses (owned copies)
    char *m_sv2Auth = nullptr;
    uint16_t m_sv2Channel = 0;
    bool m_sv2RequireAuth = false; // rc.2 (item 17): per-pool mining.suggest_difficulty, 0 = global setting

  public:
    StratumConfig(int pool);

    ~StratumConfig()
    {
        safe_free(m_host);
        safe_free(m_user);
        safe_free(m_password);
        safe_free(m_sv2Auth);
    }

    void copyInto(StratumConfig *dst);
    bool reload();

    // HashChaser: assign values directly (strings are copied); returns true if changed
    bool assign(const char *host, int port, const char *user, const char *password, bool enonceSub, bool tls,
                StratumProtocol protocol);

    bool isPrimary()
    {
        return m_primary;
    }

    const char *getHost()
    {
        return m_host;
    }

    int getPort()
    {
        return m_port;
    }

    const char *getUser()
    {
        return m_user;
    }

    const char *getPassword()
    {
        return m_password;
    }

    bool isEnonceSubscribeEnabled()
    {
        return m_enonceSub;
    }

    // rc.2: returns true if changed (the connection then re-subscribes)
    bool setSuggestDiff(uint32_t d)
    {
        if (m_suggestDiff == d) return false;
        m_suggestDiff = d;
        return true;
    }

    uint32_t getSuggestDiff()
    {
        return m_suggestDiff;
    }

    bool isTLS() {
        return m_tls;
    }

    StratumProtocol getProtocol() {
        return m_protocol;
    }

    bool isSV2() {
        return m_protocol == STRATUM_V2;
    }

    // rc6 (X-03)
    void setSv2Opts(const char *auth, uint16_t channel, bool requireAuth);
    const char *getSv2Auth() const { return m_sv2Auth ? m_sv2Auth : ""; }
    uint16_t getSv2Channel() const { return m_sv2Channel; }
    bool getSv2RequireAuth() const { return m_sv2RequireAuth; }

    //static void toLog(const StratumConfig &cfg, const char* prefix="");
};

