
/*
 * מערכת חדר כושר חכמה - ESP32 Server with WebSocket
 * קובץ ראשי משולב - gym_system.ino
 */

#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <ArduinoJson.h>
#include <Adafruit_Fingerprint.h>

// הגדרות WiFi
const char* ssid = "301-10 9274";
const char* password = "99|4S70t";

WebServer server(80);
WebSocketsServer webSocket = WebSocketsServer(81); // WebSocket על פורט 81

// הגדרות חיישני טביעת אצבע
#define NUM_FINGERS 2
Adafruit_Fingerprint* allFingers[NUM_FINGERS];

HardwareSerial mySerial1(1);
HardwareSerial mySerial2(2);

Adafruit_Fingerprint entryFinger(&mySerial1);
Adafruit_Fingerprint device1Finger(&mySerial2);

// פינים - חיישני לחץ (עבור 3 מכשירים)
const int pressurePins[3] = {2, 34, 14};

// פינים - נורות LED RGB (3 מכשירים x 3 צבעים: R, G, B)
const int deviceLeds[3][3] = {
  {25, 26, 27},   // מכשיר 1
  {12, 13, 15},   // מכשיר 2
  {32, 33, 4}     // מכשיר 3
};

// מבני נתונים
struct WorkoutProgram {
  int length;
  int devices[10];
};

struct UserData {
  bool active;
  int currentDevice;
  int currentStep;
  WorkoutProgram program;
  int color[3];
};

// משתנים גלובליים
UserData users[50];
int currentUserId = -1;
bool isManagerMode = false;

enum SystemMode {
  MODE_IDLE,
  MODE_REGISTER,
  MODE_LOGIN,
  MODE_WORKOUT,
  MODE_MANAGER
};
SystemMode systemMode = MODE_IDLE;

enum EnrollState {
  IDLE_ENROLL,
  WAITING_FOR_FINGER_1_SCAN,
  TAKING_FINGER_1_SCAN,
  WAITING_FOR_FINGER_REMOVAL,
  WAITING_FOR_FINGER_2_SCAN,
  TAKING_FINGER_2_SCAN,
  CREATING_MODEL,
  STORING_MODEL,
  DONE_ENROLL,
  FAILED_ENROLL
};
EnrollState enrollState = IDLE_ENROLL;
int enrollId = -1;
int currentEnrollSensorIndex = 0;

void processEntryAuthentication();
bool checkDeviceFingerprint(int deviceIndex, int userId);

// פונקציה לשליחת הודעות ל-WebSocket
void sendWebSocketMessage(String type, String message, String level = "info");

// פונקציה לשליחת עדכון סטטוס מלא
//void sendStatusUpdate();

// === WebSocket Functions ===
void webSocketEvent(uint8_t num, WStype_t type, uint8_t * payload, size_t length) {
  switch(type) {
    case WStype_DISCONNECTED:
      ::Serial.printf("[WebSocket] Client #%u disconnected\n", num);
      break;
    case WStype_CONNECTED:
      {
        IPAddress ip = webSocket.remoteIP(num);
        ::Serial.printf("[WebSocket] Client #%u connected from %d.%d.%d.%d\n", num, ip[0], ip[1], ip[2], ip[3]);
        
        // שלח הודעת ברוכים הבאים
        sendWebSocketMessage("system", "WebSocket connection established", "info");
      }
      break;
    case WStype_TEXT:
      ::Serial.printf("[WebSocket] Received from client #%u: %s\n", num, payload);
      break;
    default:
      break;
  }
}


// Custom Serial class for WebSocket logging
class WebSocketSerial : public Print {
public:
  void begin(long baud) {
    ::Serial.begin(baud);
  }
  
  size_t write(uint8_t c) override {
    static String buffer = "";
    
    if (c == '\n') {
      // שלח את השורה ל-WebSocket
      if (buffer.length() > 0) {
        sendWebSocketMessage("console", buffer, "info");
        buffer = "";
      }
    } else if (c != '\r') {
      buffer += (char)c;
    }
    
    // שלח גם ל-Serial הרגיל
    return ::Serial.write(c);
  }
  
  size_t write(const uint8_t *buffer, size_t size) override {
    size_t result = 0;
    for (size_t i = 0; i < size; i++) {
      result += write(buffer[i]);
    }
    return result;
  }
  
  // overload for const char*
  size_t write(const char *str) {
    return write((const uint8_t*)str, strlen(str));
  }
  
  // הוסף כל הפונקציות החסרות מ-Print
  size_t print(const String &s) {
    return write((const uint8_t*)s.c_str(), s.length());
  }
  
  size_t print(const char str[]) {
    return write((const uint8_t*)str, strlen(str));
  }
  
  size_t print(char c) {
    return write((uint8_t)c);
  }
  
  size_t print(unsigned char b, int base = DEC) {
    return print((unsigned long) b, base);
  }
  
  size_t print(int n, int base = DEC) {
    return print((long) n, base);
  }
  
  size_t print(unsigned int n, int base = DEC) {
    return print((unsigned long) n, base);
  }
  
  size_t print(long n, int base = DEC) {
    if (base == 0) {
      return write((uint8_t)n);
    } else if (base == 10) {
      if (n < 0) {
        int t = print('-');
        n = -n;
        return printNumber(n, 10) + t;
      }
      return printNumber(n, 10);
    } else {
      return printNumber(n, base);
    }
  }
  
