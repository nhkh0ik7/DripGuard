#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <avr/wdt.h>


// =========================================================================
// CÀI ĐẶT CHÂN KẾT NỐI (PINOUT)
// =========================================================================
#define SENSOR_PIN      A0
#define BUZZER_PIN      2
#define BUTTON_PIN      3
#define LASER_PIN       4


// =========================================================================
// THÔNG SỐ THUẬT TOÁN & TIẾT KIỆM PIN
// =========================================================================
#define THRESHOLD_PERCENT       0.5     // 50% chênh lệch để nhận diện giọt
#define MIN_THRESHOLD_OFFSET    4       // Ngưỡng lệch tối thiểu
#define SAMPLE_INTERVAL         7      // (TỐI ƯU PIN): Tăng lên 10ms để giảm tải CPU


#define DPM_SAMPLE_SIZE         5       // Lấy mẫu trung bình 5 giọt


#define CALIBRATION_TIME        3000    // Thời gian hiệu chuẩn (ms)
#define COOLDOWN_TIME           300     // Anti-chatter chống dội giọt (ms)


#define ALARM_STREAM_TIME       1000    // Kẹt/chảy dòng > 1s
#define ALARM_EMPTY_TIME        10000   // Hết nước/ngừng chảy > 10s
#define ALARM_FAST_DT           1500    // Khoảng cách giọt < 1.5s
#define FAST_ALARM_TIMEOUT      2000    


#define AUTO_IDLE_TIMEOUT       60000   // (TỐI ƯU PIN): Tự động tắt đèn/về IDLE nếu còi kêu hết nước quá 60s


enum SystemMode {
    MODE_IDLE,        
    MODE_CALIBRATING,
    MODE_RUNNING      
};


enum AlarmStatus {
    STATUS_NORMAL,
    STATUS_FAST,
    STATUS_EMPTY,
    STATUS_STREAM
};


LiquidCrystal_I2C lcd(0x27, 16, 2);


class DripGuard {
private:
    SystemMode currentMode;
    AlarmStatus currentAlarm;


    unsigned long calStartTime;
    unsigned long calibSum;
    unsigned long calibCount;


    int baseline;
    int upperThreshold;
    int lowerThreshold;


    unsigned long lastSampleTime;
    int readings[3];
    uint8_t readIndex;
    int filterSum;


    bool isDropPresent;
    unsigned long lastDropTime;
    unsigned long dropPresentStartTime;


    unsigned long deltaT[DPM_SAMPLE_SIZE];
    uint8_t deltaIndex;
    uint8_t validDeltas;
   
    unsigned long totalDrops;


    unsigned long lastBuzzerToggle;
    bool buzzerState;


    unsigned long lastLcdUpdate;
    bool isConfirmBeeping;
    unsigned long confirmBeepStartTime;


    bool idleScreenDrawn; // Cờ kiểm tra xem đã vẽ màn hình chờ chưa để tránh vẽ lại liên tục


public:
    DripGuard() {
        currentMode = MODE_IDLE;
        currentAlarm = STATUS_NORMAL;
        totalDrops = 0;
        isConfirmBeeping = false;
        idleScreenDrawn = false;
    }


    void begin() {
        pinMode(SENSOR_PIN, INPUT);
        pinMode(BUZZER_PIN, OUTPUT);
        pinMode(LASER_PIN, OUTPUT);
       
        digitalWrite(BUZZER_PIN, LOW);
        digitalWrite(LASER_PIN, LOW);


        lastLcdUpdate = 0;
        // Bắt đầu vào sẽ vẽ màn hình IDLE ngay
    }


    void startCalibration() {
        Wire.begin();      
        lcd.init();        
        lcd.backlight();    // BẬT LẠI ĐÈN NỀN KHI CHẠY
        lcd.clear();        
       
        idleScreenDrawn = false; // Reset cờ chờ


        digitalWrite(LASER_PIN, HIGH); // BẬT LASER
        digitalWrite(BUZZER_PIN, HIGH);
       
        isConfirmBeeping = true;
        confirmBeepStartTime = millis();


        currentMode = MODE_CALIBRATING;
        calStartTime = millis();
        lastSampleTime = millis();
       
        calibSum = 0;
        calibCount = 0;
       
        isDropPresent = false;
        validDeltas = 0;
        deltaIndex = 0;
        totalDrops = 0;
        currentAlarm = STATUS_NORMAL;
       
        updateLCD();
    }


