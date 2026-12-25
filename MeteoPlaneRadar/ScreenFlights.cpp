// =============================================================================
//  MeteoPlaneRadar
//  Screen: the next arrivals and departures at Prague Airport.
//
//  Two stacked sections support up to eight flights each. Every flight uses
//  two compact text lines; at eight rows the last status line ends at y=399,
//  above the display footer. The default is five rows per section.
// =============================================================================
#include "ScreenFlights.h"
#include "FlightBoard.h"
#include "Settings.h"
#include "Layout.h"
#include "Lang.h"
#include "UI.h"
#include "Display_ST7701.h"
#include "Config.h"
#include <stdio.h>
#include <string.h>

#define FLIGHTS_CX (LCD_WIDTH / 2)
#define ARRIVAL_TITLE_Y 60
#define ARRIVAL_FIRST_Y 80
#define DEPARTURE_TITLE_Y 234
#define DEPARTURE_FIRST_Y 254
#define FLIGHT_ROW_PITCH 18

static uint32_t s_gen = 0xFFFFFFFF;

void ScreenFlights_Enter() { s_gen = 0xFFFFFFFF; }

bool ScreenFlights_Tick() {
  FlightBoard_Tick();
  if (FlightBoard_Gen() != s_gen) { s_gen = FlightBoard_Gen(); return true; }
  return UI_StatusLineChanged();
}

static void drawFit(const char* text, int y, uint16_t color) {
  char line[160];
  snprintf(line, sizeof(line), "%s", text ? text : "");
  const int half = Layout_ChordHalf(y + 8);
  const int maxWidth = half * 2 - 20;
  if (maxWidth <= 0) return;
  if (Layout_TextW(line, 1) > maxWidth) {
    size_t n = strlen(line);
    while (n > 0) {
      line[--n] = '\0';
      while (n > 0 && line[n - 1] == ' ') line[--n] = '\0';
      if (n + 4 < sizeof(line)) {
        line[n] = '.';
        line[n + 1] = '.';
        line[n + 2] = '.';
        line[n + 3] = '\0';
        if (Layout_TextW(line, 1) <= maxWidth) break;
      }
    }
  }
  UI_TextCentered(line, y, color, 1);
}

static void drawSection(const char* title, const FlightBoardFlight* flights,
                        uint8_t count, const SrcHealth& health,
                        int titleY, int firstY) {
  const uint8_t rows = Settings_FlightsRows();
  const uint16_t headingColor = health.down() ? C_ORANGE : C_WHITE;
  UI_TextCentered(title, titleY, headingColor, 2);

  if (count == 0) {
    if (health.down()) {
      char retry[48];
      UI_RetryText(health, retry, sizeof(retry));
      drawFit(T(S_SRC_DOWN), firstY + 2, C_ORANGE);
      drawFit(retry, firstY + 12, C_GRAY);
    } else if (health.everOk) {
      drawFit(LT("Zadne lety", "Žádné lety", "No flights", "Ziadne lety", "Žiadne lety"),
              firstY + 6, C_GRAY);
    } else {
      drawFit(T(S_LOADING), firstY + 6, C_YELLOW);
    }
    return;
  }

  const uint8_t n = count < rows ? count : rows;
  for (uint8_t i = 0; i < n; i++) {
    const FlightBoardFlight& f = flights[i];
    char primary[144];
    char secondary[96];
    snprintf(primary, sizeof(primary), "%s   %s   %s", f.time, f.number, f.destination);
    snprintf(secondary, sizeof(secondary), "%s%s%s", f.terminal,
             f.terminal[0] && f.state[0] ? "  " : "", f.state);
    const int y = firstY + i * FLIGHT_ROW_PITCH;
    drawFit(primary, y, C_WHITE);
    drawFit(secondary, y + 9, f.color);
  }
}

void ScreenFlights_Draw() {
  gfx->fillScreen(C_BLACK);
  Layout_Begin();
  Layout_ReserveBand(LY_DOTS - 6, 12);
  Layout_ReserveBand(LY_STATUS - 3, 22);
  UI_DrawStatusLine(LY_STATUS);

  uint8_t arrivals = 0, departures = 0;
  const FlightBoardFlight* a = FlightBoard_Arrivals(&arrivals);
  const FlightBoardFlight* d = FlightBoard_Departures(&departures);
  drawSection(LT("PRILETY", "Přílety", "Arrivals", "PRILETY", "Prílety"),
              a, arrivals, FlightBoard_ArrivalsHealth(),
              ARRIVAL_TITLE_Y, ARRIVAL_FIRST_Y);
  drawSection(LT("ODLETY", "Odlety", "Departures", "ODLETY", "Odlety"),
              d, departures, FlightBoard_DeparturesHealth(),
              DEPARTURE_TITLE_Y, DEPARTURE_FIRST_Y);
}
