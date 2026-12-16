#pragma once

#include <chrono>
#include <list>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#pragma warning(push, 0)
#include "EuroScopePlugIn.h"
#pragma warning(pop)

#include <json/json.h>

#include "types/Pilot.h"

using namespace vacdm;

namespace vacdm::core {

constexpr int updateCycleSeconds = 5;
constexpr int metadataRefreshSeconds = 60;
class DataManager {
   private:
    DataManager();

    std::thread m_worker;
    bool m_pause;
    bool m_stop;

    void run();

   public:
    ~DataManager();
    DataManager(const DataManager &) = delete;
    DataManager(DataManager &&) = delete;

    DataManager &operator=(const DataManager &) = delete;
    DataManager &operator=(DataManager &&) = delete;
    static DataManager &instance();


    enum class MessageType {
        None,
        Post,
        Patch,
        UpdateEXOT,
        UpdateTOBT,
        UpdateTOBTConfirmed,
        UpdateASAT,
        UpdateARDT,
        UpdateASRT,
        UpdateAOBT,
        UpdateAORT,
        ResetTOBT,
        ResetASAT,
        ResetASRT,
        ResetTOBTConfirmed,
        ResetAORT,
        ResetAOBT,
        ResetPilot,
        RemoveLocalPilot,
        UpdateTSAC,
        UpdateATOT,
        UpdateAOBTAuto,
        TriggerPush
    };

   private:
    std::mutex m_pilotLock;
    std::map<std::string, std::array<types::Pilot, 3>> m_pilots;
    std::mutex m_airportLock;
    std::list<std::string> m_activeAirports;

    struct EuroscopeFlightplanUpdate {
        std::chrono::utc_clock::time_point timeIssued;
        types::Pilot data;
    };

    std::mutex m_euroscopeUpdatesLock;
    std::list<EuroscopeFlightplanUpdate> m_euroscopeFlightplanUpdates;
    std::map<std::string, std::chrono::utc_clock::time_point> m_backendPurgedCallsigns;

    /// @brief consolidates all flightplan updates by throwing out old updates and keeping the most current ones
    /// @param list of flightplans to consolidate
    void consolidateFlightplanUpdates(std::list<EuroscopeFlightplanUpdate> &list);
    /// @brief updates the pilots with the saved EuroScope flightplan updates
    /// @param pilots to update
    void processEuroScopeUpdates(std::map<std::string, std::array<types::Pilot, 3U>> &pilots);
    /// @brief gathers all information from EuroScope::CFlightPlan and converts it to type Pilot
    types::Pilot CFlightPlanToPilot(const EuroScopePlugIn::CFlightPlan flightplan);
    /// @brief updates the local data with the data from the backend
    /// @param pilots to update
    void consolidateWithBackend(std::map<std::string, std::array<types::Pilot, 3U>> &pilots);
    /// @brief consolidates EuroScope and backend data
    /// @param pilot
    void consolidateData(std::array<types::Pilot, 3> &pilot);

    MessageType deltaEuroscopeToBackend(const std::array<types::Pilot, 3> &data, Json::Value &message);

    struct AsynchronousMessage {
        const MessageType type;
        const std::string callsign;
        const std::chrono::utc_clock::time_point value;
    };

    std::mutex m_asyncMessagesLock;
    std::list<struct AsynchronousMessage> m_asynchronousMessages;
    void processAsynchronousMessages(std::map<std::string, std::array<types::Pilot, 3U>> &pilots);

    struct PendingUpdate {
        MessageType type;
        std::string callsign;
        std::chrono::utc_clock::time_point recordedTime;
        std::chrono::utc_clock::time_point triggerTime;
        std::string groundState;
    };
    std::mutex m_pendingUpdatesLock;
    std::list<PendingUpdate> m_pendingUpdates;
    void processPendingUpdates(std::map<std::string, std::array<types::Pilot, 3U>> &pilots);

    struct EuroScopeAction {
        std::string callsign;
        std::string groundState;
    };
    std::mutex m_euroscopeActionsLock;
    std::list<EuroScopeAction> m_euroscopeActions;

   public:
    void setActiveAirports(const std::list<std::string> activeAirports);
    std::list<std::string> getActiveAirports();
    void queueFlightplanUpdate(EuroScopePlugIn::CFlightPlan flightplan);
    void forceFlightplanUpdate(EuroScopePlugIn::CFlightPlan flightplan);
    void prunePurgedCache();
    void handleDisconnectedFlights(const std::set<std::string>& activeCallsigns);
    void handleTagFunction(MessageType message, const std::string callsign,
                           const std::chrono::utc_clock::time_point value);

    bool checkPilotExists(const std::string &callsign);
    const types::Pilot getPilot(const std::string &callsign);
    std::vector<types::Pilot> getAllPilots();
    void pause();
    void resume();

    /// @brief Drains the EuroScope action queue; call from EuroScope main thread only.
    std::list<EuroScopeAction> popEuroScopeActions();
};
}  // namespace vacdm::core
