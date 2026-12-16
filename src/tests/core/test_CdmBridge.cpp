#include <gtest/gtest.h>

#include <chrono>
#include <string>

#include "core/CdmBridgeHelpers.h"
#include "types/Pilot.h"

namespace vacdm::core::tests {

namespace {
std::chrono::utc_clock::time_point makeUtcTime(int year, unsigned month, unsigned day, int hour, int minute,
                                               int second = 0) {
    const std::chrono::year_month_day ymd{std::chrono::year{year}, std::chrono::month{month}, std::chrono::day{day}};
    const auto dayTime = std::chrono::hours{hour} + std::chrono::minutes{minute} + std::chrono::seconds{second};
    const std::chrono::sys_seconds sysTime = std::chrono::sys_days{ymd} + dayTime;
    return std::chrono::utc_clock::from_sys(sysTime);
}
}  // namespace

TEST(CdmBridgeHelpersTest, ConvertsUtcTimePointsToMinutesSinceMidnight) {
    EXPECT_EQ(timePointToMinutesSinceMidnightUtc(makeUtcTime(2026, 6, 2, 0, 0)), 0);
    EXPECT_EQ(timePointToMinutesSinceMidnightUtc(makeUtcTime(2026, 6, 2, 10, 20)), 620);
    EXPECT_EQ(timePointToMinutesSinceMidnightUtc(makeUtcTime(2026, 6, 2, 23, 59, 59)), 1439);
    EXPECT_EQ(timePointToMinutesSinceMidnightUtc(types::defaultTime), std::nullopt);
    EXPECT_EQ(timePointToMinutesSinceMidnightUtc(std::chrono::utc_clock::time_point(std::chrono::seconds(-5))),
              std::nullopt);
}

TEST(CdmBridgeHelpersTest, ParsesTsacStringsToMinutesSinceMidnight) {
    EXPECT_EQ(hhmmStringToMinutesSinceMidnightUtc("0000"), 0);
    EXPECT_EQ(hhmmStringToMinutesSinceMidnightUtc("1020"), 620);
    EXPECT_EQ(hhmmStringToMinutesSinceMidnightUtc("2359"), 1439);
    EXPECT_EQ(hhmmStringToMinutesSinceMidnightUtc(" 0845 "), 525);
    EXPECT_EQ(hhmmStringToMinutesSinceMidnightUtc("10:20"), 620);
    EXPECT_EQ(hhmmStringToMinutesSinceMidnightUtc("2026-06-02T14:35:00Z"), 875);

    EXPECT_EQ(hhmmStringToMinutesSinceMidnightUtc(""), std::nullopt);
    EXPECT_EQ(hhmmStringToMinutesSinceMidnightUtc("----"), std::nullopt);
    EXPECT_EQ(hhmmStringToMinutesSinceMidnightUtc("2400"), std::nullopt);
    EXPECT_EQ(hhmmStringToMinutesSinceMidnightUtc("1260"), std::nullopt);
    EXPECT_EQ(hhmmStringToMinutesSinceMidnightUtc("123"), std::nullopt);
    EXPECT_EQ(hhmmStringToMinutesSinceMidnightUtc("abcd"), std::nullopt);
}

TEST(CdmBridgeHelpersTest, SanitizesBridgeStringFields) {
    EXPECT_EQ(sanitizeBridgeString("  VVTS_DEL  ", 16), "VVTS_DEL");
    EXPECT_EQ(sanitizeBridgeString("12345678901234567890", 16), "1234567890123456");
    EXPECT_EQ(sanitizeBridgeString("BAD\nCHAR\tHERE", 32), "BADCHARHERE");
    EXPECT_EQ(sanitizeBridgeString("   ", 16), "");
}

TEST(CdmBridgeHelpersTest, ExtractsAircraftSnapshotAndClearsExemptTimes) {
    types::Pilot pilot;
    pilot.callsign = "HVN123";
    pilot.tobt = makeUtcTime(2026, 6, 2, 10, 0);
    pilot.tsat = makeUtcTime(2026, 6, 2, 10, 15);
    pilot.ttot = makeUtcTime(2026, 6, 2, 10, 25);
    pilot.ctot = makeUtcTime(2026, 6, 2, 10, 30);
    pilot.tsac = "1015";
    pilot.asrt = makeUtcTime(2026, 6, 2, 10, 12);
    pilot.asat = makeUtcTime(2026, 6, 2, 10, 16);
    pilot.tobtSetBy = "  VVTS_DEL  ";

    const auto snapshot = buildAircraftSnapshot(pilot);
    EXPECT_EQ(snapshot.tobt, 600);
    EXPECT_EQ(snapshot.tsat, 615);
    EXPECT_EQ(snapshot.ttot, 625);
    EXPECT_EQ(snapshot.ctot, 630);
    EXPECT_EQ(snapshot.tsac, 615);
    EXPECT_EQ(snapshot.asrt, 612);
    EXPECT_EQ(snapshot.asat, 616);
    EXPECT_EQ(snapshot.tobtSetBy, "VVTS_DEL");

    pilot.exemptFromCdm = true;
    const auto exemptSnapshot = buildAircraftSnapshot(pilot);
    EXPECT_EQ(exemptSnapshot.tobt, std::nullopt);
    EXPECT_EQ(exemptSnapshot.tsat, std::nullopt);
    EXPECT_EQ(exemptSnapshot.ttot, std::nullopt);
    EXPECT_EQ(exemptSnapshot.ctot, std::nullopt);
    EXPECT_EQ(exemptSnapshot.asrt, 612);
    EXPECT_EQ(exemptSnapshot.asat, 616);
}

TEST(CdmBridgeHelpersTest, BuildsAirportPanelJsonForVsmrSchema12) {
    BridgeAirportPanel panel;
    panel.canControl = true;
    panel.nativePanel = true;
    panel.atfcm = false;
    panel.bmi = false;
    panel.capacityAirport = "";
    panel.airports = {
        {"VVTS", "VVTS_DEL", true, false},
        {"VVNB", "", false, false},
    };

    const std::string json = buildAirportPanelJson(panel);
    const std::string expected =
        "{\"version\":1,\"can_control\":true,\"native_panel\":true,\"atfcm\":false,\"bmi\":false,"
        "\"capacity_airport\":\"\",\"airports\":[{\"icao\":\"VVTS\",\"master\":\"VVTS_DEL\",\"local\":true,"
        "\"pending\":false},{\"icao\":\"VVNB\",\"master\":\"\",\"local\":false,\"pending\":false}]}";
    EXPECT_EQ(json, expected);
}

TEST(CdmBridgeHelpersTest, AirportPanelSanitizesEscapesAndDeduplicatesAirports) {
    BridgeAirportPanel panel;
    panel.canControl = false;
    panel.nativePanel = true;
    panel.airports = {
        {"vvts", "VVTS_TWR", false, false},
        {"VVTS", "DUPLICATE", true, false},
        {"INVALID", "X", false, false},
        {"VVNB", "  VVNB\"\\TWR  ", false, true},
    };

    const std::string json = buildAirportPanelJson(panel);
    const std::string expected =
        "{\"version\":1,\"can_control\":false,\"native_panel\":true,\"atfcm\":false,\"bmi\":false,"
        "\"capacity_airport\":\"\",\"airports\":[{\"icao\":\"VVTS\",\"master\":\"VVTS_TWR\",\"local\":false,"
        "\"pending\":false},{\"icao\":\"VVNB\",\"master\":\"VVNB\\\"\\\\TWR\",\"local\":false,\"pending\":true}]}";
    EXPECT_EQ(json, expected);
}

TEST(CdmBridgeHelpersTest, ResolvesMasterLabelForLocalAndRemoteStates) {
    EXPECT_EQ(resolveAirportMasterLabel("", true, "VVTS_DEL"), "VVTS_DEL");
    EXPECT_EQ(resolveAirportMasterLabel("VVTS_GND", true, "VVTS_DEL"), "VVTS_GND");
    EXPECT_EQ(resolveAirportMasterLabel("VVTS_DEL", false, "VVTS_DEL"), "");
    EXPECT_EQ(resolveAirportMasterLabel("VVTS_GND", false, "VVTS_DEL"), "VVTS_GND");
}

TEST(CdmBridgeHelpersTest, ParsesCdmCommandAliases) {
    const auto master = parseCdmCommand(".cdm master vvts");
    EXPECT_EQ(master.kind, CdmCommandKind::Master);
    EXPECT_EQ(master.argument, "VVTS");
    EXPECT_EQ(master.rewrittenAcdmCommand, ".ACDM MASTER VVTS");

    const auto masterMissingIcao = parseCdmCommand(".CDM   MASTER");
    EXPECT_EQ(masterMissingIcao.kind, CdmCommandKind::Master);
    EXPECT_EQ(masterMissingIcao.argument, "");
    EXPECT_EQ(masterMissingIcao.rewrittenAcdmCommand, ".ACDM MASTER");

    const auto slaveIcao = parseCdmCommand(".cdm slave VVNB");
    EXPECT_EQ(slaveIcao.kind, CdmCommandKind::Slave);
    EXPECT_EQ(slaveIcao.argument, "VVNB");
    EXPECT_EQ(slaveIcao.rewrittenAcdmCommand, ".ACDM SLAVE VVNB");

    const auto slaveAll = parseCdmCommand(".cdm slave");
    EXPECT_EQ(slaveAll.kind, CdmCommandKind::Slave);
    EXPECT_EQ(slaveAll.rewrittenAcdmCommand, ".ACDM SLAVE");

    EXPECT_EQ(parseCdmCommand(".cdm panel").kind, CdmCommandKind::Panel);
    EXPECT_EQ(parseCdmCommand("  .CDM   REFRESH  ").kind, CdmCommandKind::Refresh);

    const auto atfcm = parseCdmCommand(".cdm atfcm");
    EXPECT_EQ(atfcm.kind, CdmCommandKind::Unsupported);
    EXPECT_EQ(atfcm.argument, "ATFCM");

    const auto capacity = parseCdmCommand(".cdm capacity VVTS");
    EXPECT_EQ(capacity.kind, CdmCommandKind::Unsupported);
    EXPECT_EQ(capacity.argument, "CAPACITY");

    EXPECT_EQ(parseCdmCommand(".cdm").kind, CdmCommandKind::Unknown);
    EXPECT_EQ(parseCdmCommand(".cdm bogus").kind, CdmCommandKind::Unknown);
    EXPECT_EQ(parseCdmCommand(".acdm master VVTS").kind, CdmCommandKind::NotCdm);
    EXPECT_EQ(parseCdmCommand(".cdmfoo panel").kind, CdmCommandKind::NotCdm);
    EXPECT_EQ(parseCdmCommand("").kind, CdmCommandKind::NotCdm);
}

}  // namespace vacdm::core::tests
