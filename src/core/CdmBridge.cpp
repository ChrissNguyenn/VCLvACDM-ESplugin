#include "core/CdmBridge.h"

#include <cstddef>
#include <optional>
#include <set>

// Only this translation unit instantiates the esbridge.h client shim.
#pragma warning(push, 0)
#define ESB_CLIENT_SHIM
#include "esbridge.h"
#pragma warning(pop)

#include "log/Logger.h"

namespace vacdm::core {

namespace {

constexpr const char* kCdmProviderId = "com.viffsys.cdm";
constexpr uint32_t kCdmSchemaMajor = 1U;
constexpr uint32_t kCdmSchemaMinor = 2U;

constexpr std::size_t kMinimumApiSize = offsetof(ESB_Api_v1, clear_ac) + sizeof(decltype(ESB_Api_v1::clear_ac));

const ESB_FieldDecl kCdmFields[] = {
    {"tobt", ESB_T_I64, ESB_SCOPE_AIRCRAFT, ESB_F_DENSE, 0U, "Target Off-Block Time (minutes since midnight UTC)"},
    {"tsat", ESB_T_I64, ESB_SCOPE_AIRCRAFT, ESB_F_DENSE, 0U,
     "Target Start-Up Approval Time (minutes since midnight UTC)"},
    {"ttot", ESB_T_I64, ESB_SCOPE_AIRCRAFT, ESB_F_DENSE, 0U, "Target Take-Off Time (minutes since midnight UTC)"},
    {"ctot", ESB_T_I64, ESB_SCOPE_AIRCRAFT, 0U, 0U, "Calculated Take-Off Time (minutes since midnight UTC)"},
    {"tsac", ESB_T_I64, ESB_SCOPE_AIRCRAFT, 0U, 0U,
     "Target Start-Up Approval Confirmed time (minutes since midnight UTC)"},
    {"asrt", ESB_T_I64, ESB_SCOPE_AIRCRAFT, 0U, 0U, "Actual Start-Up Request Time (minutes since midnight UTC)"},
    {"asat", ESB_T_I64, ESB_SCOPE_AIRCRAFT, 0U, 0U, "Actual Start-Up Approval Time (minutes since midnight UTC)"},
    {"deice", ESB_T_STR, ESB_SCOPE_AIRCRAFT, 0U, 32U, "De-icing status (unused by VCLvACDM)"},
    {"tobt_set_by", ESB_T_STR, ESB_SCOPE_AIRCRAFT, 0U, static_cast<uint32_t>(kBridgeMaxTobtSetByBytes),
     "Source that set TOBT"},
    {"flow_restriction", ESB_T_STR, ESB_SCOPE_AIRCRAFT, 0U, 512U, "Flow restriction (unused by VCLvACDM)"},
    {"ecfmp_restriction", ESB_T_STR, ESB_SCOPE_AIRCRAFT, 0U, 64U, "ECFMP restriction (unused by VCLvACDM)"},
    {"manual_ctot", ESB_T_BOOL, ESB_SCOPE_AIRCRAFT, 0U, 0U, "Manual CTOT flag (unused by VCLvACDM)"},
    {"airport_panel", ESB_T_STR, ESB_SCOPE_GLOBAL, 0U, static_cast<uint32_t>(kBridgeMaxPanelBytes),
     "Airport master/slave panel JSON (schema 1.2)"},
};

bool servesRequiredMembers(const ESB_Api_v1& api) noexcept {
    return api.abi_version == ESB_ABI_VERSION && api.struct_size >= kMinimumApiSize &&
           api.register_provider != nullptr && api.unregister_provider != nullptr && api.own_field != nullptr &&
           api.set_global != nullptr && api.clear_global != nullptr && api.aircraft != nullptr &&
           api.set_ac != nullptr && api.clear_ac != nullptr;
}

ESB_Status syncOptionalInt64(const ESB_Api_v1& api, ESB_Provider* provider, ESB_Aircraft aircraft, ESB_FieldId field,
                             const std::optional<std::int64_t>& next, const std::optional<std::int64_t>* prev) {
    if (field == ESB_FIELD_NONE) {
        return ESB_OK;
    }
    if (prev != nullptr && *prev == next) {
        return ESB_OK;
    }
    if (next.has_value()) {
        const ESB_Value val = ESB_I64(*next);
        return api.set_ac(provider, aircraft, field, &val);
    }
    return api.clear_ac(provider, aircraft, field);
}

ESB_Status syncOptionalString(const ESB_Api_v1& api, ESB_Provider* provider, ESB_Aircraft aircraft, ESB_FieldId field,
                              const std::string& next, const std::string* prev) {
    if (field == ESB_FIELD_NONE) {
        return ESB_OK;
    }
    if (prev != nullptr && *prev == next) {
        return ESB_OK;
    }
    if (!next.empty()) {
        const ESB_Value val = ESB_Str(next.c_str());
        return api.set_ac(provider, aircraft, field, &val);
    }
    return api.clear_ac(provider, aircraft, field);
}

}  // namespace

CdmBridge::~CdmBridge() { this->shutdown(); }

void CdmBridge::resetState() {
    this->m_provider = nullptr;
    this->m_api = nullptr;
    this->m_fields = {};
    this->m_hasPublishedPanel = false;
    this->m_lastPanelJson.clear();
    this->m_lastPublished.clear();
}

void CdmBridge::shutdown() {
    if (this->m_provider != nullptr && this->m_api != nullptr && ::GetModuleHandleA(ESB_MODULE_NAME) != nullptr) {
        this->m_api->unregister_provider(this->m_provider);
    }
    this->resetState();
}

bool CdmBridge::ensureRegistered() {
    if (::GetModuleHandleA(ESB_MODULE_NAME) == nullptr) {
        esb_api = nullptr;
        if (this->m_provider != nullptr || this->m_api != nullptr) {
            this->resetState();
        }
        return false;
    }

    if (this->m_provider != nullptr && this->m_api != nullptr) {
        return true;
    }

    const ESB_Api_v1* api = ESB_Attach();
    if (api == nullptr || !servesRequiredMembers(*api)) {
        return false;
    }

    ESB_ProviderDecl decl{};
    decl.struct_size = static_cast<uint32_t>(sizeof(ESB_ProviderDecl));
    decl.provider_id = kCdmProviderId;
    decl.schema_major = kCdmSchemaMajor;
    decl.schema_minor = kCdmSchemaMinor;
    decl.display_name = "VCLvACDM";
    decl.contact = "VCLvACC";
    decl.fields = kCdmFields;
    decl.field_count = static_cast<uint32_t>(sizeof(kCdmFields) / sizeof(kCdmFields[0]));
    decl.module = ESB_SelfModule();

    ESB_Provider* provider = nullptr;
    const ESB_Status status = api->register_provider(&decl, &provider);
    if (status != ESB_OK || provider == nullptr) {
        if (!this->m_loggedRegistrationError) {
            const std::string msg = "EuroScope Plugin Bridge registration failed for com.viffsys.cdm (status " +
                                    std::to_string(status) + ")";
            logging::Logger::instance().log(logging::Logger::LogSender::vACDM, msg,
                                            logging::Logger::LogLevel::Warning);
            this->m_loggedRegistrationError = true;
        }
        return false;
    }

    OwnedFields owned{};
    const auto resolveOwned = [&](const char* name, std::uint32_t& out) -> bool {
        ESB_FieldId id = ESB_FIELD_NONE;
        const ESB_Status fieldStatus = api->own_field(provider, name, &id);
        if (fieldStatus != ESB_OK || id == ESB_FIELD_NONE) {
            return false;
        }
        out = id;
        return true;
    };

    const bool ok = resolveOwned("tobt", owned.tobt) && resolveOwned("tsat", owned.tsat) &&
                    resolveOwned("ttot", owned.ttot) && resolveOwned("ctot", owned.ctot) &&
                    resolveOwned("tsac", owned.tsac) && resolveOwned("asrt", owned.asrt) &&
                    resolveOwned("asat", owned.asat) && resolveOwned("tobt_set_by", owned.tobtSetBy) &&
                    resolveOwned("airport_panel", owned.airportPanel);
    if (!ok) {
        api->unregister_provider(provider);
        if (!this->m_loggedRegistrationError) {
            logging::Logger::instance().log(logging::Logger::LogSender::vACDM,
                                            "EuroScope Plugin Bridge field resolution failed for com.viffsys.cdm",
                                            logging::Logger::LogLevel::Warning);
            this->m_loggedRegistrationError = true;
        }
        return false;
    }

    this->m_api = api;
    this->m_provider = provider;
    this->m_fields = owned;
    this->m_loggedRegistrationError = false;
    this->m_hasPublishedPanel = false;
    this->m_lastPanelJson.clear();
    this->m_lastPublished.clear();

    logging::Logger::instance().log(logging::Logger::LogSender::vACDM,
                                    "Registered EuroScope Plugin Bridge provider com.viffsys.cdm (schema 1.2)",
                                    logging::Logger::LogLevel::Info);
    return true;
}

bool CdmBridge::publishAirportPanel(const BridgeAirportPanel& panel) {
    const std::string json = buildAirportPanelJson(panel);
    if (this->m_hasPublishedPanel && json == this->m_lastPanelJson) {
        return true;
    }
    if (json.size() > kBridgeMaxPanelBytes) {
        return true;
    }

    const ESB_Value val = ESB_Str(json.c_str());
    const ESB_Status status = this->m_api->set_global(this->m_provider, this->m_fields.airportPanel, &val);
    if (status == ESB_E_SHUTDOWN) {
        this->shutdown();
        return false;
    }
    if (status == ESB_OK) {
        this->m_lastPanelJson = json;
        this->m_hasPublishedPanel = true;
    }
    return true;
}

void CdmBridge::clearAircraftFields(std::uint64_t aircraft) {
    const ESB_Aircraft ac = static_cast<ESB_Aircraft>(aircraft);
    const std::uint32_t fieldIds[] = {
        this->m_fields.tobt, this->m_fields.tsat, this->m_fields.ttot, this->m_fields.ctot,
        this->m_fields.tsac, this->m_fields.asrt, this->m_fields.asat, this->m_fields.tobtSetBy,
    };
    for (const std::uint32_t fieldId : fieldIds) {
        if (fieldId != ESB_FIELD_NONE) {
            this->m_api->clear_ac(this->m_provider, ac, fieldId);
        }
    }
}

void CdmBridge::publishPilots(const std::vector<types::Pilot>& pilots) {
    std::map<std::string, BridgeAircraftSnapshot> current;
    for (const auto& pilot : pilots) {
        if (pilot.callsign.empty() || pilot.inactive) {
            continue;
        }
        BridgeAircraftSnapshot snapshot = buildAircraftSnapshot(pilot);
        if (snapshot.hasData()) {
            current.emplace(pilot.callsign, std::move(snapshot));
        }
    }

    for (auto it = this->m_lastPublished.begin(); it != this->m_lastPublished.end();) {
        if (current.find(it->first) == current.end()) {
            ESB_Aircraft ac = ESB_AIRCRAFT_NONE;
            if (this->m_api->aircraft(it->first.c_str(), &ac) == ESB_OK && ac != ESB_AIRCRAFT_NONE) {
                this->clearAircraftFields(ac);
            }
            it = this->m_lastPublished.erase(it);
        } else {
            ++it;
        }
    }

    for (const auto& [callsign, snapshot] : current) {
        const auto prevIt = this->m_lastPublished.find(callsign);
        if (prevIt != this->m_lastPublished.end() && prevIt->second == snapshot) {
            continue;
        }

        ESB_Aircraft ac = ESB_AIRCRAFT_NONE;
        const ESB_Status acStatus = this->m_api->aircraft(callsign.c_str(), &ac);
        if (acStatus == ESB_E_SHUTDOWN) {
            this->shutdown();
            return;
        }
        if (acStatus != ESB_OK || ac == ESB_AIRCRAFT_NONE) {
            continue;
        }

        const BridgeAircraftSnapshot* prev = (prevIt != this->m_lastPublished.end()) ? &prevIt->second : nullptr;
        const auto checkShutdown = [&](ESB_Status status) -> bool {
            if (status == ESB_E_SHUTDOWN) {
                this->shutdown();
                return true;
            }
            return false;
        };

        if (checkShutdown(syncOptionalInt64(*this->m_api, this->m_provider, ac, this->m_fields.tobt, snapshot.tobt,
                                            prev != nullptr ? &prev->tobt : nullptr)) ||
            checkShutdown(syncOptionalInt64(*this->m_api, this->m_provider, ac, this->m_fields.tsat, snapshot.tsat,
                                            prev != nullptr ? &prev->tsat : nullptr)) ||
            checkShutdown(syncOptionalInt64(*this->m_api, this->m_provider, ac, this->m_fields.ttot, snapshot.ttot,
                                            prev != nullptr ? &prev->ttot : nullptr)) ||
            checkShutdown(syncOptionalInt64(*this->m_api, this->m_provider, ac, this->m_fields.ctot, snapshot.ctot,
                                            prev != nullptr ? &prev->ctot : nullptr)) ||
            checkShutdown(syncOptionalInt64(*this->m_api, this->m_provider, ac, this->m_fields.tsac, snapshot.tsac,
                                            prev != nullptr ? &prev->tsac : nullptr)) ||
            checkShutdown(syncOptionalInt64(*this->m_api, this->m_provider, ac, this->m_fields.asrt, snapshot.asrt,
                                            prev != nullptr ? &prev->asrt : nullptr)) ||
            checkShutdown(syncOptionalInt64(*this->m_api, this->m_provider, ac, this->m_fields.asat, snapshot.asat,
                                            prev != nullptr ? &prev->asat : nullptr)) ||
            checkShutdown(syncOptionalString(*this->m_api, this->m_provider, ac, this->m_fields.tobtSetBy,
                                             snapshot.tobtSetBy, prev != nullptr ? &prev->tobtSetBy : nullptr))) {
            return;
        }

        this->m_lastPublished[callsign] = snapshot;
    }
}

void CdmBridge::publish(const std::vector<types::Pilot>& pilots, const BridgeAirportPanel& panel) {
    if (!this->ensureRegistered()) {
        return;
    }
    if (!this->publishAirportPanel(panel)) {
        return;
    }
    this->publishPilots(pilots);
}

}  // namespace vacdm::core
