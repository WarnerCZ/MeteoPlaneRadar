// =============================================================================
//  MeteoPlaneRadar
//  Screen: the next arrivals and departures at Prague Airport.
//
//  Two stacked sections support up to eight flights each. Every flight uses
//  one aligned row, with the time, flight number and destination emphasized.
//  At eight rows the final row ends at y=396. The default is five rows.
// =============================================================================
#include "ScreenFlights.h"
#include "FlightBoard.h"
#include "Settings.h"
#include "Layout.h"
#include "Lang.h"
#include "UI.h"
#include "Display_ST7701.h"
#include "Config.h"
#include "PlaneIcon.h"
#include "AAFont.h"
#include <stdio.h>
#include <string.h>

#define FLIGHTS_CX (LCD_WIDTH / 2)
#define ARRIVAL_TITLE_Y 60
#define ARRIVAL_FIRST_Y 80
#define DEPARTURE_TITLE_Y 234
#define DEPARTURE_FIRST_Y 254
#define FLIGHT_ROW_PITCH 18
#define FLIGHT_TIME_X 65
#define FLIGHT_NUMBER_X 130
#define FLIGHT_DESTINATION_X 222
#define FLIGHT_DETAILS_X 336
#define C_ARRIVAL_TITLE 0x7FC0
#define C_DEPARTURE_TITLE 0xFC60
#define FLIGHT_SCROLL_MS 180UL
#define FLIGHT_SCROLL_STEP 2
#define FLIGHT_DETAILS_SIZE 2

static uint32_t s_gen = 0xFFFFFFFF;
static uint32_t s_scrollLast = 0;
static uint32_t s_scrollPhase = 0;
static bool s_scrollEnabled = true;

void ScreenFlights_Enter() {
  s_gen = 0xFFFFFFFF;
  s_scrollLast = 0;
  s_scrollPhase = 0;
  s_scrollEnabled = Settings_FlightsScroll();
}

bool ScreenFlights_Tick() {
  FlightBoard_Tick();
  bool redraw = false;
  if (FlightBoard_Gen() != s_gen) { s_gen = FlightBoard_Gen(); redraw = true; }
  const bool scrollEnabled = Settings_FlightsScroll();
  if (scrollEnabled != s_scrollEnabled) {
    s_scrollEnabled = scrollEnabled;
    redraw = true;
  }
  const uint32_t now = millis();
  if (s_scrollEnabled && now - s_scrollLast >= FLIGHT_SCROLL_MS) {
    s_scrollLast = now;
    s_scrollPhase = (s_scrollPhase + FLIGHT_SCROLL_STEP) & 0x7FFFFFFFU;
    redraw = true;
  }
  if (redraw) return true;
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

static void drawColumn(const char* text, int x, int y, int maxWidth,
                       uint8_t size, uint16_t color) {
  if (!text || maxWidth <= 0) return;
  char line[96];
  snprintf(line, sizeof(line), "%s", text);
  if (Layout_TextW(line, size) > maxWidth) {
    size_t n = strlen(line);
    while (n > 0) {
      line[n] = '.';
      line[n + 1] = '.';
      line[n + 2] = '.';
      line[n + 3] = '\0';
      if (Layout_TextW(line, size) <= maxWidth) break;
      line[--n] = '\0';
    }
    if (n == 0 && Layout_TextW(line, size) > maxWidth) line[0] = '\0';
  }
  gfx->setTextSize(size);
  gfx->setTextColor(color);
  gfx->setCursor(x, y);
  gfx->print(line);
}

static void drawMarqueeColumn(const char* text, int x, int y, int maxWidth,
                              uint16_t color, bool scroll) {
  if (!text || maxWidth <= 0) return;

  gfx->fillRect(x, y - 1, maxWidth, 18, C_BLACK);
  const int textWidth = Layout_TextW(text, FLIGHT_DETAILS_SIZE);
  if (textWidth <= maxWidth) {
    gfx->setTextSize(FLIGHT_DETAILS_SIZE);
    gfx->setTextColor(color);
    gfx->setCursor(x, y);
    gfx->print(text);
    return;
  }

  if (!scroll) {
    drawColumn(text, x, y, maxWidth, FLIGHT_DETAILS_SIZE, color);
    return;
  }

  const int cycle = textWidth + maxWidth + 24;
  const int phase = s_scrollPhase % cycle;
  const int right = x + maxWidth;
  int cursorX = right + 12 - phase;

  gfx->setTextSize(FLIGHT_DETAILS_SIZE);
  gfx->setTextColor(color);
  for (const char* p = text; *p; p++) {
    const char ch = *p;
    const int charWidth = AAText_Enabled()
                          ? AAText_Width((const uint8_t*)&ch, 1, FLIGHT_DETAILS_SIZE)
                          : 6 * FLIGHT_DETAILS_SIZE;
    if (cursorX >= x && cursorX + charWidth <= right) {
      gfx->setCursor(cursorX, y);
      gfx->print(ch);
    }
    cursorX += charWidth;
  }
}

static void drawSectionTitle(const char* title, int titleY, uint16_t titleColor,
                             bool arrival) {
  const int titleWidth = Layout_TextW(title, 2);
  const int iconX = FLIGHTS_CX - titleWidth / 2 - 22;
  if (iconX >= 20) {
    PlaneIcon_Draw(iconX, titleY + 9, arrival ? 225.0f : 45.0f,
                   true, PI_NARROW, titleColor, 0.55f);
  }
  UI_TextCentered(title, titleY, titleColor, 2);
}

static void drawSection(const char* title, const FlightBoardFlight* flights,
                        uint8_t count, const SrcHealth& health,
                        int titleY, int firstY, bool arrival) {
  const uint8_t rows = Settings_FlightsRows();
  const uint16_t headingColor = arrival ? C_ARRIVAL_TITLE : C_DEPARTURE_TITLE;
  drawSectionTitle(title, titleY, headingColor, arrival);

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
    const int y = firstY + i * FLIGHT_ROW_PITCH;
    const int right = FLIGHTS_CX + Layout_ChordHalf(y + 15) - 8;
    char details[96];
    snprintf(details, sizeof(details), "%s%s%s", f.terminal,
             f.terminal[0] && f.state[0] ? " " : "", f.state);
    drawColumn(f.time, FLIGHT_TIME_X, y, FLIGHT_NUMBER_X - FLIGHT_TIME_X - 5,
               2, C_CYAN);
    drawColumn(f.number, FLIGHT_NUMBER_X, y,
               FLIGHT_DESTINATION_X - FLIGHT_NUMBER_X - 8, 2, C_WHITE);
    drawColumn(f.destination, FLIGHT_DESTINATION_X, y,
               FLIGHT_DETAILS_X - FLIGHT_DESTINATION_X - 6, 2, C_WHITE);
    drawMarqueeColumn(details, FLIGHT_DETAILS_X, y + 1,
                      right - FLIGHT_DETAILS_X, f.color,
                      Settings_FlightsScroll());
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
  drawSection(LT("PRILETY", "PŘÍLETY", "ARRIVALS", "PRILETY", "PRÍLETY"),
              a, arrivals, FlightBoard_ArrivalsHealth(),
              ARRIVAL_TITLE_Y, ARRIVAL_FIRST_Y, true);
  drawSection(LT("ODLETY", "ODLETY", "DEPARTURES", "ODLETY", "ODLETY"),
              d, departures, FlightBoard_DeparturesHealth(),
              DEPARTURE_TITLE_Y, DEPARTURE_FIRST_Y, false);
}
