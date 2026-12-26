#line 1 "C:\\Users\\Ales\\Documents\\PlatformIO\\Projects\\MeteoPlaneRadar\\MeteoPlaneRadar\\FlightBoard.cpp"
// =============================================================================
//  MeteoPlaneRadar
//  The official Prague Airport flight board, fetched one direction at a time.
// =============================================================================
#include "FlightBoard.h"
#include "Config.h"
#include "Lang.h"
#include "Net.h"
#include "SerialOut.h"
#include "UI.h"
#include <ArduinoJson.h>
#include <time.h>
#include <stdio.h>
#include <string.h>

#define FLIGHTBOARD_PERIOD_MS 60000UL
#define FLIGHTBOARD_RETRY_MS  60000UL
#define FLIGHTBOARD_RETRY_MAX_MS 900000UL

static FlightBoardFlight s_arrivals[FLIGHTBOARD_MAX_ROWS];
static FlightBoardFlight s_departures[FLIGHTBOARD_MAX_ROWS];
static uint8_t s_arrivalCount = 0;
static uint8_t s_departureCount = 0;
static SrcHealth s_arrivalHealth;
static SrcHealth s_departureHealth;
static uint32_t s_gen = 0;
static bool s_nextDeparture = false;
static uint8_t s_lang = 0xFF;

static int64_t daysFromCivil(int year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yearOfEra = (unsigned)(year - era * 400);
  const unsigned monthPrime = month > 2 ? month - 3 : month + 9;
  const unsigned dayOfYear = (153 * monthPrime + 2) / 5 + day - 1;
  const unsigned dayOfEra = yearOfEra * 365 + yearOfEra / 4 -
                            yearOfEra / 100 + dayOfYear;
  return (int64_t)era * 146097 + dayOfEra - 719468;
}

static bool localFlightTime(const char* iso, char* out, size_t cap) {
  int year, month, day, hour, minute, second;
  if (!iso || sscanf(iso, "%4d-%2d-%2dT%2d:%2d:%2d",
                     &year, &month, &day, &hour, &minute, &second) != 6 ||
      month < 1 || month > 12 || day < 1 || day > 31 ||
      hour > 23 || minute > 59 || second > 60) return false;

  const time_t utc = (time_t)(daysFromCivil(year, (unsigned)month, (unsigned)day) * 86400LL +
                              hour * 3600LL + minute * 60LL + second);
  struct tm local;
  if (!localtime_r(&utc, &local)) return false;
  snprintf(out, cap, "%02d:%02d", local.tm_hour, local.tm_min);
  return true;
}

static void copyAscii(char* out, size_t cap, const char* in) {
  if (!in) in = "";
  Lang_ToAscii(out, cap, in);
}

static uint16_t statusColor(const char* color) {
  if (!strcmp(color, "green")) return C_GREEN;
  if (!strcmp(color, "red")) return C_RED;
  if (!strcmp(color, "yellow")) return C_YELLOW;
  return C_GRAY;
}

static bool parseFlights(const String& json, FlightBoardFlight* out, uint8_t* count) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  JsonArrayConst array = doc.as<JsonArrayConst>();
  if (array.isNull()) return false;

  FlightBoardFlight parsed[FLIGHTBOARD_MAX_ROWS] = {};
  uint8_t n = 0;
  for (JsonVariantConst value : array) {
    if (n >= FLIGHTBOARD_MAX_ROWS) break;
    JsonObjectConst flight = value.as<JsonObjectConst>();
    FlightBoardFlight& row = parsed[n];
    if (!localFlightTime(flight["time"] | "", row.time, sizeof(row.time))) continue;
    copyAscii(row.number, sizeof(row.number), flight["flyNumber"] | "");
    copyAscii(row.destination, sizeof(row.destination), flight["destination"] | "");
    copyAscii(row.state, sizeof(row.state), flight["state"] | "");
    copyAscii(row.terminal, sizeof(row.terminal), flight["terminal"] | "");
    row.color = statusColor(flight["state-color"] | "");
    if (!row.number[0] || !row.destination[0]) continue;
    n++;
  }
  memcpy(out, parsed, sizeof(parsed));
  *count = n;
  return true;
}

static bool fetchFlights(bool departures) {
  SrcHealth& health = departures ? s_departureHealth : s_arrivalHealth;
  FlightBoardFlight* rows = departures ? s_departures : s_arrivals;
  uint8_t& count = departures ? s_departureCount : s_arrivalCount;

  const time_t now = time(nullptr);
  struct tm local;
  if (now < 1700000000 || !localtime_r(&now, &local)) {
    SerialOut.println("LETISTE: systemovy cas zatim neni nastaven");
    health.failed(FLIGHTBOARD_RETRY_MS, FLIGHTBOARD_RETRY_MAX_MS);
    s_gen++;
    return false;
  }

  char from[24];
  snprintf(from, sizeof(from), "%02d-%02d-%04d_%02d-%02d",
           local.tm_mday, local.tm_mon + 1, local.tm_year + 1900,
           local.tm_hour, local.tm_min);
  const char* locale = Lang_Get() == LANG_EN ? "/en" :
                       Lang_Get() == LANG_SK ? "/sk" : "";
  const char* direction = departures ? "departures-shorttime" : "arrivals-shorttime";
  char url[160];
  snprintf(url, sizeof(url),
           "https://api.prg.aero%s/%s?offset=0&limit=%u&from=%s",
           locale, direction, (unsigned)FLIGHTBOARD_MAX_ROWS, from);

  String json;
  bool ok = Net_GetString(url, json, departures ? "PRG_ODLETY" : "PRG_PRILETY");
  if (ok) ok = parseFlights(json, rows, &count);
  if (ok) {
    health.result(true, FLIGHTBOARD_PERIOD_MS);
  } else {
    SerialOut.printf("LETISTE: neplatna odpoved (%s)\n", direction);
    health.failed(FLIGHTBOARD_RETRY_MS, FLIGHTBOARD_RETRY_MAX_MS);
  }
  s_gen++;
  return ok;
}

void FlightBoard_Tick() {
  const uint8_t lang = Lang_Get();
  if (lang != s_lang) {
    s_lang = lang;
    s_arrivalHealth.reset();
    s_departureHealth.reset();
  }

  const bool departures = s_nextDeparture;
  SrcHealth& health = departures ? s_departureHealth : s_arrivalHealth;
  if (!health.due()) {
    s_nextDeparture = !departures;
    return;
  }
  if (!Net_ScreenMay()) return;

  fetchFlights(departures);
  s_nextDeparture = !departures;
}

uint32_t FlightBoard_Gen() { return s_gen; }

const FlightBoardFlight* FlightBoard_Arrivals(uint8_t* count) {
  if (count) *count = s_arrivalCount;
  return s_arrivals;
}

const FlightBoardFlight* FlightBoard_Departures(uint8_t* count) {
  if (count) *count = s_departureCount;
  return s_departures;
}

const SrcHealth& FlightBoard_ArrivalsHealth() { return s_arrivalHealth; }
const SrcHealth& FlightBoard_DeparturesHealth() { return s_departureHealth; }
