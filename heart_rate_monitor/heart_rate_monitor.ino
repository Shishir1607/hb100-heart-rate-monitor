#include <WiFi.h>
#include <WebServer.h>
#include <arduinoFFT.h>

// --- (1) WI-FI CREDENTIALS ---
const char* ssid = "YOUR_WIFI_NAME";
const char* password = "YOUR_WIFI_PASSWORD";

WebServer server(80);

const int ANALOG_PIN = 34; // Pin for the sensor
const long SAMPLE_RATE_MS = 10; // 10ms = 100 Hz sampling rate
const double SAMPLING_FREQUENCY = 100.0; // Must match the rate above

// FFT: Number of samples. Must be a power of 2.
// 512 samples at 100 Hz = 5.12 seconds of data
const int SAMPLES = 512; 

// Arrays to hold the FFT data
double vReal[SAMPLES]; // Stores the real part (our signal)
double vImag[SAMPLES]; // Stores the imaginary part (set to 0)
int sampleCounter = 0;

// Create an FFT object
ArduinoFFT<double> FFT = ArduinoFFT<double>(vReal, vImag, SAMPLES, SAMPLING_FREQUENCY);

// --- (3) HR CALCULATION & TUNING ---
// We will look for a heart rate in this valid range:
const double MIN_HR_BPM = 60.0;
const double MAX_HR_BPM = 120.0;

// CRITICAL FIX 1: Raise threshold to ignore wall noise
// This value is the "energy" in the FFT bin.
// If no real pulse is detected, the magnitude will be low.
const double MIN_PEAK_MAGNITUDE = 150.0; 

// CRITICAL FIX 2: Validation Gate tolerance
// We will reject any new BPM that is more than 30% different
// from the last stable reading.
const double VALIDATION_TOLERANCE = 0.30; // 30%

volatile int heartRateBPM = 0; // The final, stable BPM

// --- Timing ---
unsigned long lastSampleTime = 0;
unsigned long windowStartTime = 0; // when the first sample of a block was taken

// --- (4) WEB PAGE (HTML/CSS/JavaScript - Unchanged) ---
String SendHTML() {
  String ptr = "<!DOCTYPE html> <html>\n";
  ptr += "<head><meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0, user-scalable=no\">\n";
  ptr += "<title>ESP32 Heart Rate Monitor</title>\n";
  ptr += "<style>html{font-family: 'Arial', sans-serif; display: inline-block; text-align: center;}\n";
  ptr += "body{background-color: #1E1E1E; color: #E0E0E0; margin-top: 50px;}\n";
  ptr += "h1{color: #00BCD4;}\n";
  ptr += ".card{background: #2A2A2A; padding: 20px; border-radius: 12px; box-shadow: 0 4px 8px rgba(0,0,0,0.3); display: inline-block; margin: 20px;}\n";
  ptr += ".bpm-value{font-size: 10rem; font-weight: bold; color: #FFFFFF;}\n";
  ptr += ".bpm-label{font-size: 1.5rem; color: #00BCD4; margin-top: -10px;}\n";
  ptr += "</style>\n";
  ptr += "</head>\n";
  ptr += "<body>\n";
  ptr += "<h1>ESP32 RADAR HEART RATE MONITOR</h1>\n";
  ptr += "<div class=\"card\">\n";
  ptr += "<div class=\"bpm-value\"><span id=\"bpm\">--</span></div>\n";
  ptr += "<div class=\"bpm-label\">BPM (FFT Averaged)</div>\n";
  ptr += "</div>\n";
  ptr += "<script>\n";
  ptr += "setInterval(function() { getData(); }, 2000); \n";
  ptr += "function getData() {\n";
  ptr += "  var xhttp = new XMLHttpRequest();\n";
  ptr += "  xhttp.onreadystatechange = function() {\n";
  ptr += "    if (this.readyState == 4 && this.status == 200) {\n";
  ptr += "      document.getElementById(\"bpm\").innerHTML = this.responseText;\n";
  ptr += "    }\n";
  ptr += "  };\n";
  ptr += "  xhttp.open(\"GET\", \"/heartrate\", true);\n";
  ptr += "  xhttp.send();\n";
  ptr += "}\n";
  ptr += "</script>\n";
  ptr += "</body>\n";
  ptr += "</html>\n";
  return ptr;
}

