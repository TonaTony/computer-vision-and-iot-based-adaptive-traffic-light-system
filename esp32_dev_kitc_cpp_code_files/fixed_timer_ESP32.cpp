// ESP32 Pin Definitions mapped to Shift Register 1
const int dataPin = 23;  // Connected to SR1 Pin 14 (SER)
const int latchPin = 5;  // Connected to SR1 Pin 12 (RCLK)
const int clockPin = 18; // Connected to SR1 Pin 11 (SRCLK)

// Bitmasks mapped to each LED Pair (Pairs 1 through 10)
const uint16_t PAIR_1  = 0b0000000000000001; // Dec: 1
const uint16_t PAIR_2  = 0b0000000000000010; // Dec: 2
const uint16_t PAIR_3  = 0b0000000000000100; // Dec: 4
const uint16_t PAIR_4  = 0b0000000000001000; // Dec: 8
const uint16_t PAIR_5  = 0b0000000000010000; // Dec: 16
const uint16_t PAIR_6  = 0b0000000000100000; // Dec: 32
const uint16_t PAIR_7  = 0b0000000001000000; // Dec: 64
const uint16_t PAIR_8  = 0b0000000010000000; // Dec: 128
const uint16_t PAIR_9  = 0b0000000100000000; // Dec: 256
const uint16_t PAIR_10 = 0b0000001000000000; // Dec: 512

void setup() {
  // Configure ESP32 GPIOs as outputs
  pinMode(dataPin, OUTPUT);
  pinMode(latchPin, OUTPUT);
  pinMode(clockPin, OUTPUT);
  
  // Clear the registers on startup (all LEDs OFF)
  updateShiftRegisters(0);

  delay(10000); 
}

void loop() {
  // ---------------------------------------------------------
  // PHASE 1: 25 Seconds
  // ON: Pairs 1, 5, 8, 9
  // OFF: Pairs 2, 3, 4, 6, 7, 10
  // ---------------------------------------------------------
  uint16_t phase1_state = PAIR_1 | PAIR_5 | PAIR_8 | PAIR_9;
  updateShiftRegisters(phase1_state);
  delay(25000);

  // ---------------------------------------------------------
  // BUFFER 1: 5 Seconds (Blinking Phase)
  // ON: Pairs 5, 8, 9
  // BLINK: Pair 3
  // ---------------------------------------------------------
  uint16_t buffer1_base = PAIR_5 | PAIR_8 | PAIR_9;
  
  // Loop 5 times (5 cycles of 1 second = 5 seconds)
  for(int i = 0; i < 5; i++) { 
    updateShiftRegisters(buffer1_base | PAIR_3); // Turn Pair 3 ON
    delay(500);
    updateShiftRegisters(buffer1_base);          // Turn Pair 3 OFF
    delay(500);
  }

  // ---------------------------------------------------------
  // PHASE 2: 25 Seconds
  // ON: Pairs 2, 4, 7, 10
  // OFF: Pairs 1, 3, 5, 6, 8, 9
  // ---------------------------------------------------------
  uint16_t phase2_state = PAIR_2 | PAIR_4 | PAIR_7 | PAIR_10;
  updateShiftRegisters(phase2_state);
  delay(25000);

  // ---------------------------------------------------------
  // BUFFER 2: 5 Seconds (Blinking Phase)
  // ON: Pairs 2, 7, 10
  // BLINK: Pair 6
  // ---------------------------------------------------------
  uint16_t buffer2_base = PAIR_2 | PAIR_7 | PAIR_10;
  
  // Loop 5 times (5 cycles of 1 second = 5 seconds)
  for(int i = 0; i < 5; i++) {
    updateShiftRegisters(buffer2_base | PAIR_6); // Turn Pair 6 ON
    delay(500);
    updateShiftRegisters(buffer2_base);          // Turn Pair 6 OFF
    delay(500);
  }
}

// ---------------------------------------------------------
// Helper Function: Push 16 bits to daisy-chained registers
// ---------------------------------------------------------
void updateShiftRegisters(uint16_t leds) {
  // Split the 16-bit payload into two 8-bit bytes
  byte sr1_data = leds & 0xFF;         // Bottom 8 bits (Pairs 1-8)
  byte sr2_data = (leds >> 8) & 0xFF;  // Top 8 bits (Pairs 9-10)

  // Ground the latch pin so LEDs don't flicker while we send data
  digitalWrite(latchPin, LOW);

  // Shift out data for SR2 first (it flows through SR1 to get to SR2)
  shiftOut(dataPin, clockPin, MSBFIRST, sr2_data);
  
  // Shift out data for SR1
  shiftOut(dataPin, clockPin, MSBFIRST, sr1_data);

  // Pulse the latch pin high to push the new data to the output pins
  digitalWrite(latchPin, HIGH);
}