  size_t print(unsigned long n, int base = DEC) {
    if (base == 0) return write((uint8_t)n);
    else return printNumber(n, base);
  }
  
  // הוסף תמיכה ב-IPAddress
  size_t print(const IPAddress& ip) {
    size_t n = 0;
    for (int i = 0; i < 4; i++) {
      n += print(ip[i], DEC);
      if (i != 3) n += print('.');
    }
    return n;
  }
  
  size_t println(void) {
    return write((const uint8_t*)"\r\n", 2);
  }
  
  size_t println(const String &s) {
    size_t n = print(s);
    n += println();
    return n;
  }
  
  size_t println(const char c[]) {
    size_t n = print(c);
    n += println();
    return n;
  }
  
  size_t println(char c) {
    size_t n = print(c);
    n += println();
    return n;
  }
  
  size_t println(unsigned char b, int base = DEC) {
    size_t n = print(b, base);
    n += println();
    return n;
  }
  
  size_t println(int num, int base = DEC) {
    size_t n = print(num, base);
    n += println();
    return n;
  }
  
  size_t println(unsigned int num, int base = DEC) {
    size_t n = print(num, base);
    n += println();
    return n;
  }
  
  size_t println(long num, int base = DEC) {
    size_t n = print(num, base);
    n += println();
    return n;
  }
  
  size_t println(unsigned long num, int base = DEC) {
    size_t n = print(num, base);
    n += println();
    return n;
  }
  
  // הוסף תמיכה ב-IPAddress ל-println
  size_t println(const IPAddress& ip) {
    size_t n = print(ip);
    n += println();
    return n;
  }
  
  // פונקציות עזר
  size_t printf(const char* format, ...) {
    char buffer[256];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    return print(buffer);
  }
  
private:
  size_t printNumber(unsigned long n, uint8_t base) {
    char buf[8 * sizeof(long) + 1]; // Assumes 8-bit chars plus zero byte.
    char *str = &buf[sizeof(buf) - 1];
    
    *str = '\0';
    
    // prevent crash if called with base == 1
    if (base < 2) base = 10;
    
    do {
      char c = n % base;
      n /= base;
      
      *--str = c < 10 ? c + '0' : c + 'A' - 10;
    } while(n);
    
    return write((const uint8_t*)str, strlen(str));
  }
};

WebSocketSerial WSSerial;

// מאקרו להחלפת Serial ב-WSSerial
#define Serial WSSerial

// מערך צבעים מוגדרים מראש (20 צבעים שונים וברורים)
const int predefinedColors[20][3] = {
  {255, 0, 0},     // אדום
  {0, 255, 0},     // ירוק
  {0, 0, 255},     // כחול
  {255, 255, 0},   // צהוב
  {255, 0, 255},   // מגנטה
  {0, 255, 255},   // ציאן
  {255, 165, 0},   // כתום
  {128, 0, 128},   // סגול
  {255, 192, 203}, // ורוד
  {0, 128, 0},     // ירוק כהה
  {255, 20, 147},  // ורוד עמוק
  {30, 144, 255},  // כחול דודגר
  {255, 215, 0},   // זהב
  {220, 20, 60},   // אדום כהה
  {0, 206, 209},   // טורקיז כהה
  {255, 140, 0},   // כתום כהה
  {186, 85, 211},  // סגול בינוני
  {124, 252, 0},   // ירוק דשא
  {255, 105, 180}, // ורוד חם
  {70, 130, 180}   // כחול פלדה
};

bool colorUsed[20] = {false}; // מעקב אחר צבעים בשימוש

// פונקציה לקבלת צבע ייחודי למשתמש חדש
void assignUniqueColor(int userId) {
  // חיפוש צבע פנוי
  for (int i = 0; i < 20; i++) {
    if (!colorUsed[i]) {
      users[userId].color[0] = predefinedColors[i][0];
      users[userId].color[1] = predefinedColors[i][1];
      users[userId].color[2] = predefinedColors[i][2];
      colorUsed[i] = true;
      
      Serial.print("משתמש ID ");
      Serial.print(userId);
      Serial.print(" קיבל צבע #");
      Serial.print(i + 1);
      Serial.print(" - RGB(");
      Serial.print(users[userId].color[0]);
      Serial.print(",");
      Serial.print(users[userId].color[1]);
      Serial.print(",");
      Serial.print(users[userId].color[2]);
      Serial.println(")");
      return;
    }
  }
  
  // אם כל הצבעים תפוסים, השתמש באדום ברירת מחדל
  Serial.println("אזהרה: כל הצבעים תפוסים, משתמש בצבע ברירת מחדל");
  users[userId].color[0] = 255;
  users[userId].color[1] = 0;
  users[userId].color[2] = 0;
}

// פונקציה לשחרור צבע כשמשתמש נמחק
void releaseUserColor(int userId) {
  if (!users[userId].active) return;
  
  // מצא איזה צבע המשתמש השתמש ושחרר אותו
  for (int i = 0; i < 20; i++) {
    if (users[userId].color[0] == predefinedColors[i][0] &&
        users[userId].color[1] == predefinedColors[i][1] &&
        users[userId].color[2] == predefinedColors[i][2]) {
      colorUsed[i] = false;
      Serial.print("שוחרר צבע #");
      Serial.print(i + 1);
      Serial.print(" של משתמש ID ");
      Serial.println(userId);
      break;
    }
  }
}

