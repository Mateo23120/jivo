#include "conversation.h"

#include <initializer_list>
#include <string.h>

#include "ai.h"
#include "alarms.h"
#include "audio.h"
#include "config.h"
#include "face.h"
#include "kws.h"
#include "mic.h"
#include "net.h"
#include "songs.h"

using face::Mood;

namespace {

// ============================== Guiones =======================================
struct Step {
    enum Kind : uint8_t { PAUSE, SAY, MELODY, LISTEN, TONE, ENROLL, SAVE_KWS } kind;
    const audio::Clip* clip;
    const songs::Song* song;
    Mood               mood;
    Expression         expr;
    uint16_t           ms;
    bool               onlyIfSilent;
};

Step pause(Expression e, uint16_t ms)   { return {Step::PAUSE, nullptr, nullptr, Mood::NEUTRAL, e, ms, false}; }
Step say(const audio::Clip& c, Mood m, bool ifSilent = false) { return {Step::SAY, &c, nullptr, m, SPEAKING, 0, ifSilent}; }
Step melody(const songs::Song& s)       { return {Step::MELODY, nullptr, &s, Mood::EXCITED, SPEAKING, 0, false}; }
Step listen(uint16_t ms, bool ifSilent = false) { return {Step::LISTEN, nullptr, nullptr, Mood::NEUTRAL, LISTENING, ms, ifSilent}; }
Step tone()                             { return {Step::TONE, nullptr, nullptr, Mood::NEUTRAL, LISTENING, 0, false}; }
Step enroll()                           { return {Step::ENROLL, nullptr, nullptr, Mood::NEUTRAL, LISTENING, 6000, false}; }
Step saveKws()                          { return {Step::SAVE_KWS, nullptr, nullptr, Mood::NEUTRAL, HAPPY, 0, false}; }

const audio::Clip* const STORIES[]  = { &CLIP_CUENTO_ESTRELLA, &CLIP_CUENTO_ROBOT, &CLIP_CUENTO_NUBE };
const audio::Clip* const RIDDLE_Q[] = { &CLIP_ADIV1_P, &CLIP_ADIV2_P, &CLIP_ADIV3_P, &CLIP_ADIV4_P };
const audio::Clip* const RIDDLE_A[] = { &CLIP_ADIV1_R, &CLIP_ADIV2_R, &CLIP_ADIV3_R, &CLIP_ADIV4_R };
constexpr int N_STORIES = 3, N_RIDDLES = 4;

// ============================== Estado ========================================
enum class St : uint8_t { PASSIVE, USER_TALKING, THINK_LOCAL, AI_WAIT, SCRIPT, WAIT_REPLY, SLEEP, MUSIC };
enum class After : uint8_t { IDLE, FOLLOWUP, SLEEP };

constexpr uint32_t THINK_MS    = 550;
constexpr uint32_t MAX_USER_MS = MIC_MAX_UTTER_MS + 2000;

bool     audioOk = false, micOk = false;
St       st = St::PASSIVE;
uint32_t stMs = 0, lastActivityMs = 0, nextAlarmCheck = 0;
bool     followup = false;          // WAIT_REPLY: no hace falta decir "Jivo"
bool     userTalkingFollowup = false;
bool     fromSleep = false;

constexpr int MAX_STEPS = 24;   // el guion de aprender el nombre tiene 17 pasos
Step     script[MAX_STEPS];
int      nSteps = 0, stepIdx = 0;
bool     stepStarted = false, heard = false, enrollOk = false, ringing = false;
After    after = After::FOLLOWUP;
uint32_t stepMs = 0;
int      enrollGood = 0;

int      storyIdx = 0, riddleIdx = 0;
audio::Clip utter{nullptr, 0, ""};

void go(St s, Expression e, uint32_t now) { st = s; stMs = now; setExpression(e); }

void run(std::initializer_list<Step> steps, After a = After::FOLLOWUP) {
    nSteps = 0;
    for (const Step& s : steps) if (nSteps < MAX_STEPS) script[nSteps++] = s;
    stepIdx = 0; stepStarted = false; heard = false; after = a;
    st = St::SCRIPT; stMs = millis(); lastActivityMs = stMs;
}

// ------------------------------ Actividades locales ---------------------------
// Sin IA real NO se finge una charla (antes respondia frases al azar como si
// hubiera entendido): se dice la verdad y se ofrecen los juegos sin internet.
// El aviso hablado, como mucho una vez por minuto; si no, solo la carita.
void localReply() {
    static uint32_t lastNotice = 0;
    const uint32_t now = millis();
    Serial.printf("[CHAT] sin IA (%s): no invento una respuesta\n", net::connected() ? "el servidor no responde" : "sin WiFi");
    if (lastNotice && now - lastNotice < 60000) { run({ pause(SAD, 900) }, After::IDLE); return; }
    lastNotice = now;
    run({ pause(SAD, 400), say(CLIP_SIN_INTERNET, Mood::CARING) }, After::IDLE);
}

void startStory() {
    const audio::Clip& story = *STORIES[storyIdx];
    storyIdx = (storyIdx + 1) % N_STORIES;
    run({ pause(HAPPY, 300), say(CLIP_CUENTO_INTRO, Mood::HAPPY), pause(IDLE, 400),
          say(story, Mood::CALM), pause(LOVE, 1500), say(CLIP_CUENTO_FIN, Mood::CURIOUS) });
}

void startRiddle() {
    const int i = riddleIdx;
    riddleIdx = (riddleIdx + 1) % N_RIDDLES;
    run({ pause(SURPRISED, 400), say(CLIP_ADIV_INTRO, Mood::EXCITED), say(*RIDDLE_Q[i], Mood::CURIOUS), listen(6500),
          say(CLIP_ADIV_PISTA, Mood::CURIOUS, true), listen(4500, true), pause(THINKING, 800),
          say(*RIDDLE_A[i], Mood::EXCITED), pause(CELEBRATE, 1500) });
}

void startSong(const songs::Song& s, const audio::Clip* intro = &CLIP_CANTO_INTRO) {
    Serial.printf("[CHAT] cancion: %s\n", s.title);
    if (intro) run({ pause(HAPPY, 300), say(*intro, Mood::EXCITED), melody(s), pause(CELEBRATE, 1500), say(CLIP_CANTO_FIN, Mood::HAPPY) });
    else       run({ melody(s), pause(CELEBRATE, 1500), say(CLIP_CANTO_FIN, Mood::HAPPY) });
}

void startEnroll() {
    Serial.println(F("[CHAT] aprendiendo mi nombre: di \"Jivo\" despues de cada pitido"));
    enrollGood = 0;
    run({ pause(HAPPY, 300), say(CLIP_ENROLL_INTRO, Mood::EXCITED),
          tone(), enroll(), say(CLIP_ENROLL_OTRA, Mood::HAPPY),
          tone(), enroll(), say(CLIP_ENROLL_OTRA, Mood::HAPPY),
          tone(), enroll(), say(CLIP_ENROLL_OTRA, Mood::HAPPY),
          tone(), enroll(), say(CLIP_ENROLL_OTRA, Mood::HAPPY),
          tone(), enroll(), saveKws() }, After::IDLE);
}

void startClaps(uint8_t n) {
    Serial.printf("[CHAT] %u palmada%s\n", n, n == 1 ? "" : "s");
    if (n == 1)      startStory();
    else if (n == 2) startRiddle();
    else if (n == 3) startSong(songs::star());
    else if (n == 4) startEnroll();
    else run({ pause(SURPRISED, 600), say(CLIP_MUCHAS_PALMADAS, Mood::EXCITED), say(CLIP_MENU, Mood::EXCITED) });
}

void startAlarmRing(const String& label, bool isTimer) {
    Serial.printf("[ALARMA] sonando: %s\n", label.c_str());
    audio::stop();
    ringing = true;
    const audio::Clip& c = isTimer ? CLIP_TIEMPO : CLIP_ALARMA;
    run({ pause(SURPRISED, 300), melody(songs::alarm()), say(c, Mood::EXCITED), listen(1500),
          melody(songs::alarm()), say(c, Mood::EXCITED), listen(1500),
          melody(songs::alarm()), melody(songs::alarm()), say(c, Mood::EXCITED), listen(2500) }, After::IDLE);
}

// ------------------------------ IA ---------------------------------------------
bool aiResultReady = false, aiSpeakShown = false;
bool earlyChecked = false, earlyWake = false;
bool streaming = false;   // la frase en curso se esta enviando en directo a la IA
bool pendingStream = false;  // tras interrumpir: enviar en directo en cuanto la IA quede libre

void stopStreaming() {
    pendingStream = false;
    if (streaming) { ai::streamCancel(); streaming = false; }
}

void askAi(const audio::Clip& u) {
    if (!ai::ask(u.samples, u.count)) {
        // Ocupada con la frase anterior no es "sin internet": no se dice nada falso
        if (ai::busy()) { Serial.println(F("[CHAT] la IA sigue con la frase anterior: esta se ignora")); go(St::PASSIVE, IDLE, millis()); return; }
        localReply();
        return;
    }
    aiResultReady = false; aiSpeakShown = false;
    go(St::AI_WAIT, THINKING, millis());
    Serial.printf("[CHAT] pensando con la IA (%.1f s de audio)...\n", u.count / 16000.f);
}

// Audio de la biblioteca del servidor (musica, animal, efecto). La cara la
// pone el servidor; al terminar, Jivo escucha la respuesta del nino.
bool musicDone = false;
char musicPending[40] = "";   // la IA aun estaba ocupada: se pide en cuanto quede libre
void startMusic(const char* id, uint32_t now) {
    Serial.printf("[CHAT] audio: %s\n", id);
    musicDone = false;
    musicPending[0] = 0;
    if (!ai::playMusic(id)) {
        if (!ai::busy()) { followup = true; go(St::WAIT_REPLY, LISTENING, now); return; }
        strncpy(musicPending, id, sizeof(musicPending) - 1);
        musicPending[sizeof(musicPending) - 1] = 0;
    }
    go(St::MUSIC, HAPPY, now);
}

// La IA termino y su voz ya acabo de sonar: hacer lo que pidieron.
void finishAi(uint32_t now) {
    const ai::Result& r = ai::result();
    if (!r.audio && r.song.isEmpty() && !r.stop) {
        Serial.printf("[CHAT] IA sin respuesta (%s)\n", r.error.length() ? r.error.c_str() : "vacia");
        const audio::Clip& c = r.error == "limite" ? CLIP_CANSADO
                             : (r.error == "sin_red" || r.error.startsWith("conexion") || r.error == "envio") ? CLIP_SIN_INTERNET
                             : CLIP_NO_ENTENDI;
        // No entendio: duda amable (CONFUSED). Sin red o sin saldo: carita triste.
        run({ pause(&c == &CLIP_NO_ENTENDI ? CONFUSED : SAD, 700), say(c, Mood::CARING) });
        return;
    }
    if (r.stop)            { go(St::PASSIVE, HAPPY, now); return; }
    if (r.song.length())   { startSong(songs::byId(r.song.c_str()), r.audio ? nullptr : &CLIP_CANTO_INTRO); return; }
    if (r.music.length())  { startMusic(r.music.c_str(), now); return; }
    if (r.sleep)           { lastActivityMs = now; go(St::SLEEP, SLEEPING, now); ai::endSession(); return; }
    lastActivityMs = now;
    if (r.celebrate) { run({ pause(EXCITED, 1800) }); return; }   // confeti y luego escucha la respuesta
    followup = true;
    go(St::WAIT_REPLY, LISTENING, now);
}

// Que hacer con una frase terminada (voz real)
void onPhrase(uint32_t now, bool isFollowup) {
    if (!mic::lastUtterance(utter)) { go(St::PASSIVE, IDLE, now); return; }

    if (!isFollowup && kws::count() >= 2 && !earlyWake) {
        float score; size_t endS;
        const bool ok = kws::match(utter.samples, utter.count, score, endS);
        Serial.printf("[KWS] \"Jivo\"? distancia %.2f (umbral %.2f) -> %s\n", score, kws::threshold(), ok ? "SI" : "no");
        if (!ok) { if (fromSleep) go(St::SLEEP, SLEEPING, now); else go(St::PASSIVE, IDLE, now); return; }
        const bool hasCommand = utter.count > endS + 16000 * 7 / 10;   // sigue >0.7 s tras "Jivo"
        if (!hasCommand) {
            run({ pause(SURPRISED, 250), say(fromSleep ? CLIP_DESPIERTO : CLIP_WAKE_REPLY, Mood::HAPPY) });
            return;
        }
    }
    if (fromSleep && kws::count() < 2 && !ai::available()) { run({ pause(SURPRISED, 600), say(CLIP_DESPIERTO, Mood::EXCITED) }); return; }
    if (ai::available()) askAi(utter);
    else { go(St::THINK_LOCAL, THINKING, now); }
}

// ------------------------------ Motor de guion --------------------------------
void stepStart(Step& s, uint32_t now) {
    stepStarted = true; stepMs = now;
    switch (s.kind) {
        case Step::PAUSE: setExpression(s.expr); break;
        case Step::SAY:
            face::setSpeakingMood(s.mood);
            if (!audio::playClip(*s.clip)) break;
            setExpression(SPEAKING);
            Serial.printf("[CHAT] Jivo dice: \"%.80s%s\"\n", s.clip->text, strlen(s.clip->text) > 80 ? "..." : "");
            break;
        case Step::MELODY:
            face::setSpeakingMood(Mood::EXCITED);
            audio::playMelody(s.song->notes, s.song->count);
            setExpression(SPEAKING);
            break;
        case Step::TONE:   audio::playTone(988, 140, -12.f); setExpression(LISTENING); break;
        case Step::LISTEN:
        case Step::ENROLL: setExpression(LISTENING); heard = false; enrollOk = false; break;
        case Step::SAVE_KWS:
            kws::save();
            Serial.printf("[KWS] %d ejemplos buenos en esta sesion, %d en total\n", enrollGood, kws::count());
        {
            const bool ok = kws::count() >= 2;
            const int  k  = stepIdx + 1 < MAX_STEPS - 1 ? stepIdx + 1 : MAX_STEPS - 2;
            script[k]     = say(ok ? CLIP_ENROLL_OK : CLIP_ENROLL_FALLO, ok ? Mood::EXCITED : Mood::CARING);
            script[k + 1] = pause(ok ? CELEBRATE : SAD, 1500);
            if (k + 2 > nSteps) nSteps = k + 2;
        }
            break;
    }
}

bool stepDone(const Step& s, uint32_t now) {
    const uint32_t el = now - stepMs;
    switch (s.kind) {
        case Step::PAUSE:    return el >= s.ms;
        case Step::SAY:
        case Step::MELODY:
        case Step::TONE:     return el > 150 && !audio::isPlaying();
        case Step::LISTEN:   return el >= s.ms || (heard && !mic::voiceActive());
        case Step::ENROLL:   return el >= s.ms || enrollOk;
        case Step::SAVE_KWS: return true;
    }
    return true;
}

void scriptUpdate(uint32_t now) {
    while (stepIdx < nSteps) {
        Step& s = script[stepIdx];
        if (!stepStarted) {
            if (s.onlyIfSilent && heard) { ++stepIdx; continue; }
            stepStart(s, now);
        }
        if (!stepDone(s, now)) return;
        ++stepIdx; stepStarted = false;
    }
    ringing = false;
    lastActivityMs = now;
    if (after == After::SLEEP)         go(St::SLEEP, SLEEPING, now);
    else if (after == After::FOLLOWUP) { followup = true; go(St::WAIT_REPLY, LISTENING, now); }
    else                               go(St::PASSIVE, IDLE, now);
}

// ------------------------------ Microfono -------------------------------------
// Hablaron encima de Jivo: se calla y escucha (la frase ya empezo hace 300 ms).
// Se trata como una respuesta: no hace falta decir "Jivo".
void onBargeIn(const mic::Event& e, uint32_t now) {
    Serial.printf("[CHAT] me interrumpiste (+%.0f dB sobre mi eco): te escucho\n", e.aboveDb);
    if (st == St::AI_WAIT) ai::interrupt();
    else { nSteps = 0; audio::stop(); }
    userTalkingFollowup = true; fromSleep = false;
    earlyChecked = true; earlyWake = false;
    streaming = false; pendingStream = ai::available();
    setExpression(LISTENING);
    st = St::USER_TALKING; stMs = now;
}

void handleMic(uint32_t now) {
    mic::Event e;
    while (mic::poll(e)) {
        lastActivityMs = now;
        switch (st) {
            case St::PASSIVE:
            case St::WAIT_REPLY:
            case St::SLEEP:
                if (e.type == mic::EventType::SPEECH_START) {
                    userTalkingFollowup = st == St::WAIT_REPLY;
                    fromSleep = st == St::SLEEP;
                    earlyChecked = false; earlyWake = false;
                    // Sin "Jivo" que esperar: la voz va a la IA mientras se habla
                    streaming = (userTalkingFollowup || kws::count() < 2) && ai::available() &&
                                ai::streamStart(mic::phraseStartPos());
                    if (!fromSleep) setExpression(LISTENING);
                    st = St::USER_TALKING; stMs = now;
                } else if (e.type == mic::EventType::CLAPS) {
                    startClaps(e.count);
                }
                break;

            case St::USER_TALKING:
                if (e.type == mic::EventType::CLAPS) { stopStreaming(); startClaps(e.count); break; }
                if (e.type == mic::EventType::SPEECH_END) {
                    Serial.printf("[CHAT] frase %.1f s | +%.0f dB | variacion %.1f dB%s\n", e.durationMs / 1000.f,
                                  e.aboveDb, e.modDb, e.isSpeech ? "" : " -> no parece voz");
                    if (streaming && e.isSpeech) {   // casi todo ya se envio: solo falta el final
                        streaming = false;
                        ai::streamEnd();
                        aiResultReady = false; aiSpeakShown = false;
                        go(St::AI_WAIT, THINKING, now);
                        Serial.println(F("[CHAT] pensando con la IA (voz enviada en directo)..."));
                        break;
                    }
                    stopStreaming();
                    if (e.isSpeech) onPhrase(now, userTalkingFollowup);
                    else if (fromSleep) go(St::SLEEP, SLEEPING, now);
                    else go(St::PASSIVE, IDLE, now);
                }
                break;

            case St::AI_WAIT:
                if (e.type == mic::EventType::BARGE_IN) onBargeIn(e, now);
                break;

            case St::SCRIPT: {
                const Step& s = script[stepIdx < nSteps ? stepIdx : 0];
                if (ringing && (e.type == mic::EventType::SPEECH_START || e.type == mic::EventType::CLAPS ||
                                e.type == mic::EventType::BARGE_IN)) {
                    Serial.println(F("[ALARMA] apagada"));
                    nSteps = 0; ringing = false; audio::stop();
                    run({ pause(HAPPY, 200), say(CLIP_LISTO, Mood::HAPPY) }, After::IDLE);
                    break;
                }
                if (e.type == mic::EventType::BARGE_IN) {   // no se interrumpe mientras aprende su nombre
                    bool enrolling = false;
                    for (int i = 0; i < nSteps; ++i) enrolling |= script[i].kind == Step::ENROLL;
                    if (!enrolling) onBargeIn(e, now);
                    break;
                }
                if (!stepStarted || e.type != mic::EventType::SPEECH_END || !e.isSpeech) break;
                if (s.kind == Step::LISTEN) { heard = true; Serial.println(F("[CHAT] (te escuche contestar)")); }
                if (s.kind == Step::ENROLL) {
                    audio::Clip c;
                    if (mic::lastUtterance(c) && kws::enroll(c.samples, c.count)) { ++enrollGood; enrollOk = true; }
                }
                break;
            }
            default: break;   // THINK_LOCAL
        }
    }
}

}  // namespace

