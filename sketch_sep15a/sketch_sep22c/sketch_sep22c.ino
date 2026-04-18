#include <Arduino_GigaDisplay_GFX.h>
#include "Arduino_GigaDisplayTouch.h"
#include "background_image.h"


GigaDisplay_GFX display;
Arduino_GigaDisplayTouch touch;

// Globale Konstanten ***********************************************************************

float freqHz = 1.0f;            // Startwert
const float freqMin = 0.1f;     // 1/10 Hz
const float freqMax = 1.0f;     // 1 Hz
const float freqStep = 0.1f;    // Schrittweite

int strokes = 0;            // Anzahl Hübe
const int strokesMin = 0;
const int strokesMax = 3000;

//Touchbereich für linke Buttons
const int leftPlusX1  = 328;   // Linker Plus: Start-X
const int leftPlusX2  = 408;  // Linker Plus: End-X
const int leftPlusY1  = 63;  
const int leftPlusY2  = 133;

const int leftMinusX1 = 190; // oder ca. 180
const int leftMinusX2 = 270;  // oder ca. 240
const int leftMinusY1 = 63;
const int leftMinusY2 = 133;


// Ventilator ______________________________________________________
const int fanPin = D4;

// === 4 Relais pro Richtung ===
const int upRelays[4]   = { D6, D7, D8, D9 };        // ANPASSEN!
const int downRelays[4] = { D10, D11, D12, D13 };    // ANPASSEN!

int upIndex   = 0;   // 0..3
int downIndex = 0;   // 0..3

// Ablaufzustand
enum Phase { PHASE_IDLE, PHASE_UP, PHASE_DOWN };
Phase phase = PHASE_IDLE;

unsigned long phaseEndsAt = 0;  // Zeitpunkt wann zur nächsten Phase gewechselt wird


// Helper: alles sicher aus
void allRelaysOff() {
  for (int i=0;i<4;i++) { digitalWrite(upRelays[i], LOW); }
  for (int i=0;i<4;i++) { digitalWrite(downRelays[i], LOW); }
}
void setUpRelay(int idx) {
  for (int i=0;i<4;i++) digitalWrite(upRelays[i],   (i==idx)? HIGH:LOW);
  for (int i=0;i<4;i++) digitalWrite(downRelays[i], LOW);
  //Serial.print("UP Relay: ");
  //Serial.println(idx);             // safety
}
void setDownRelay(int idx) {
  for (int i=0;i<4;i++) digitalWrite(downRelays[i], (i==idx)? HIGH:LOW);
  for (int i=0;i<4;i++) digitalWrite(upRelays[i],   LOW);             // safety
  //Serial.print("DOWN Relay: ");
  //Serial.println(idx);
}



// Helper: Halbperiodendauer in ms
unsigned long halfPeriodMs() {
  float f = constrain(freqHz, freqMin, freqMax);
  if (f <= 0.0f) f = 0.1f;               // Failsafe
  return (unsigned long)(500.0f / f);    // 1000/f / 2
}

//Longpress _________________________________________________________________
// Liefert die Schrittweite abhängig vom aktuellen Wert
int stepForStrokes(int v) {
  if (v < 10)   return 1;
  if (v < 200)  return 10;
  if (v < 1000) return 100;
  return 500;
}

// Ein Schritt rauf/runter – sauber an Grenzen clampen
void bumpStrokes(bool inc) {
  if (inc) {
    int step = stepForStrokes(strokes);
    strokes = min(strokes + step, strokesMax);
  } else {
    // Für's Runterzählen Schrittweite an v-1 festmachen, wirkt symmetrischer
    int step = stepForStrokes(max(strokes - 1, 0));
    strokes = max(strokes - step, strokesMin);
  }
}

//_________________________________________________________________________

int doneStrokes = 0;   // bereits ausgeführte Hübe
bool stopRequested = false;


bool testActive = false;
Phase prevPhase = PHASE_IDLE;   // Für Logging nur bei Phasenwechsel

