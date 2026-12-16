#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/CdmBridgeHelpers.h"
#include "types/Pilot.h"

struct ESB_Api_v1;
struct ESB_Provider;

namespace vacdm::core {

class CdmBridge {
   public:
    CdmBridge() = default;
    ~CdmBridge();

    CdmBridge(const CdmBridge&) = delete;
    CdmBridge(CdmBridge&&) = delete;
    CdmBridge& operator=(const CdmBridge&) = delete;
    CdmBridge& operator=(CdmBridge&&) = delete;

    /// @brief Lazily attaches to EuroScope Plugin Bridge and publishes changed CDM data.
    /// Must be called on the EuroScope main thread.
    void publish(const std::vector<types::Pilot>& pilots, const BridgeAirportPanel& panel);

    /// @brief Unregisters the CDM provider if registered and clears cached state.
    /// Must be called on the EuroScope main thread.
    void shutdown();

   private:
    struct OwnedFields {
        std::uint32_t tobt = 0U;
        std::uint32_t tsat = 0U;
        std::uint32_t ttot = 0U;
        std::uint32_t ctot = 0U;
        std::uint32_t tsac = 0U;
        std::uint32_t asrt = 0U;
        std::uint32_t asat = 0U;
        std::uint32_t tobtSetBy = 0U;
        std::uint32_t airportPanel = 0U;
    };

    bool ensureRegistered();
    bool publishAirportPanel(const BridgeAirportPanel& panel);
    void publishPilots(const std::vector<types::Pilot>& pilots);
    void clearAircraftFields(std::uint64_t aircraft);
    void resetState();

    const ESB_Api_v1* m_api = nullptr;
    ESB_Provider* m_provider = nullptr;
    OwnedFields m_fields{};
    bool m_loggedRegistrationError = false;
    bool m_hasPublishedPanel = false;
    std::string m_lastPanelJson;
    std::map<std::string, BridgeAircraftSnapshot> m_lastPublished;
};

}  // namespace vacdm::core