// --- (5) SERVER HANDLERS (Unchanged) ---
void handleRoot() {
  server.send(200, "text/html", SendHTML()); 
}

void handleHeartRate() {
  server.send(200, "text/plain", String(heartRateBPM)); 
}

// --- (6) SETUP ---
void setup() {
  Serial.begin(115200); 
  
  // --- (Wi-Fi Connection Logic) ---
  Serial.print("Connecting to ");
  Serial.println(ssid);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected.");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());

  server.on("/", handleRoot);
  server.on("/heartrate", handleHeartRate);
  server.begin();
  Serial.println("HTTP server started");
}


// --- (7) MAIN LOOP with FFT & VALIDATION LOGIC ---
void loop() {
  server.handleClient(); // Run the web server

  // Check if it's time to take a new sample
  if (millis() - lastSampleTime >= SAMPLE_RATE_MS) {
    lastSampleTime = millis();

    // 1. COLLECT SAMPLES
    if (sampleCounter < SAMPLES) {
      if (sampleCounter == 0) windowStartTime = lastSampleTime;
      vReal[sampleCounter] = (double)analogRead(ANALOG_PIN);
      vImag[sampleCounter] = 0.0;
      sampleCounter++;
    } 
    
    // 2. PROCESS FFT (When buffer is full)
    else {
      // The loop can run late, so measure the real sampling rate of this block.
      // (lastSampleTime is now one interval after the final sample.)
      double actualRate = (SAMPLES - 1) * 1000.0 /
                          (lastSampleTime - SAMPLE_RATE_MS - windowStartTime);

      // Remove the DC offset so it does not leak into the low bins.
      double mean = 0;
      for (int i = 0; i < SAMPLES; i++) mean += vReal[i];
      mean /= SAMPLES;
      for (int i = 0; i < SAMPLES; i++) vReal[i] -= mean;

      FFT.windowing(FFT_WIN_TYP_HAMMING, FFT_FORWARD);
      FFT.compute(FFT_FORWARD);
      FFT.complexToMagnitude();

      // 3. FIND PEAK FREQUENCY IN VALID RANGE
      double peakMagnitude = 0;
      int peakBin = 0;

      int minBin = (int)((MIN_HR_BPM / 60.0) * SAMPLES / actualRate);
      int maxBin = (int)((MAX_HR_BPM / 60.0) * SAMPLES / actualRate + 0.5);

      for (int i = minBin; i <= maxBin; i++) {
        if (vReal[i] > peakMagnitude) {
          peakMagnitude = vReal[i];
          peakBin = i;
        }
      }

      // Fit a parabola through the peak and its neighbours to place
      // the frequency between bins.
      double offset = 0;
      if (peakBin > 0) {
        double left = vReal[peakBin - 1];
        double right = vReal[peakBin + 1];
        double curve = left - 2 * peakMagnitude + right;
        if (curve < 0) offset = constrain(0.5 * (left - right) / curve, -0.5, 0.5);
      }
      double peakFrequency = (peakBin + offset) * actualRate / SAMPLES;

      // 4. VALIDATE AND UPDATE BPM
      
      // Check 1: Is this a real signal, not just wall noise?
      if (peakMagnitude > MIN_PEAK_MAGNITUDE) { 
        int newBPM = (int)(peakFrequency * 60.0 + 0.5);
        
        // Check 2: Is this a reasonable value, or a harmonic?
        // (We allow the first beat to set the initial value)
        if (abs(newBPM - heartRateBPM) < (heartRateBPM * VALIDATION_TOLERANCE) || heartRateBPM == 0) {
          // This is a VALID beat. Update the BPM.
          heartRateBPM = newBPM;
        }
        // else: The value was unreasonable (e.g., 117 vs 70), 
        // so we IGNORE it and keep the old, stable heartRateBPM.
        
      } else {
        // Signal magnitude is too low (just noise, e.g., facing a wall).
        heartRateBPM = 0; 
      }

      // Reset sample counter to start collecting data again
      sampleCounter = 0;
    }
  }
}