#define PRESSURE_THRESHOLD 500

// --- פונקציות אתחול ---
void setup() {
  // שימוש ב-Serial הרגיל לאתחול
  ::Serial.begin(115200);
  delay(1000);
  
  ::Serial.println("מתחילים הגדרות מערכת חדר הכושר...");
  
  initFingerprints();
  initLEDs();
  initPressurePins();
  initUsers();
  connectToWiFi();
  setupWebServer();
  setupWebSocket();
  
  ::Serial.println("המערכת מוכנה לשימוש!");
  
  // אתחל את ה-WebSocket Serial
  Serial.begin(115200);
  
  // עכשיו נעבור ל-WebSocket Serial
  sendWebSocketMessage("system", "מערכת חדר הכושר אותחלה בהצלחה", "success");
}

void loop() {
  server.handleClient();
  webSocket.loop();
  
  static unsigned long lastStatusUpdate = 0;
  if (millis() - lastStatusUpdate > 1000) { // עדכון סטטוס כל שנייה
    sendStatusUpdate();
    lastStatusUpdate = millis();
  }
  
  switch (systemMode) {
    case MODE_IDLE:
      break;
    case MODE_REGISTER:
      processEnroll();
      break;
    case MODE_LOGIN:
      processEntryAuthentication();
      break;
    case MODE_WORKOUT:
      processWorkout();
      break;
    case MODE_MANAGER:
      break;
  }
  
  delay(50);
}

// --- WebSocket Setup ---
void setupWebSocket() {
  webSocket.begin();
  webSocket.onEvent(webSocketEvent);
  ::Serial.println("WebSocket server started on port 81");
}

// --- אתחולים ---
void initFingerprints() {
  allFingers[0] = &entryFinger;
  allFingers[1] = &device1Finger;
  
  Serial.println("נסה לאתחל חיישני טביעות אצבע...");
  
  mySerial1.begin(57600, SERIAL_8N1, 22, 23);
  mySerial2.begin(57600, SERIAL_8N1, 18, 19);
  
  for (int i = 0; i < NUM_FINGERS; i++) {
    allFingers[i]->begin(57600);
    
    if (allFingers[i]->verifyPassword() != FINGERPRINT_OK) {
      Serial.print("שגיאה באתחול חיישן טביעת אצבע ");
      Serial.println(i == 0 ? "כניסה (UART1)" : "מכשיר 1 (UART2)");
      Serial.println("בדוק חיווט, מתח וחיבורים!");
    } else {
      Serial.print("חיישן טביעת אצבע ");
      Serial.print(i == 0 ? "כניסה (UART1)" : "מכשיר 1 (UART2)");
      Serial.println(" אותחל בהצלחה!");
    }
  }
  Serial.println("אתחול חיישני טביעות אצבע הסתיים.");
}

void initLEDs() {
  for (int device = 0; device < 3; device++) {
    for (int color = 0; color < 3; color++) {
      pinMode(deviceLeds[device][color], OUTPUT);
      digitalWrite(deviceLeds[device][color], LOW);
    }
  }
  Serial.println("נורות LED אותחלו.");
}

void initPressurePins() {
  for (int i = 0; i < 3; i++) {
    pinMode(pressurePins[i], INPUT);
  }
}

void initUsers() {
  // איפוס מערך הצבעים
  for (int i = 0; i < 20; i++) {
    colorUsed[i] = false;
  }
  
  for (int i = 0; i < 50; i++) {
    users[i].active = false;
    users[i].currentDevice = -1;
    users[i].currentStep = 0;
    users[i].program.length = 0;
    for (int j = 0; j < 10; j++) users[i].program.devices[j] = -1;
    
    // איפוס צבעים
    users[i].color[0] = 0;
    users[i].color[1] = 0;
    users[i].color[2] = 0;
  }
  
  // תוכניות דוגמה
  WorkoutProgram program1 = {3, {0, 1, 2}};
  WorkoutProgram program2 = {2, {2, 0}};
  
  // משתמש דוגמה 0
  users[0].active = true;
  users[0].program = program1;
  assignUniqueColor(0);
  
  // משתמש דוגמה 1
  users[1].active = true;
  users[1].program = program2;
  assignUniqueColor(1);
  
  Serial.println("נתוני משתמשים אותחלו עם צבעים ייחודיים.");
}

