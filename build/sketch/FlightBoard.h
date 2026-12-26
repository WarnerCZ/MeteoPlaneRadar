#line 1 "C:\\Users\\Ales\\Documents\\PlatformIO\\Projects\\MeteoPlaneRadar\\MeteoPlaneRadar\\FlightBoard.h"
// =============================================================================
//  MeteoPlaneRadar
//  Official Prague Airport arrivals and departures.
// =============================================================================
#pragma once
#include <Arduino.h>
#include "SrcHealth.h"

#define FLIGHTBOARD_MAX_ROWS 8

struct FlightBoardFlight {
  char time[6];
  char number[12];
  char destination[64];
  char state[64];
  char terminal[8];
  uint16_t color;
};

void FlightBoard_Tick();
uint32_t FlightBoard_Gen();
const FlightBoardFlight* FlightBoard_Arrivals(uint8_t* count);
const FlightBoardFlight* FlightBoard_Departures(uint8_t* count);
const SrcHealth& FlightBoard_ArrivalsHealth();
const SrcHealth& FlightBoard_DeparturesHealth();
