#include <ArduinoJson.h>

// ESP32 Pin Definitions mapped to Shift Register 1
const int dataPin = 23;  
const int latchPin = 5;  
const int clockPin = 18; 

// Bitmasks for LED Pairs (1 to 10)
const uint16_t PAIR_1  = 0b0000000000000001; 
const uint16_t PAIR_2  = 0b0000000000000010; 
const uint16_t PAIR_3  = 0b0000000000000100; 
const uint16_t PAIR_4  = 0b0000000000001000; 
const uint16_t PAIR_5  = 0b0000000000010000; 
const uint16_t PAIR_6  = 0b0000000000100000; 
const uint16_t PAIR_7  = 0b0000000001000000; 
const uint16_t PAIR_8  = 0b0000000010000000; 
const uint16_t PAIR_9  = 0b0000000100000000; 
const uint16_t PAIR_10 = 0b0000001000000000; 

// Timing and State Tracking
unsigned long previousPhaseMillis = 0;
int currentPhase = 1; 

// ACTIVE Cycle Durations (What the lights are currently using)
// 5s added to account for 5s in setup for safety
unsigned long activePhase1Duration = 30000; 
unsigned long activeBuffer1Duration = 5000; 
unsigned long activePhase2Duration = 25000;
unsigned long activeBuffer2Duration = 5000; 

// PRELOADED Cycle Durations (Stored in background from JSON)
unsigned long nextPhase1Duration = 25000;
unsigned long nextBuffer1Duration = 5000;   
unsigned long nextPhase2Duration = 25000;
unsigned long nextBuffer2Duration = 5000;   
bool hasNewPayload = false; 

void setup() {
  Serial.begin(115200);
  
  pinMode(dataPin, OUTPUT);
  pinMode(latchPin, OUTPUT);
  pinMode(clockPin, OUTPUT);
  
  updateShiftRegisters(0); // Start with all LEDs OFF and start safety 5s
  for(int i = 0; i < 5; i++) { 
    updateShiftRegisters(PAIR_3 | PAIR_6); // Turn Pair 3 & 6 ON
    delay(500);
    updateShiftRegisters(0);          // Turn Pair 3 & 6 OFF
    delay(500);
  }
  Serial.println("System Booted. Starting STANDARD 60s Cycle...");
}

void loop() {
  unsigned long currentMillis = millis();

  // 1. NON-BLOCKING LISTENER: Preload incoming data in the background
  if (Serial.available() > 0) {
    String incomingData = Serial.readStringUntil('\n');
    processEdgeCommand(incomingData);
  }
  
  // 2. STATE MACHINE: Traffic Light Cycle
  switch (currentPhase) {
    
    case 1: // PHASE 1
      if (currentMillis - previousPhaseMillis >= activePhase1Duration) {
        currentPhase = 2; 
        previousPhaseMillis = currentMillis;
      } else {
       // ON: Pairs 1, 5, 8, 9
       // OFF: Pairs 2, 3, 4, 6, 7, 10
        updateShiftRegisters(PAIR_1 | PAIR_5 | PAIR_8 | PAIR_9);
      }
      break;

    case 2: // BUFFER 1 (Pair 3 Blinks)
      // Using the new dynamic activeBuffer1Duration
      if (currentMillis - previousPhaseMillis >= activeBuffer1Duration) {
        currentPhase = 3; 
        previousPhaseMillis = currentMillis;
      } else {
        // ON: Pairs 5, 8, 9
        uint16_t baseState = PAIR_5 | PAIR_8 | PAIR_9;
        if ((currentMillis / 500) % 2 == 0) {
          updateShiftRegisters(baseState | PAIR_3); 
        } else {
          updateShiftRegisters(baseState);
        }
      }
      break;

    case 3: // PHASE 2
      if (currentMillis - previousPhaseMillis >= activePhase2Duration) {
        currentPhase = 4; 
        previousPhaseMillis = currentMillis;
      } else {
        // ON: Pairs 2, 4, 7, 10
        // OFF: Pairs 1, 3, 5, 6, 8, 9
        updateShiftRegisters(PAIR_2 | PAIR_4 | PAIR_7 | PAIR_10);
      }
      break;

    case 4: // BUFFER 2 (Pair 6 Blinks)
      // Using the new dynamic activeBuffer2Duration
      if (currentMillis - previousPhaseMillis >= activeBuffer2Duration) {
        
        // --- CYCLE COMPLETE: APPLY PRELOADED DATA OR REVERT TO STANDARD ---
        if (hasNewPayload) {
          activePhase1Duration = nextPhase1Duration;
          activeBuffer1Duration = nextBuffer1Duration;
          activePhase2Duration = nextPhase2Duration;
          activeBuffer2Duration = nextBuffer2Duration;
          
          hasNewPayload = false; // Reset the flag so it requires a fresh payload next time
          Serial.println("Cycle Complete. Applying Preloaded ADAPTIVE Timings & Buffers.");
        } else {
          // If no payload was received during the last cycle, revert to safety default
          activePhase1Duration = 25000;
          activeBuffer1Duration = 5000;
          activePhase2Duration = 25000;
          activeBuffer2Duration = 5000;
          Serial.println("Cycle Complete. Defaulting to STANDARD Timings & Buffers.");
        }

        // Restart loop
        currentPhase = 1; 
        previousPhaseMillis = currentMillis;
        
      } else {
        // ON: Pairs 2, 7, 10
        uint16_t baseState = PAIR_2 | PAIR_7 | PAIR_10;
        if ((currentMillis / 500) % 2 == 0) {
          updateShiftRegisters(baseState | PAIR_6);
        } else {
          updateShiftRegisters(baseState);
        }
      }
      break;
  }
}

// ---------------------------------------------------------
// Edge Compute Parser: Reads JSON and preloads next cycle
// ---------------------------------------------------------
void processEdgeCommand(String payload) {
  StaticJsonDocument<200> doc;
  DeserializationError error = deserializeJson(doc, payload);

  if (error) {
    Serial.print("Failed to parse JSON: ");
    Serial.println(error.c_str());
    return;
  }

  // Preload the next cycle durations safely in the background
  if (doc.containsKey("p1")) nextPhase1Duration = doc["p1"];
  if (doc.containsKey("buffer1")) nextBuffer1Duration = doc["buffer1"];
  if (doc.containsKey("p2")) nextPhase2Duration = doc["p2"];
  if (doc.containsKey("buffer2")) nextBuffer2Duration = doc["buffer2"];
  
  hasNewPayload = true; // Flag that a payload is ready for the upcoming cycle

  Serial.print("Payload Preloaded in Background (P1: ");
  Serial.print(nextPhase1Duration);
  Serial.print("ms [B1: ");
  Serial.print(nextBuffer1Duration);
  Serial.print("ms], P2: ");
  Serial.print(nextPhase2Duration);
  Serial.print("ms [B2: ");
  Serial.print(nextBuffer2Duration);
  Serial.println("ms]). Waiting for cycle completion...");
}

// ---------------------------------------------------------
// Helper Function: Push 16 bits to daisy-chained registers
// ---------------------------------------------------------
void updateShiftRegisters(uint16_t leds) {
  byte sr1_data = leds & 0xFF;         
  byte sr2_data = (leds >> 8) & 0xFF;  

  digitalWrite(latchPin, LOW);
  shiftOut(dataPin, clockPin, MSBFIRST, sr2_data);
  shiftOut(dataPin, clockPin, MSBFIRST, sr1_data);
  digitalWrite(latchPin, HIGH);
}