    void forceIdle() {
        // Tối ưu pin: Đưa hệ thống về trạng thái nghỉ toàn diện
        currentMode = MODE_IDLE;
        digitalWrite(LASER_PIN, LOW);   // TẮT LASER
        digitalWrite(BUZZER_PIN, LOW);  // TẮT CÒI
        buzzerState = false;
        idleScreenDrawn = false;        // Cho phép vẽ lại màn hình IDLE 1 lần
    }


    void update() {
        unsigned long currentMillis = millis();


        if (isConfirmBeeping && (currentMillis - confirmBeepStartTime >= 100)) {
            digitalWrite(BUZZER_PIN, LOW);
            isConfirmBeeping = false;
        }


        if (currentMode == MODE_IDLE) {
            // (TỐI ƯU PIN): Chỉ cập nhật màn hình 1 lần duy nhất rồi tắt đèn
            if (!idleScreenDrawn) {
                lcd.clear();
                lcd.setCursor(0, 0);
                lcd.print("DripGuard Ready ");
                lcd.setCursor(0, 1);
                lcd.print("Press Btn Start ");
                lcd.noBacklight(); // TẮT ĐÈN NỀN TIẾT KIỆM PIN
                idleScreenDrawn = true;
            }
        }
        else if (currentMode == MODE_CALIBRATING) {
            if (currentMillis - lastSampleTime >= SAMPLE_INTERVAL) {
                lastSampleTime = currentMillis;
                calibSum += analogRead(SENSOR_PIN);
                calibCount++;
            }


            if (currentMillis - calStartTime >= CALIBRATION_TIME) {
                baseline = (calibCount > 0) ? (calibSum / calibCount) : analogRead(SENSOR_PIN);
               
                int offset = (int)(baseline * THRESHOLD_PERCENT);
                if (offset < MIN_THRESHOLD_OFFSET) offset = MIN_THRESHOLD_OFFSET;
               
                upperThreshold = baseline + offset;
                lowerThreshold = baseline + (offset / 2);


                for (int i = 0; i < 3; i++) readings[i] = baseline;
                filterSum = baseline * 3;
                readIndex = 0;
               
                lastDropTime = currentMillis;
                currentMode = MODE_RUNNING;  
                lcd.clear();
            }
        }
        else if (currentMode == MODE_RUNNING) {
            if (currentMillis - lastSampleTime >= SAMPLE_INTERVAL) {
                lastSampleTime = currentMillis;


                int rawValue = analogRead(SENSOR_PIN);
                filterSum = filterSum - readings[readIndex] + rawValue;
                readings[readIndex] = rawValue;
                readIndex = (readIndex + 1) % 3;
               
                int filteredValue = filterSum / 3;


                // Bắt sườn LÊN
                if (!isDropPresent) {
                    if (filteredValue >= upperThreshold && (currentMillis - lastDropTime >= COOLDOWN_TIME)) {
                        isDropPresent = true;
                        dropPresentStartTime = currentMillis;
                        totalDrops++;


                        if (totalDrops > 1) {
                            unsigned long dt = currentMillis - lastDropTime;
                            deltaT[deltaIndex] = dt;
                            deltaIndex = (deltaIndex + 1) % DPM_SAMPLE_SIZE;
                            if (validDeltas < DPM_SAMPLE_SIZE) validDeltas++;
                        }


                        lastDropTime = currentMillis;
                    }
                }
                // Bắt sườn XUỐNG
                else {
                    if (filteredValue <= lowerThreshold) {
                        isDropPresent = false;
                    }
                }
            }


            checkAlarms(currentMillis);
        }


        // Tối ưu hóa: Chỉ cập nhật LCD nếu ĐANG CHẠY hoặc ĐANG CALIB
        if (currentMode != MODE_IDLE && (currentMillis - lastLcdUpdate >= 500)) {
            lastLcdUpdate = currentMillis;
            updateLCD();
        }
    }


private:
    void checkAlarms(unsigned long currentMillis) {
        if (isConfirmBeeping) return;


        if (isDropPresent && (currentMillis - dropPresentStartTime > ALARM_STREAM_TIME)) {
            currentAlarm = STATUS_STREAM;
            digitalWrite(BUZZER_PIN, HIGH);
            return;
        }


        if (!isDropPresent && (currentMillis - lastDropTime > ALARM_EMPTY_TIME)) {
            currentAlarm = STATUS_EMPTY;
           
            // (TỐI ƯU PIN): Nếu báo động rỗng quá lâu (60s), tự động ngủ
            if (currentMillis - lastDropTime > AUTO_IDLE_TIMEOUT) {
                forceIdle();
                return;
            }


            if (currentMillis - lastBuzzerToggle >= 500) {
                buzzerState = !buzzerState;
                digitalWrite(BUZZER_PIN, buzzerState);
                lastBuzzerToggle = currentMillis;
            }
            return;
        }


        if (validDeltas > 0) {
            unsigned long sumDt = 0;
            for (int i = 0; i < validDeltas; i++) sumDt += deltaT[i];
            unsigned long avgDt = sumDt / validDeltas;


            if (avgDt < ALARM_FAST_DT && (currentMillis - lastDropTime <= FAST_ALARM_TIMEOUT)) {
                currentAlarm = STATUS_FAST;
                if (currentMillis - lastBuzzerToggle >= 100) {
                    buzzerState = !buzzerState;
                    digitalWrite(BUZZER_PIN, buzzerState);
                    lastBuzzerToggle = currentMillis;
                }
                return;
            }
        }


        currentAlarm = STATUS_NORMAL;
        digitalWrite(BUZZER_PIN, LOW);
        buzzerState = false;
    }