// --- WiFi ---
void connectToWiFi() {
  Serial.print("מתחבר לנקודה חמה: ");
  Serial.println(ssid);
  WiFi.begin(ssid, password);
  
  int retries = 0;
  while (WiFi.status() != WL_CONNECTED && retries < 20) {
    delay(1000);
    Serial.print(".");
    retries++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println();
    Serial.print("מחובר לנקודה חמה! כתובת IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("חיבור לנקודה חמה נכשל.");
  }
}

// --- Web Server API ---
void setupWebServer() {
  Serial.println("מגדיר נתיבי שרת Web...");
  
  // API Routes
  server.on("/api/status", HTTP_GET, handleGetStatus);
  server.on("/api/register/start", HTTP_POST, handleRegisterStart);
  server.on("/api/login/start", HTTP_POST, handleLoginStart);
  server.on("/api/admin/users", HTTP_GET, handleGetUsers);
  server.on("/api/admin/users/clear", HTTP_DELETE, handleClearUsers);
  server.on("/api/pressure", HTTP_GET, handleGetPressure);
  server.on("/api/workout/skip", HTTP_POST, handleWorkoutSkip);
  server.on("/api/workout/pause", HTTP_POST, handleWorkoutPause);
  server.on("/api/workout/resume", HTTP_POST, handleWorkoutResume);
  
  // CORS preflight
  server.on("/api/status", HTTP_OPTIONS, handleCORS);
  server.on("/api/register/start", HTTP_OPTIONS, handleCORS);
  server.on("/api/login/start", HTTP_OPTIONS, handleCORS);
  server.on("/api/admin/users", HTTP_OPTIONS, handleCORS);
  server.on("/api/admin/users/clear", HTTP_OPTIONS, handleCORS);
  server.on("/api/pressure", HTTP_OPTIONS, handleCORS);
  server.on("/api/workout/skip", HTTP_OPTIONS, handleCORS);
  server.on("/api/workout/pause", HTTP_OPTIONS, handleCORS);
  server.on("/api/workout/resume", HTTP_OPTIONS, handleCORS);
  
  server.begin();
  Serial.println("שרת Web הופעל על פורט 80");
}

void handleCORS() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type, Authorization");
  server.send(200, "text/plain", "");
}

void addCORSHeaders() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type, Authorization");
}