unsigned long lastTouchTime = 0;
unsigned long lastStrokesTouchTime = 0;

void setup() {
  Serial.begin(115200);
  display.begin();
  display.setRotation(2);
  touch.begin();

  // PWM-Lüfter vorbereiten
  pinMode(fanPin, OUTPUT);
  analogWrite(fanPin, 0);   // Lüfter aus

  drawScreen();

  // Relais-Pins
  for (int i=0; i<4; i++) {
  pinMode(upRelays[i], OUTPUT);
  pinMode(downRelays[i], OUTPUT);
  }
  // alles aus
  for (int i=0; i<4; i++) {
    digitalWrite(upRelays[i], LOW);
    digitalWrite(downRelays[i], LOW);
  }

  
}

//Loop************************************************************************************

void loop() {
  GDTpoint_t points[5];
  uint8_t contacts = touch.getTouchPoints(points);
  unsigned long now = millis();

  if (contacts > 0 && (now - lastTouchTime >= 250)) {  // 250 ms debounce
    lastTouchTime = now;

    int x = points[0].x;
    int y = points[0].y;

    // --- Hübe (+/-) ---
    if (x >= leftPlusX1 && x <= leftPlusX2 && y >= leftPlusY1 && y <= leftPlusY2) {
      bumpStrokes(true);     // + abhängig von aktuellem Wert
      updateDisplay();
    }
    else if (x >= leftMinusX1 && x <= leftMinusX2 && y >= leftMinusY1 && y <= leftMinusY2) {
      bumpStrokes(false);    // - abhängig von aktuellem Wert
      updateDisplay();
    }


    // --- Frequenz (+/-) ---
    else if (x >= 338 && x <= 398 && y >= 667 && y <= 727) {
      if (freqHz < freqMax) {
        freqHz += 0.1f;
        freqHz = roundf(freqHz * 10.0f) / 10.0f;
      }
      updateDisplay();
    }
    else if (x >= 200 && x <= 260 && y >= 658 && y <= 718) {
      if (freqHz > freqMin) {
        freqHz -= 0.1f;
        freqHz = roundf(freqHz * 10.0f) / 10.0f;
      }
      updateDisplay();
    }

    // --- Start/Stopp ---
    else if (x >= 50 && x <= 150 && y >= 300 && y <= 835) {
      if (!testActive) {
        // START
        if (strokes > 0) {
          testActive = true;
          stopRequested = false;
          analogWrite(fanPin, 128);   // Luefter 50%
          doneStrokes = 0;

          // Aktuell startest du mit UP:
          phase = PHASE_DOWN;
          setDownRelay(downIndex);
          phaseEndsAt = millis() + halfPeriodMs();

        }
      } else {
        // STOP: immer mit einer abschliessenden UP-Phase beenden
        stopRequested = true;

        // Falls gerade DOWN laeuft, sofort auf UP umschalten
        if (phase == PHASE_DOWN) {
          setUpRelay(upIndex);
          phase = PHASE_UP;
          phaseEndsAt = millis() + halfPeriodMs();
        }
        // Falls bereits UP: einfach diese UP noch fertig laufen lassen.
      }
      updateDisplay();
    }

  }

  // Sequencer
  if (testActive) {
    unsigned long nowMs = millis();  // <— hier definieren!

    // nur bei Phasenende weiterschalten
    if (phase != PHASE_IDLE && (long)(nowMs - phaseEndsAt) >= 0) {

      if (phase == PHASE_UP) {
        // UP-Halbwelle ist zu Ende
        if (stopRequested) {
          // jetzt wirklich anhalten (immer nach einer UP beenden)
          analogWrite(fanPin, 0);
          allRelaysOff();
          phase = PHASE_IDLE;
          testActive = false;
          stopRequested = false;
          updateDisplay();
        } else {
          // normal weiter zu DOWN
          setDownRelay(downIndex);
          downIndex = (downIndex + 1) % 4;
          phase = PHASE_DOWN;
          phaseEndsAt = nowMs + halfPeriodMs();
        }
      }

      else if (phase == PHASE_DOWN) {
        // DOWN-Halbwelle zu Ende -> einen Hub zählen
        doneStrokes++;
        drawStrokesDisplay();

        if (stopRequested) {
          // für sauberes Beenden noch genau eine UP-Phase fahren
          setUpRelay(upIndex);
          phase = PHASE_UP;
          phaseEndsAt = nowMs + halfPeriodMs();
          // upIndex NICHT erhöhen; wir beenden gleich.
        }
        else if (doneStrokes >= strokes) {
          // Auto-Ende: noch genau eine UP-Halbwelle fahren, dann stoppen
          stopRequested = true;          // sorgt dafür, dass nach UP wirklich beendet wird
          setUpRelay(upIndex);           // falls "UP" bei dir physisch hoch ist
          phase = PHASE_UP;
          phaseEndsAt = nowMs + halfPeriodMs();
          // upIndex absichtlich NICHT erhöhen
        } else {
          // normal weiter zu UP
          setUpRelay(upIndex);
          upIndex = (upIndex + 1) % 4;
          phase = PHASE_UP;
          phaseEndsAt = nowMs + halfPeriodMs();
        }
      }
    }
  }
  // --- Serielles Phasen-Logging (nur bei Wechsel) ---
  if (phase != prevPhase) {
    prevPhase = phase;
    if (phase == PHASE_UP) {
      Serial.println("UP");
    } else if (phase == PHASE_DOWN) {
      Serial.println("DOWN");
    } else if (phase == PHASE_IDLE) {
      Serial.println("IDLE");
    }
  }

}