    void updateLCD() {
        if (currentMode == MODE_CALIBRATING) {
            lcd.setCursor(0, 0);
            lcd.print("Calibrating...  ");
            lcd.setCursor(0, 1);
            lcd.print("Wait 3 seconds  ");
        }
        else if (currentMode == MODE_RUNNING) {
            unsigned long dpm = 0;
            unsigned long timeSinceLastDrop = millis() - lastDropTime;


            if (validDeltas > 0 && timeSinceLastDrop <= ALARM_EMPTY_TIME) {
                unsigned long sumDt = 0;
                for (int i = 0; i < validDeltas; i++) sumDt += deltaT[i];
                unsigned long avgDt = sumDt / validDeltas;
                if (avgDt > 0) dpm = 60000 / avgDt;
            }


            lcd.setCursor(0, 0);
            lcd.print("R:");
            if (dpm < 100) lcd.print(" ");
            if (dpm < 10) lcd.print(" ");
            lcd.print(dpm);
            lcd.print(" T:");
            lcd.print(totalDrops);
            lcd.print("       ");


            lcd.setCursor(0, 1);
            switch (currentAlarm) {
                case STATUS_NORMAL: lcd.print("Status: NORMAL  "); break;
                case STATUS_FAST:   lcd.print("Status: FAST!   "); break;
                case STATUS_EMPTY:  lcd.print("Status: EMPTY!  "); break;
                case STATUS_STREAM: lcd.print("Status: STREAM! "); break;
            }
        }
    }
};


// =========================================================================
// KHỞI TẠO HỆ THỐNG
// =========================================================================
DripGuard myDripGuard;


unsigned long lastButtonPress = 0;
volatile bool btnTriggered = false;


void btnISR() {
    btnTriggered = true;
}


void setup() {
    wdt_enable(WDTO_2S);
    Serial.begin(115200);
   
    Wire.begin();
    lcd.init();
   
    pinMode(BUTTON_PIN, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(BUTTON_PIN), btnISR, FALLING);
   
    myDripGuard.begin();
}


void loop() {
    wdt_reset();
   
    if (btnTriggered) {
        btnTriggered = false;
        if (millis() - lastButtonPress > 500) {
            lastButtonPress = millis();
            myDripGuard.startCalibration();
        }
    }


    myDripGuard.update();
}

