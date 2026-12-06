#include "alarms.h"

#include <Preferences.h>
#include <mutex>
#include <time.h>

namespace {

struct Alarm {
    uint8_t active, hour, minute, pad;
    char    label[40];
};
struct Timer {
    bool     active;
    uint32_t endMs;
    char     label[40];
};

Alarm    al[alarms::MAX_ALARMS];
Timer    tm_[alarms::MAX_TIMERS];
int      lastFiredMinute = -1;   // evita disparar dos veces en el mismo minuto
std::mutex mtx;                  // se usa desde la IA (core 0) y desde loop()

void save() {
    Preferences p;
    p.begin("jivo-al", false);
    p.putBytes("al", al, sizeof(al));
    p.end();
}

void copyLabel(char* dst, const char* src) {
    strncpy(dst, src ? src : "", 39);
    dst[39] = 0;
}

bool nowLocal(struct tm& t) {
    time_t n = time(nullptr);
    localtime_r(&n, &t);
    return t.tm_year >= 120;
}

}  // namespace

namespace alarms {

void begin() {
    memset(al, 0, sizeof(al));
    memset(tm_, 0, sizeof(tm_));
    Preferences p;
    p.begin("jivo-al", true);
    if (p.getBytesLength("al") == sizeof(al)) p.getBytes("al", al, sizeof(al));
    p.end();
}

bool addAlarm(int hour, int minute, const char* label) {
    std::lock_guard<std::mutex> lk(mtx);
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) return false;
    for (Alarm& a : al) {
        if (a.active) continue;
        a.active = 1; a.hour = hour; a.minute = minute;
        copyLabel(a.label, label);
        save();
        Serial.printf("[ALARMA] nueva: %02d:%02d %s\n", hour, minute, a.label);
        return true;
    }
    return false;
}

bool addTimer(uint32_t seconds, const char* label) {
    std::lock_guard<std::mutex> lk(mtx);
    if (seconds == 0 || seconds > 24 * 3600) return false;
    for (Timer& t : tm_) {
        if (t.active) continue;
        t.active = true; t.endMs = millis() + seconds * 1000;
        copyLabel(t.label, label);
        Serial.printf("[ALARMA] temporizador: %lu s %s\n", (unsigned long)seconds, t.label);
        return true;
    }
    return false;
}

void clearAll() {
    std::lock_guard<std::mutex> lk(mtx);
    memset(al, 0, sizeof(al));
    memset(tm_, 0, sizeof(tm_));
    save();
    Serial.println(F("[ALARMA] todas borradas"));
}

bool due(String& label, bool& isTimer) {
    std::lock_guard<std::mutex> lk(mtx);
    const uint32_t ms = millis();
    for (Timer& t : tm_) {
        if (t.active && (int32_t)(ms - t.endMs) >= 0) {
            t.active = false; label = t.label; isTimer = true;
            return true;
        }
    }
    struct tm t;
    if (!nowLocal(t)) return false;
    const int key = t.tm_yday * 1440 + t.tm_hour * 60 + t.tm_min;
    if (key == lastFiredMinute) return false;
    for (Alarm& a : al) {
        if (a.active && a.hour == t.tm_hour && a.minute == t.tm_min) {
            lastFiredMinute = key;
            a.active = 0;            // alarma de una vez
            save();
            label = a.label; isTimer = false;
            return true;
        }
    }
    return false;
}

String describe() {
    std::lock_guard<std::mutex> lk(mtx);
    String s;
    for (const Alarm& a : al) {
        if (!a.active) continue;
        char b[64];
        snprintf(b, sizeof(b), "%salarma %02d:%02d%s%s%s", s.isEmpty() ? "" : "; ", a.hour, a.minute,
                 a.label[0] ? " (" : "", a.label, a.label[0] ? ")" : "");
        s += b;
    }
    const uint32_t ms = millis();
    for (const Timer& t : tm_) {
        if (!t.active) continue;
        char b[80];
        const uint32_t left = (t.endMs - ms) / 1000;
        snprintf(b, sizeof(b), "%stemporizador: quedan %lu min %lu s%s%s%s", s.isEmpty() ? "" : "; ",
                 (unsigned long)(left / 60), (unsigned long)(left % 60), t.label[0] ? " (" : "", t.label,
                 t.label[0] ? ")" : "");
        s += b;
    }
    return s.isEmpty() ? String("ninguna") : s;
}

}  // namespace alarms
