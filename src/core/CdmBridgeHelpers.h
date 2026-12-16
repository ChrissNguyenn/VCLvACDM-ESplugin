#pragma once

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "types/Pilot.h"

namespace vacdm::core {

inline constexpr std::size_t kBridgeMaxTobtSetByBytes = 16U;
inline constexpr std::size_t kBridgeMaxMasterBytes = 32U;
inline constexpr std::size_t kBridgeMaxPanelBytes = 65536U;

struct BridgeAircraftSnapshot {
    std::optional<std::int64_t> tobt;
    std::optional<std::int64_t> tsat;
    std::optional<std::int64_t> ttot;
    std::optional<std::int64_t> ctot;
    std::optional<std::int64_t> tsac;
    std::optional<std::int64_t> asrt;
    std::optional<std::int64_t> asat;
    std::string tobtSetBy;

    bool hasData() const noexcept {
        return tobt.has_value() || tsat.has_value() || ttot.has_value() || ctot.has_value() || tsac.has_value() ||
               asrt.has_value() || asat.has_value() || !tobtSetBy.empty();
    }

    bool operator==(const BridgeAircraftSnapshot& other) const noexcept = default;
};

struct BridgeAirportStatus {
    std::string icao;
    std::string master;
    bool local = false;
    bool pending = false;
};

struct BridgeAirportPanel {
    bool canControl = true;
    bool nativePanel = true;
    bool atfcm = false;
    bool bmi = false;
    std::string capacityAirport;
    std::vector<BridgeAirportStatus> airports;
};

enum class CdmCommandKind {
    NotCdm,
    Master,
    Slave,
    Panel,
    Refresh,
    Unsupported,
    Unknown,
};

struct ParsedCdmCommand {
    CdmCommandKind kind = CdmCommandKind::NotCdm;
    std::string rewrittenAcdmCommand;
    std::string argument;
};

inline std::string sanitizeBridgeString(std::string_view input, std::size_t maxBytes) {
    std::size_t first = 0U;
    std::size_t last = input.size();
    while (first < last && std::isspace(static_cast<unsigned char>(input[first])) != 0) {
        ++first;
    }
    while (last > first && std::isspace(static_cast<unsigned char>(input[last - 1U])) != 0) {
        --last;
    }

    std::string clean;
    clean.reserve(std::min<std::size_t>(last - first, maxBytes));
    for (std::size_t i = first; i < last && clean.size() < maxBytes; ++i) {
        const unsigned char ch = static_cast<unsigned char>(input[i]);
        if (ch < 0x20U || ch == 0x7fU) {
            continue;
        }
        clean.push_back(static_cast<char>(ch));
    }

    while (!clean.empty() && std::isspace(static_cast<unsigned char>(clean.back())) != 0) {
        clean.pop_back();
    }
    return clean;
}

inline std::optional<std::int64_t> timePointToMinutesSinceMidnightUtc(const std::chrono::utc_clock::time_point& tp) {
    if (tp == types::defaultTime || tp.time_since_epoch().count() < 0) {
        return std::nullopt;
    }

    const auto sysTime = std::chrono::utc_clock::to_sys(tp);
    const auto dayStart = std::chrono::floor<std::chrono::days>(sysTime);
    const auto minutes = std::chrono::duration_cast<std::chrono::minutes>(sysTime - dayStart).count();
    if (minutes < 0 || minutes >= 24 * 60) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(minutes);
}

inline std::optional<std::int64_t> hhmmStringToMinutesSinceMidnightUtc(std::string_view input) {
    const std::string trimmed = sanitizeBridgeString(input, 64U);
    if (trimmed.empty()) {
        return std::nullopt;
    }

    const auto parseTwoDigits = [](char tens, char ones, int& out) -> bool {
        if (tens < '0' || tens > '9' || ones < '0' || ones > '9') {
            return false;
        }
        out = (tens - '0') * 10 + (ones - '0');
        return true;
    };

    int hours = -1;
    int minutes = -1;
    if (trimmed.size() == 4U) {
        if (!parseTwoDigits(trimmed[0], trimmed[1], hours) || !parseTwoDigits(trimmed[2], trimmed[3], minutes)) {
            return std::nullopt;
        }
    } else if (trimmed.size() == 5U && trimmed[2] == ':') {
        if (!parseTwoDigits(trimmed[0], trimmed[1], hours) || !parseTwoDigits(trimmed[3], trimmed[4], minutes)) {
            return std::nullopt;
        }
    } else if (trimmed.size() >= 16U && (trimmed[10] == 'T' || trimmed[10] == 't') && trimmed[13] == ':') {
        if (!parseTwoDigits(trimmed[11], trimmed[12], hours) || !parseTwoDigits(trimmed[14], trimmed[15], minutes)) {
            return std::nullopt;
        }
    } else {
        return std::nullopt;
    }

    if (hours < 0 || hours > 23 || minutes < 0 || minutes > 59) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(hours * 60 + minutes);
}

inline BridgeAircraftSnapshot buildAircraftSnapshot(const types::Pilot& pilot) {
    BridgeAircraftSnapshot snapshot;
    if (!pilot.exemptFromCdm) {
        snapshot.tobt = timePointToMinutesSinceMidnightUtc(pilot.tobt);
        snapshot.tsat = timePointToMinutesSinceMidnightUtc(pilot.tsat);
        snapshot.ttot = timePointToMinutesSinceMidnightUtc(pilot.ttot);
        snapshot.ctot = timePointToMinutesSinceMidnightUtc(pilot.ctot);
    }
    snapshot.tsac = hhmmStringToMinutesSinceMidnightUtc(pilot.tsac);
    snapshot.asrt = timePointToMinutesSinceMidnightUtc(pilot.asrt);
    snapshot.asat = timePointToMinutesSinceMidnightUtc(pilot.asat);
    snapshot.tobtSetBy = sanitizeBridgeString(pilot.tobtSetBy, kBridgeMaxTobtSetByBytes);
    return snapshot;
}

inline std::string resolveAirportMasterLabel(std::string_view serverMaster, bool isLocalMaster,
                                             std::string_view localCallsign) {
    const std::string cleanServer = sanitizeBridgeString(serverMaster, kBridgeMaxMasterBytes);
    const std::string cleanLocal = sanitizeBridgeString(localCallsign, kBridgeMaxMasterBytes);
    if (isLocalMaster) {
        return !cleanServer.empty() ? cleanServer : cleanLocal;
    }
    if (!cleanLocal.empty() && cleanServer == cleanLocal) {
        return "";
    }
    return cleanServer;
}

inline std::string normalizeAirportIcao(std::string_view input) {
    std::string trimmed = sanitizeBridgeString(input, 8U);
    if (trimmed.size() != 4U) {
        return "";
    }
    for (char& ch : trimmed) {
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        if (ch < 'A' || ch > 'Z') {
            return "";
        }
    }
    return trimmed;
}

inline void appendJsonEscapedString(std::string& out, std::string_view value) {
    out.push_back('"');
    for (const unsigned char ch : value) {
        if (ch == '"') {
            out += "\\\"";
        } else if (ch == '\\') {
            out += "\\\\";
        } else if (ch >= 0x20U && ch != 0x7fU) {
            out.push_back(static_cast<char>(ch));
        }
    }
    out.push_back('"');
}

inline std::string buildAirportPanelJson(const BridgeAirportPanel& panel) {
    const std::string capacityIcao = normalizeAirportIcao(panel.capacityAirport);

    std::string out;
    out.reserve(256U);
    out += "{\"version\":1,\"can_control\":";
    out += panel.canControl ? "true" : "false";
    out += ",\"native_panel\":";
    out += panel.nativePanel ? "true" : "false";
    out += ",\"atfcm\":";
    out += panel.atfcm ? "true" : "false";
    out += ",\"bmi\":";
    out += panel.bmi ? "true" : "false";
    out += ",\"capacity_airport\":";
    appendJsonEscapedString(out, capacityIcao);
    out += ",\"airports\":[";

    std::set<std::string> seen;
    bool first = true;
    for (const auto& entry : panel.airports) {
        const std::string icao = normalizeAirportIcao(entry.icao);
        if (icao.empty() || !seen.insert(icao).second) {
            continue;
        }
        const std::string master = sanitizeBridgeString(entry.master, kBridgeMaxMasterBytes);

        if (!first) {
            out.push_back(',');
        }
        first = false;
        out += "{\"icao\":";
        appendJsonEscapedString(out, icao);
        out += ",\"master\":";
        appendJsonEscapedString(out, master);
        out += ",\"local\":";
        out += entry.local ? "true" : "false";
        out += ",\"pending\":";
        out += entry.pending ? "true" : "false";
        out.push_back('}');
    }
    out += "]}";
    return out;
}

inline ParsedCdmCommand parseCdmCommand(std::string_view commandLine) {
    std::vector<std::string> tokens;
    std::size_t pos = 0U;
    while (pos < commandLine.size()) {
        while (pos < commandLine.size() && std::isspace(static_cast<unsigned char>(commandLine[pos])) != 0) {
            ++pos;
        }
        if (pos >= commandLine.size()) {
            break;
        }
        const std::size_t start = pos;
        while (pos < commandLine.size() && std::isspace(static_cast<unsigned char>(commandLine[pos])) == 0) {
            ++pos;
        }
        std::string token(commandLine.substr(start, pos - start));
        std::transform(token.begin(), token.end(), token.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
        tokens.push_back(std::move(token));
    }

    if (tokens.empty() || tokens[0] != ".CDM") {
        return {};
    }
    if (tokens.size() == 1U) {
        return {CdmCommandKind::Unknown, "", ""};
    }

    const std::string& subcommand = tokens[1];
    if (subcommand == "MASTER") {
        const std::string arg = tokens.size() >= 3U ? tokens[2] : "";
        return {CdmCommandKind::Master, arg.empty() ? ".ACDM MASTER" : ".ACDM MASTER " + arg, arg};
    }
    if (subcommand == "SLAVE") {
        const std::string arg = tokens.size() >= 3U ? tokens[2] : "";
        return {CdmCommandKind::Slave, arg.empty() ? ".ACDM SLAVE" : ".ACDM SLAVE " + arg, arg};
    }
    if (subcommand == "PANEL") {
        return {CdmCommandKind::Panel, "", ""};
    }
    if (subcommand == "REFRESH") {
        return {CdmCommandKind::Refresh, "", ""};
    }
    if (subcommand == "ATFCM" || subcommand == "CAPACITY") {
        return {CdmCommandKind::Unsupported, "", subcommand};
    }
    return {CdmCommandKind::Unknown, "", subcommand};
}

}  // namespace vacdm::core