void handleGetStatus() {
  addCORSHeaders();
  DynamicJsonDocument doc(1024);
  doc["mode"] = systemModeToString();
  doc["currentUser"] = currentUserId;
  doc["workoutStatus"] = getWorkoutStatus();
  
  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

void handleRegisterStart() {
  addCORSHeaders();
  if (systemMode == MODE_IDLE) {
    systemMode = MODE_REGISTER;
    enrollState = IDLE_ENROLL;
    Serial.println("התחלת תהליך רישום...");
    sendWebSocketMessage("registration", "תהליך רישום החל", "info");
    server.send(200, "application/json", "{\"status\":\"registration_started\", \"message\":\"Place finger on entry sensor to register.\"}");
  } else {
    server.send(400, "application/json", "{\"error\":\"system_busy\", \"message\":\"System is busy, please wait or finish current operation.\"}");
  }
}

void handleLoginStart() {
  addCORSHeaders();
  if (systemMode == MODE_IDLE || systemMode == MODE_WORKOUT) {
    systemMode = MODE_LOGIN;
    Serial.println("התחלת תהליך כניסה...");
    sendWebSocketMessage("login", "תהליך כניסה החל", "info");
    server.send(200, "application/json", "{\"status\":\"login_started\", \"message\":\"Place finger on entry sensor to login.\"}");
  } else {
    server.send(400, "application/json", "{\"error\":\"system_busy\", \"message\":\"System is busy, please wait or finish current operation.\"}");
  }
}

void handleGetUsers() {
  addCORSHeaders();
  DynamicJsonDocument doc(4096);
  JsonArray usersArray = doc.createNestedArray("users");
  
  for (int i = 0; i < 50; i++) {
    if (users[i].active) {
      JsonObject user = usersArray.createNestedObject();
      user["id"] = i;
      user["color"]["r"] = users[i].color[0];
      user["color"]["g"] = users[i].color[1];
      user["color"]["b"] = users[i].color[2];
      user["currentDevice"] = users[i].currentDevice;
      user["currentStep"] = users[i].currentStep;
      
      JsonArray programArray = user.createNestedArray("program");
      for (int j = 0; j < users[i].program.length; j++) {
        programArray.add(users[i].program.devices[j]);
      }
    }
  }
  
  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

void handleClearUsers() {
  addCORSHeaders();
  deleteAllUsers();
  server.send(200, "application/json", "{\"status\":\"all_users_deleted\", \"message\":\"All user data and fingerprints cleared.\"}");
}

void handleGetPressure() {
  addCORSHeaders();
  DynamicJsonDocument doc(512);
  JsonArray pressureArray = doc.createNestedArray("pressures");
  
  for (int i = 0; i < 3; i++) {
    JsonObject sensor = pressureArray.createNestedObject();
    sensor["device"] = i;
    sensor["value"] = readPressureSensor(i);
    sensor["pressed"] = isPressureDetected(i);
  }
  
  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

void handleWorkoutSkip() {
  addCORSHeaders();
  if (systemMode == MODE_WORKOUT && currentUserId != -1) {
    skipToNextDevice();
    sendWebSocketMessage("workout", "דולג למכשיר הבא", "info");
    server.send(200, "application/json", "{\"status\":\"skipped_to_next\", \"message\":\"Skipped to next device.\"}");
  } else {
    server.send(400, "application/json", "{\"error\":\"no_active_workout\", \"message\":\"No active workout to skip.\"}");
  }
}

void handleWorkoutPause() {
  addCORSHeaders();
  if (systemMode == MODE_WORKOUT) {
    pauseWorkout();
    sendWebSocketMessage("workout", "אימון הושהה", "warning");
    server.send(200, "application/json", "{\"status\":\"workout_paused\", \"message\":\"Workout paused.\"}");
  } else {
    server.send(400, "application/json", "{\"error\":\"no_active_workout\", \"message\":\"No active workout to pause.\"}");
  }
}

void handleWorkoutResume() {
  addCORSHeaders();
  if (systemMode == MODE_IDLE && currentUserId != -1) {
    resumeWorkout();
    sendWebSocketMessage("workout", "אימון התחדש", "success");
    server.send(200, "application/json", "{\"status\":\"workout_resumed\", \"message\":\"Workout resumed.\"}");
  } else {
    server.send(400, "application/json", "{\"error\":\"cannot_resume\", \"message\":\"Cannot resume workout. No active user or not paused.\"}");
  }
}

// --- Helper Functions ---
String systemModeToString() {
  switch (systemMode) {
    case MODE_IDLE: return "idle";
    case MODE_REGISTER: return "register";
    case MODE_LOGIN: return "login";
    case MODE_WORKOUT: return "workout";
    case MODE_MANAGER: return "manager";
    default: return "unknown";
  }
}

String getWorkoutStatus() {
  if (currentUserId == -1) return "inactive";
  
  int displayCurrentStep = users[currentUserId].currentStep + 1;
  if (displayCurrentStep > users[currentUserId].program.length) {
    displayCurrentStep = users[currentUserId].program.length;
  }
  int displayCurrentDevice = users[currentUserId].currentDevice + 1;
  
  return "User " + String(currentUserId) + " - Device " + String(displayCurrentDevice) +
         " (" + String(displayCurrentStep) + "/" + String(users[currentUserId].program.length) + ")";
}

// פונקציה לשליחת הודעות ל-WebSocket
void sendWebSocketMessage(String type, String message, String level) {
  DynamicJsonDocument doc(512);
  doc["type"] = type;
  doc["message"] = message;
  doc["level"] = level;
  doc["timestamp"] = millis();
  doc["mode"] = systemModeToString();
  doc["currentUser"] = currentUserId;
  
  String output;
  serializeJson(doc, output);
  webSocket.broadcastTXT(output);
}

// פונקציה לשליחת עדכון סטטוס מלא
void sendStatusUpdate() {
  DynamicJsonDocument doc(1024);
  doc["type"] = "status_update";
  doc["mode"] = systemModeToString();
  doc["currentUser"] = currentUserId;
  doc["workoutStatus"] = getWorkoutStatus();
  doc["enrollState"] = (int)enrollState;
  doc["timestamp"] = millis();
  
  // הוסף מידע על חיישני לחץ
  JsonArray pressureArray = doc.createNestedArray("pressures");
  for (int i = 0; i < 3; i++) {
    JsonObject sensor = pressureArray.createNestedObject();
    sensor["device"] = i;
    sensor["value"] = readPressureSensor(i);
    sensor["pressed"] = isPressureDetected(i);
  }
  
  String output;
  serializeJson(doc, output);
  webSocket.broadcastTXT(output);
}

// --- Workout Logic ---
void startWorkout() {
  if (currentUserId == -1 || !users[currentUserId].active) {
    systemMode = MODE_IDLE;
    return;
  }
  
  users[currentUserId].currentStep = 0;
  users[currentUserId].currentDevice = users[currentUserId].program.devices[0];
  
  turnOffAllLeds();
  indicateNextDevice(users[currentUserId].currentDevice, currentUserId);
  
  systemMode = MODE_WORKOUT;
  Serial.print("התחלת אימון עבור משתמש ID: ");
  Serial.println(currentUserId);
  sendWebSocketMessage("workout", "אימון החל עבור משתמש " + String(currentUserId), "success");
}

void finishWorkout() {
  celebrationEffect(currentUserId);
  delay(1000);
  
  Serial.print("אימון הושלם עבור משתמש ID: ");
  Serial.println(currentUserId);
  sendWebSocketMessage("workout", "אימון הושלם בהצלחה! 🎉", "success");
  
  users[currentUserId].currentDevice = -1;
  users[currentUserId].currentStep = 0;
  currentUserId = -1;
  
  turnOffAllLeds();
  systemMode = MODE_IDLE;
}

void moveToNextDevice() {
  setDeviceLed(users[currentUserId].currentDevice, 0, 0, 0);
  users[currentUserId].currentStep++;
  
  if (users[currentUserId].currentStep >= users[currentUserId].program.length) {
    finishWorkout();
    return;
  }
  
  int nextDeviceIndex = users[currentUserId].currentStep;
  users[currentUserId].currentDevice = users[currentUserId].program.devices[nextDeviceIndex];
  
  Serial.print("עבר למכשיר #");
  Serial.println(users[currentUserId].currentDevice + 1);
  sendWebSocketMessage("workout", "עבר למכשיר " + String(users[currentUserId].currentDevice + 1), "info");
  
  indicateNextDevice(users[currentUserId].currentDevice, currentUserId);
}

void processWorkout() {
  if (currentUserId == -1 || !users[currentUserId].active) {
    systemMode = MODE_IDLE;
    turnOffAllLeds();
    return;
  }
  
  int currentDevice = users[currentUserId].currentDevice;
  if (currentDevice < 0 || currentDevice >= 3) {
    finishWorkout();
    return;
  }
  
  // בדיקת אימות משתמש במכשיר
  bool userAuthenticatedAtDevice = true;
  if (currentDevice == 0) { // רק מכשיר 0 יש לו חיישן טביעת אצבע
    userAuthenticatedAtDevice = checkDeviceFingerprint(currentDevice, currentUserId);
    if (!userAuthenticatedAtDevice) {
      return; // ממתין לאימות נכון
    }
  }
  
  // טיפול בלחץ על המכשיר
  handleDevicePressure(currentDevice, currentUserId);
  
  // בדיקה אם המשתמש סיים להשתמש במכשיר (הפסיק ללחוץ)
  static bool wasPressed[3] = {false, false, false};
  static unsigned long lastPressTime[3] = {0, 0, 0};
  
  bool currentlyPressed = isPressureDetected(currentDevice);
  
  if (currentlyPressed) {
    if (!wasPressed[currentDevice]) {
      Serial.print("לחץ מזוהה במכשיר #");
      Serial.println(currentDevice + 1);
      sendWebSocketMessage("pressure", "לחץ זוהה במכשיר " + String(currentDevice + 1), "info");
    }
    wasPressed[currentDevice] = true;
    lastPressTime[currentDevice] = millis();
  } else if (wasPressed[currentDevice]) {
    if (millis() - lastPressTime[currentDevice] > 2000) { // 2 שניות בלי לחץ
      Serial.print("המתאמן סיים להשתמש במכשיר #");
      Serial.print(currentDevice + 1);
      Serial.println(", עובר למכשיר הבא...");
      
      wasPressed[currentDevice] = false;
      moveToNextDevice();
    }
  }
}

void skipToNextDevice() {
  if (systemMode == MODE_WORKOUT && currentUserId != -1) {
    moveToNextDevice();
  }
}

void pauseWorkout() {
  if (systemMode == MODE_WORKOUT) {
    turnOffAllLeds();
    systemMode = MODE_IDLE;
  }
}

void resumeWorkout() {
  if (systemMode == MODE_IDLE && currentUserId != -1 && users[currentUserId].active) {
    indicateNextDevice(users[currentUserId].currentDevice, currentUserId);
    systemMode = MODE_WORKOUT;
  }
}

void deleteAllUsers() {
  // שחרור כל הצבעים ומחיקת המשתמשים
  for (int i = 0; i < 50; i++) {
    if (users[i].active) {
      releaseUserColor(i); // שחרור הצבע של המשתמש
    }
    users[i].active = false;
    users[i].currentDevice = -1;
    users[i].currentStep = 0;
    users[i].program.length = 0;
    for(int j=0; j<10; j++) users[i].program.devices[j] = -1;
    
    // איפוס צבעים
    users[i].color[0] = 0;
    users[i].color[1] = 0;
    users[i].color[2] = 0;
  }
  
  // איפוס מערך הצבעים
  for (int i = 0; i < 20; i++) {
    colorUsed[i] = false;
  }
  
  entryFinger.emptyDatabase();
  device1Finger.emptyDatabase();
  turnOffAllLeds();
  
  currentUserId = -1;
  systemMode = MODE_IDLE;
  
  Serial.println("כל המשתמשים נמחקו וכל הצבעים שוחררו.");
  sendWebSocketMessage("admin", "כל המשתמשים נמחקו", "warning");
}

// --- LED Control ---
void setDeviceLed(int deviceIndex, int r, int g, int b) {
  if (deviceIndex < 0 || deviceIndex >= 3) return;
  analogWrite(deviceLeds[deviceIndex][0], r);
  analogWrite(deviceLeds[deviceIndex][1], g);
  analogWrite(deviceLeds[deviceIndex][2], b);
}

void turnOffAllLeds() {
  for (int device = 0; device < 3; device++) {
    setDeviceLed(device, 0, 0, 0);
  }
}

void indicateNextDevice(int deviceIndex, int userId) {
  if (deviceIndex < 0 || deviceIndex >= 3) return;
  int r = users[userId].color[0];
  int g = users[userId].color[1];
  int b = users[userId].color[2];
  setDeviceLed(deviceIndex, r, g, b);
}

void celebrationEffect(int userId) {
  int r = users[userId].color[0];
  int g = users[userId].color[1];
  int b = users[userId].color[2];
  
  for (int i = 0; i < 3; i++) {
    for (int device = 0; device < 3; device++) {
      setDeviceLed(device, r, g, b);
    }
    delay(200);
    turnOffAllLeds();
    delay(200);
  }
}

void handleDevicePressure(int deviceIndex, int userId) {
  if (deviceIndex < 0 || deviceIndex >= 3) return;
  
  if (isPressureDetected(deviceIndex)) {
    setDeviceLed(deviceIndex, 255, 0, 0);
  } else {
    indicateNextDevice(deviceIndex, userId);
  }
}

// --- Pressure Sensors ---
int readPressureSensor(int deviceIndex) {
  if (deviceIndex < 0 || deviceIndex >= 3) return 0;
  return analogRead(pressurePins[deviceIndex]);
}

bool isPressureDetected(int deviceIndex) {
  return readPressureSensor(deviceIndex) > PRESSURE_THRESHOLD;
}

// --- Fingerprint Logic ---
uint8_t getFingerprintEnroll(Adafruit_Fingerprint *f, int id, int fingerNum) {
  uint8_t p = f->getImage();
  if (p != FINGERPRINT_OK && p != FINGERPRINT_NOFINGER) return p;
  if (p == FINGERPRINT_NOFINGER) return p;
  
  p = f->image2Tz(fingerNum);
  return p;
}

uint8_t getFingerprintID(Adafruit_Fingerprint *f) {
  uint8_t p = f->getImage();
  if (p != FINGERPRINT_OK) return p;
  
  p = f->image2Tz();
  if (p != FINGERPRINT_OK) return p;
  
  return f->fingerFastSearch();
}

void processEnroll() {
  static unsigned long lastActionTime = 0;
  uint8_t p;

  Adafruit_Fingerprint* finger = allFingers[currentEnrollSensorIndex];
  if (!finger) {
    Serial.print("שגיאה: חיישן "); 
    Serial.print(currentEnrollSensorIndex); 
    Serial.println(" לא נמצא או לא מאותחל.");
    enrollState = FAILED_ENROLL;
    return;
  }

  switch (enrollState) {
    case IDLE_ENROLL:
      // חיפוש מקום פנוי
      enrollId = -1;
      for (int i = 0; i < 50; i++) {
        if (!users[i].active) {
          enrollId = i;
          break;
        }
      }

      if (enrollId == -1) {
        Serial.println("שגיאה: אין מקום לעוד משתמשים (50 משתמשים מלאים).");
        sendWebSocketMessage("registration", "אין מקום לעוד משתמשים", "error");
        enrollState = FAILED_ENROLL;
        systemMode = MODE_IDLE;
        return;
      }

      currentEnrollSensorIndex = 0; // מתחיל מחיישן הכניסה
      Serial.print("מתחיל רישום ל-ID "); 
      Serial.print(enrollId);
      Serial.print(" על חיישן "); 
      Serial.println(currentEnrollSensorIndex);
      Serial.println("*** הנח את האצבע על חיישן הכניסה ***");
      sendWebSocketMessage("registration", "הנח את האצבע על חיישן הכניסה", "info");
      enrollState = WAITING_FOR_FINGER_1_SCAN;
      lastActionTime = millis();
      break;

    case WAITING_FOR_FINGER_1_SCAN:
      p = finger->getImage();
      if (p == FINGERPRINT_OK) {
        Serial.println("✓ תמונת אצבע נלכדה! ממיר לתבנית...");
        sendWebSocketMessage("registration", "תמונת אצבע נלכדה בהצלחה", "success");
        p = finger->image2Tz(1);
        if (p != FINGERPRINT_OK) {
          Serial.print("שגיאה בהמרת תמונה לתבנית: ");
          Serial.println(p);
          sendWebSocketMessage("registration", "שגיאה בהמרת תמונה", "error");
          enrollState = FAILED_ENROLL;
          return;
        }
        Serial.println("✓ טביעת אצבע ראשונה נקלטה בהצלחה!");
        Serial.println("*** הרם את האצבע מהחיישן ***");
        sendWebSocketMessage("registration", "הרם את האצבע מהחיישן", "info");
        enrollState = WAITING_FOR_FINGER_REMOVAL;
        lastActionTime = millis();
      } else if (p == FINGERPRINT_NOFINGER) {
        if (millis() - lastActionTime > 10000) {
          Serial.println("עדיין ממתין לאצבע על החיישן...");
          sendWebSocketMessage("registration", "ממתין לאצבע על החיישן...", "info");
          lastActionTime = millis();
        }
        if (millis() - lastActionTime > 60000) {
          Serial.println("פסק זמן בהנחת אצבע (60 שניות).");
          sendWebSocketMessage("registration", "פסק זמן - נסה שוב", "error");
          enrollState = FAILED_ENROLL;
        }
      } else {
        Serial.print("שגיאה בקליטת תמונה: ");
        Serial.println(p);
        sendWebSocketMessage("registration", "שגיאה בקליטת תמונה", "error");
      }
      break;

    case WAITING_FOR_FINGER_REMOVAL:
      p = finger->getImage();
      if (p == FINGERPRINT_NOFINGER) {
        Serial.println("✓ אצבע הוסרה!");
        Serial.println("*** הנח שוב את אותה האצבע על החיישן ***");
        sendWebSocketMessage("registration", "הנח שוב את אותה האצבע", "info");
        enrollState = WAITING_FOR_FINGER_2_SCAN;
        lastActionTime = millis();
      } else if (millis() - lastActionTime > 30000) {
        Serial.println("פסק זמן בהסרת אצבע (30 שניות).");
        sendWebSocketMessage("registration", "פסק זמן - הסר את האצבע", "error");
        enrollState = FAILED_ENROLL;
      }
      break;

    case WAITING_FOR_FINGER_2_SCAN:
      p = finger->getImage();
      if (p == FINGERPRINT_OK) {
        Serial.println("✓ תמונת אצבע שנייה נלכדה!");
        sendWebSocketMessage("registration", "תמונת אצבע שנייה נלכדה", "success");
        p = finger->image2Tz(2);
        if (p != FINGERPRINT_OK) {
          Serial.print("שגיאה בהמרת תמונה שנייה: ");
          Serial.println(p);
          sendWebSocketMessage("registration", "שגיאה בהמרת תמונה שנייה", "error");
          enrollState = FAILED_ENROLL;
          return;
        }
        Serial.println("✓ טביעת אצבע שנייה נקלטה! יוצר מודל...");
        sendWebSocketMessage("registration", "יוצר מודל טביעת אצבע...", "info");
        enrollState = CREATING_MODEL;
      } else if (p == FINGERPRINT_NOFINGER) {
        if (millis() - lastActionTime > 60000) {
          Serial.println("פסק זמן בסריקה שנייה (60 שניות).");
          sendWebSocketMessage("registration", "פסק זמן בסריקה שנייה", "error");
          enrollState = FAILED_ENROLL;
        }
      } else {
        Serial.print("שגיאה בקליטת תמונה שנייה: ");
        Serial.println(p);
      }
      break;

    case CREATING_MODEL:
      Serial.println("יוצר מודל מהתמונות...");
      p = finger->createModel();
      if (p != FINGERPRINT_OK) {
        Serial.print("שגיאה ביצירת מודל: ");
        Serial.println(p);
        Serial.println("נסה שוב עם אצבע נקייה ויציבה יותר.");
        sendWebSocketMessage("registration", "שגיאה ביצירת מודל - נסה שוב", "error");
        enrollState = FAILED_ENROLL;
        return;
      }
      Serial.println("✓ מודל נוצר בהצלחה!");
      sendWebSocketMessage("registration", "מודל נוצר בהצלחה", "success");
      enrollState = STORING_MODEL;
      break;

    case STORING_MODEL:
      Serial.print("שומר מודל בחיישן "); 
      Serial.print(currentEnrollSensorIndex);
      Serial.print(" במיקום ID ");
      Serial.println(enrollId);
      
      p = finger->storeModel(enrollId);
      if (p != FINGERPRINT_OK) {
        Serial.print("שגיאה בשמירת מודל: ");
        Serial.println(p);
        sendWebSocketMessage("registration", "שגיאה בשמירת מודל", "error");
        enrollState = FAILED_ENROLL;
        return;
      }
      
      Serial.print("✓ מודל נשמר בהצלחה בחיישן ");
      Serial.println(currentEnrollSensorIndex);

      // עבור לחיישן הבא
      currentEnrollSensorIndex++;
      if (currentEnrollSensorIndex < NUM_FINGERS) {
        Serial.print("עובר לחיישן הבא: ");
        Serial.println(currentEnrollSensorIndex);
        Serial.println("*** הנח את אותה האצבע על חיישן מכשיר 1 ***");
        sendWebSocketMessage("registration", "הנח את האצבע על חיישן מכשיר 1", "info");
        enrollState = WAITING_FOR_FINGER_1_SCAN;
        lastActionTime = millis();
      } else {
        Serial.println("🎉 המשתמש נרשם בהצלחה בכל החיישנים!");
        
        // יצירת משתמש חדש
        users[enrollId].active = true;
        WorkoutProgram program1 = {3, {2, 1, 0}};
        users[enrollId].program = program1;
        
        // הקצאת צבע ייחודי למשתמש החדש
        assignUniqueColor(enrollId);
        
        users[enrollId].currentDevice = -1;
        users[enrollId].currentStep = 0;
        
        sendWebSocketMessage("registration", "המשתמש נרשם בהצלחה! 🎉", "success");
        enrollState = DONE_ENROLL;
      }
      break;

    case DONE_ENROLL:
      Serial.println("🎉 הרישום הושלם בהצלחה!");
      systemMode = MODE_IDLE;
      enrollState = IDLE_ENROLL;
      break;

    case FAILED_ENROLL:
      Serial.println("❌ הרישום נכשל. חוזר למצב סרק.");
      Serial.println("נסה שוב עם:");
      Serial.println("1. אצבע נקייה ויבשה");
      Serial.println("2. לחיצה יציבה על החיישן");
      Serial.println("3. ודא שהחיישנים מחוברים נכון");
      sendWebSocketMessage("registration", "הרישום נכשל - נסה שוב", "error");
      systemMode = MODE_IDLE;
      enrollState = IDLE_ENROLL;
      break;
  }
}

void processEntryAuthentication() {
  uint8_t p = getFingerprintID(&entryFinger);
  
  if (p == FINGERPRINT_OK) {
    int matchedId = entryFinger.fingerID;
    if (matchedId >= 0 && matchedId < 50 && users[matchedId].active) {
      currentUserId = matchedId;
      Serial.print("משתמש זוהה: ID ");
      Serial.println(currentUserId);
      sendWebSocketMessage("login", "משתמש " + String(currentUserId) + " נכנס למערכת", "success");
      startWorkout();
    } else {
      Serial.println("טביעת אצבע לא מזוהה או משתמש לא פעיל");
      sendWebSocketMessage("login", "טביעת אצבע לא מזוהה", "warning");
      systemMode = MODE_IDLE;
    }
  } else if (p == FINGERPRINT_NOTFOUND) {
    Serial.println("טביעת אצבע לא נמצאה במאגר");
    sendWebSocketMessage("login", "טביעת אצבע לא נמצאה", "warning");
    systemMode = MODE_IDLE;
  } else if (p != FINGERPRINT_NOFINGER) {
    Serial.print("שגיאה באימות: ");
    Serial.println(p);
    sendWebSocketMessage("login", "שגיאה באימות", "error");
    systemMode = MODE_IDLE;
  }
  delay(100);
}

bool checkDeviceFingerprint(int deviceIndex, int userId) {
  if (deviceIndex == 0) {
    uint8_t p = getFingerprintID(&device1Finger);
    if (p == FINGERPRINT_OK) {
      bool authenticated = device1Finger.fingerID == userId;
      if (authenticated) {
        sendWebSocketMessage("authentication", "משתמש אומת במכשיר " + String(deviceIndex + 1), "success");
      } else {
        sendWebSocketMessage("authentication", "אימות נכשל במכשיר " + String(deviceIndex + 1), "warning");
      }
      return authenticated;
    }
    return false;
  }
  return true;
}