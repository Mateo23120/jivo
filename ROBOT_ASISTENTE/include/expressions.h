#pragma once
// =============================================================================
//  expressions.h - Catalogo de expresiones.
//
//  Cada expresion se describe con DATOS (forma de ojos, color, parpadeo,
//  comportamiento de la mirada). El motor (face.cpp) interpola suavemente
//  entre la forma actual y la de destino, y anade las animaciones propias de
//  cada expresion (rebote, latido, "zzz", boca, etc.).
// =============================================================================

#include <stdint.h>

enum Expression : uint8_t {
    IDLE = 0,
    HAPPY,
    LISTENING,
    THINKING,
    SPEAKING,
    SURPRISED,
    SLEEPING,
    SAD,
    LOVE,
    ERROR,
    CONFUSED,    // no entendio: ceja levantada, cabeza ladeada y "?" (turquesa, no es un fallo)
    CELEBRATE,   // celebracion: ojos sonrientes, saltos y confeti
    CONNECTING,  // buscando WiFi: mirada que recorre de lado a lado y ondas de WiFi que se llenan
    EXPRESSION_COUNT,

    EXCITED = CELEBRATE,   // otro nombre de la celebracion (ganar un juego, un logro)
};

// Comportamiento de la mirada.
enum class GazeMode : uint8_t {
    WANDER,     // mira alrededor con movimientos sacadicos naturales
    CENTER,     // mira al frente (micro-movimientos)
    FOCUS,      // atento al frente, ligeramente hacia arriba
    THINK,      // mira hacia arriba, de un lado a otro
    DOWN,       // mira hacia abajo
    CONFUSED,   // alterna izquierda / derecha
    SCAN,       // recorre suave de lado a lado, algo arriba (buscando senal)
};

// Parametros numericos interpolables de la cara (todos en pixeles o 0..1).
struct FaceShape {
    float eyeW;      // ancho del ojo
    float eyeH;      // alto del ojo
    float radius;    // radio de las esquinas
    float lidIn;     // parpado superior, lado interior (0..1 del alto)
    float lidOut;    // parpado superior, lado exterior (0..1 del alto)
    float lidBot;    // corte inferior en arco -> ojo sonriente (0..1)
    float offY;      // desplazamiento vertical de los ojos
    float spacing;   // distancia entre centros de los ojos
    float heart;     // 0 = ojo normal, 1 = corazon
    float sleep;     // 0 = ojo normal, 1 = ojo cerrado en arco
    float glint;     // brillo blanco del ojo (0..1)
    float r, g, b;   // color del ojo (0..255)
};

struct ExpressionDef {
    const char* name;
    FaceShape   shape;
    GazeMode    gaze;
    float       gazeRange;   // amplitud de la mirada (0..1)
    bool        blink;       // parpadeo automatico
    uint16_t    blinkMin;    // ms
    uint16_t    blinkMax;    // ms
    float       morphRate;   // velocidad de transicion hacia esta expresion
};

const ExpressionDef& expressionDef(Expression e);
const char*          expressionName(Expression e);