//Display Update*************************************************************************
void updateDisplay() {
  drawTimeDisplay(); //Zeitfunktion
  drawStartButton(); //Startfunktion
  drawBlueOverlay1(); //Blauer Kasten oben rechts
  drawBlueOverlay2(); //Blauer Kasten unten rechts
  drawBlueOverlay3(); //Blauer Kasten oben links
  drawBlueOverlay4(); //Blauer Kasten unten links
  drawStrokesDisplay();   
}

// + und - Symbole links erstellen ************************************************************
void drawButtonWithSymbol(int x, int y, int size, bool isPlus, bool verticalMinus = false) {
  display.setRotation(2);   // feste Rotation
  uint16_t blue  = display.color565(0, 76, 153);
  uint16_t white = 0xFFFF;

  // Blaues Quadrat
  display.fillRect(x, y, size, size, blue);

  // Mittelpunkt
  int cx = x + size / 2;
  int cy = y + size / 2;

  // Strichdicke
  int thick = 6;
  int margin = 20;

  if (isPlus) {
    // Horizontale Linie
    for (int i = -thick/2; i <= thick/2; i++) {
      display.drawFastHLine(x + margin, cy + i, size - 2*margin, white);
    }
    // Vertikale Linie
    for (int i = -thick/2; i <= thick/2; i++) {
      display.drawFastVLine(cx + i, y + margin, size - 2*margin, white);
    }
  } else {
    if (verticalMinus) {
      // Vertikale Linie (gedrehtes Minus)
      for (int i = -thick/2; i <= thick/2; i++) {
        display.drawFastVLine(cx + i, y + margin, size - 2*margin, white);
      }
    } else {
      // Horizontale Linie (klassisches Minus)
      for (int i = -thick/2; i <= thick/2; i++) {
        display.drawFastHLine(x + margin, cy + i, size - 2*margin, white);
      }
    }
  }

  display.setRotation(2);
}

// x=0 (oben) → Plus
void drawBlueOverlay1() { drawButtonWithSymbol(38,  38, 116, true); }   
void drawBlueOverlay2() { drawButtonWithSymbol(179, 38, 116, false,true); }   