// =============================================================================
namespace conversation {

void begin(bool aOk, bool mOk) { audioOk = aOk; micOk = mOk; lastActivityMs = millis(); }

void update(uint32_t now) {
    if (micOk) {
        mic::setMuted(audio::isPlaying());     // no oirse a si mismo
        face::setAudioLevel(mic::level01());   // barras de LISTENING = voz real
        handleMic(now);
    }

    // Alarmas y temporizadores (cada 0.5 s)
    if ((int32_t)(now - nextAlarmCheck) >= 0) {
        nextAlarmCheck = now + 500;
        String label; bool isTimer;
        if (!ringing && audioOk && alarms::due(label, isTimer)) startAlarmRing(label, isTimer);
    }

    const uint32_t el = now - stMs;
    switch (st) {
        case St::PASSIVE:
            if (micOk && audioOk && now - lastActivityMs > SLEEP_AFTER_MS) {
                Serial.println(F("[CHAT] me voy a dormir"));
                run({ pause(IDLE, 300), say(CLIP_BUENAS_NOCHES, Mood::CALM) }, After::SLEEP);
            }
            break;
        case St::USER_TALKING:
            if (el > MAX_USER_MS) { stopStreaming(); go(St::PASSIVE, IDLE, now); break; }
            if (pendingStream && !ai::busy()) {   // la IA ya solto la respuesta cortada
                pendingStream = false;
                streaming = ai::streamStart(mic::phraseStartPos());
            }
            // "Jivo" a mitad de frase: abrir la sesion mientras sigue hablando
            if (!earlyChecked && !userTalkingFollowup && el > 1200 && kws::count() >= 2 && ai::available()) {
                earlyChecked = true;
                audio::Clip part;
                float score; size_t endS;
                if (mic::currentPhrase(part) && kws::match(part.samples, part.count, score, endS)) {
                    earlyWake = true;
                    if (!fromSleep) setExpression(SURPRISED);
                    streaming = ai::streamStart(mic::phraseStartPos());
                    Serial.printf("[KWS] \"Jivo\" detectado mientras hablas (%.2f), enviando la voz a la IA\n", score);
                }
            }
            break;
        case St::THINK_LOCAL:  if (el >= THINK_MS) localReply(); break;
        case St::AI_WAIT:
            if (!aiSpeakShown && audio::isPlaying()) { aiSpeakShown = true; setExpression(SPEAKING); }
            if (!aiResultReady && ai::done()) aiResultReady = true;
            if (aiResultReady && !audio::isPlaying()) finishAi(now);
            break;
        case St::SCRIPT:       scriptUpdate(now); break;
        case St::WAIT_REPLY:   if (el >= AI_FOLLOWUP_MS) { followup = false; go(St::PASSIVE, IDLE, now); } break;
        case St::SLEEP:        break;
        case St::MUSIC:
            if (musicPending[0]) {
                if (ai::busy()) { ai::done(); break; }
                ai::done();   // descarta el aviso del trabajo anterior
                if (!ai::playMusic(musicPending)) { go(St::PASSIVE, IDLE, now); break; }
                musicPending[0] = 0;
                break;
            }
            if (!musicDone && ai::done()) musicDone = true;
            if (musicDone && !audio::isPlaying()) { lastActivityMs = now; followup = true; go(St::WAIT_REPLY, LISTENING, now); }
            else if (el > 120000) { ai::interrupt(); go(St::PASSIVE, IDLE, now); }   // nunca se queda colgado
            break;
    }
}

void greet()      { if (audioOk) run({ pause(HAPPY, 300), say(CLIP_HOLA, Mood::HAPPY) }); }

void bootGreeting() {
    if (!audioOk) return;
    if (micOk && kws::count() < 2) run({ pause(HAPPY, 400), say(CLIP_ENROLL_PIDE, Mood::EXCITED) }, After::IDLE);
    else                           run({ pause(HAPPY, 400), say(CLIP_HOLA_AMIGUITO, Mood::HAPPY) }, After::IDLE);
}
void tellStory()  { if (audioOk) startStory(); }
void askRiddle()  { if (audioOk) startRiddle(); }
void sing()       { if (audioOk) startSong(songs::star()); }
void enrollName() { if (audioOk && micOk) startEnroll(); }

void askAiWithSample() {
    if (!ai::available()) { Serial.println(F("[CHAT] IA no disponible (WiFi, hora o clave)")); return; }
    askAi(CLIP_TEST_IA);
}

void replayLastUtterance() {
    if (!micOk || !mic::lastUtterance(utter)) { Serial.println(F("[CHAT] aun no he grabado ninguna frase")); return; }
    run({ say(utter, Mood::NEUTRAL) }, After::IDLE);
}

void playAudio(const char* id) {
    if (!ai::available()) { Serial.println(F("[CHAT] IA no disponible (WiFi, hora o clave)")); return; }
    cancel();
    startMusic(id, millis());
}

void cancel() {
    stopStreaming();
    if (st == St::SCRIPT) audio::stop();
    if (st == St::MUSIC) ai::interrupt();   // corta el audio y avisa al servidor
    nSteps = 0; ringing = false;
    st = St::PASSIVE; stMs = millis(); lastActivityMs = stMs;
}

bool busy() { return st != St::PASSIVE && st != St::SLEEP; }

}  // namespace conversation