// x=400 (unten) → vertikales Minus
void drawBlueOverlay3() { drawButtonWithSymbol(38, 646, 116, true); }  
void drawBlueOverlay4() { drawButtonWithSymbol(179,646, 116, false, true); }  

void drawScreen() {
  display.fillScreen(0x0000);
  display.drawRGBBitmap(0, 0, background_image, background_image_width, background_image_height);

  display.fillRect(0,450, 350, 350, 0x0000); // Schwarzer Hintergrund links oben
  updateDisplay();
}

// Hilfsfunktion: rechtsbündig drucken (Standard-Font: 6 px pro Zeichen)
void drawRightAligned(const char* text, int y, int textSize, int rightEdge, int padding = 20) {
  int textWidth = strlen(text) * 6 * textSize;
  int x = rightEdge - padding - textWidth;
  display.setTextSize(textSize);
  display.setCursor(x, y);
  display.print(text);
}

void drawTimeDisplay() {
  display.setRotation(1);
  display.setTextColor(0xFFFF);

  // Bereich leeren wie bisher
  const int cursorX = 292;
  const int cursorY = 148;
  const int extraTop = 90, extraBottom = 90;
  display.fillRect(cursorX - 2, cursorY - extraTop, 350, 110 + extraTop + extraBottom, 0x0000);

  // Rechte Kante des Screens (abhängig von Rotation!)
  const int rightEdge = 640;   // bei Rotation(1) typ. 800

  // 1) Titel
  drawRightAligned("Frequenz", cursorY - 50, 3, rightEdge);

  // 2) Wert (1 Nachkommastelle)
  String val = String(freqHz, 1);
  drawRightAligned(val.c_str(), cursorY, 6, rightEdge);

  // 3) Einheit
  drawRightAligned("Hz", cursorY + 50, 3, rightEdge);

  display.setRotation(2);
}


//Programmstart ************************************************************
void drawStartButton() {
  display.setRotation(1);

  uint16_t btnColor = display.color565(0, 76, 153);
  int buttonX = 280;
  int buttonY = 360;
  int buttonW = 540;
  int buttonH = 80;

  display.fillRect(buttonX, buttonY, buttonW, buttonH, btnColor);
  display.setTextColor(0xFFFF);
  display.setTextSize(4);
  display.setCursor(buttonX + 60, buttonY + 25);

  if (testActive) {
    display.print("Test Stopp");
  } else {
    display.print("Test Start");
  }

  display.setRotation(2);
}

//Hubanzeige**********************************************************************************
void drawStrokesDisplay() {
  display.setRotation(1);
  display.setTextWrap(false);

  const uint16_t FG = 0xFFFF;  // weiß
  const uint16_t BG = 0x0000;  // schwarz

  // Gesamten Bereich großzügig löschen (breiter + höher als vorher)
  // Passe die Werte bei Bedarf minimal an dein Layout an.
  const int baseX = 195;      // links am Rand (vorher 205)
  const int baseY = 50;       // etwas höher ansetzen, damit alles reinpasst
  const int wipeW = 260;      // Breite
  const int wipeH = 240;      // Höhe
  display.fillRect(baseX, baseY, wipeW, wipeH, BG);

  // Ab hier Text mit Hintergrund zeichnen -> keine Artefakte mehr
  display.setTextColor(FG, BG);

  // 1) Titel SOLL
  display.setTextSize(3);
  display.setCursor(baseX, baseY + 10);
  display.print("Huebe SOLL");

  // 2) Zahl SOLL (groß)
  display.setTextSize(6);
  display.setCursor(baseX, baseY + 60);
  display.print(strokes);

  // 3) Titel IST
  display.setTextSize(3);
  display.setCursor(baseX, baseY + 150);
  display.print("Huebe IST");

  // 4) Zahl IST (groß, aber etwas kleiner als SOLL)
  display.setTextSize(6);
  display.setCursor(baseX, baseY + 190);
  display.print(doneStrokes);

  display.setRotation(2);
}
