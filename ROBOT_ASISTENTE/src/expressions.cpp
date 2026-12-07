#include "expressions.h"

// Paleta
//   Turquesa principal  : 32, 224, 255
//   Celeste brillante   : 90, 236, 255
//   Azul suave (triste) : 70, 150, 255
//   Rosa (carino)       : 255, 92, 170
//   Ambar (error)       : 255, 176, 48   <- calido y amable, nunca rojo

//                       eyeW  eyeH  rad  lidIn lidOut lidBot offY  spc   heart sleep glint   r    g    b
static const ExpressionDef DEFS[EXPRESSION_COUNT] = {
    // IDLE: rostro normal, mirada curiosa, parpadeo natural
    { "IDLE",      { 56,   64,   18,  0.00f, 0.00f, 0.00f,  0,   104,  0,    0,    1,    32, 224, 255 },
      GazeMode::WANDER,   0.80f, true,  2500, 6000, 9.f },

    // HAPPY: ojos en arco sonriente "^ ^", rebote y mejillas
    { "HAPPY",     { 60,   60,   24,  0.00f, 0.00f, 0.58f, -2,   106,  0,    0,    0,    90, 236, 255 },
      GazeMode::CENTER,   0.30f, true,  3000, 7000, 10.f },

    // LISTENING: ojos grandes y atentos, cabeza "ladeada", barras de sonido
    { "LISTENING", { 58,   70,   20,  0.00f, 0.00f, 0.00f, -6,   104,  0,    0,    1,    20, 210, 255 },
      GazeMode::FOCUS,    0.15f, true,  3500, 7000, 9.f },

    // THINKING: ojos entornados mirando arriba, puntos "..."
    { "THINKING",  { 54,   58,   16,  0.30f, 0.16f, 0.00f, -4,   104,  0,    0,    1,    20, 196, 255 },
      GazeMode::THINK,    0.80f, true,  2000, 4500, 8.f },

    // SPEAKING: ojos amables (ligera sonrisa) y boca animada
    { "SPEAKING",  { 56,   60,   18,  0.00f, 0.00f, 0.20f, -10,  104,  0,    0,    1,    32, 224, 255 },
      GazeMode::WANDER,   0.35f, true,  2500, 5000, 10.f },

    // SURPRISED: ojos muy grandes y redondos, "pop", boquita en "o"
    { "SURPRISED", { 66,   82,   32,  0.00f, 0.00f, 0.00f, -8,   110,  0,    0,    1,   120, 240, 255 },
      GazeMode::CENTER,   0.10f, true,  5000, 9000, 16.f },

    // SLEEPING: ojos cerrados en arco, respiracion lenta y "z z z"
    { "SLEEPING",  { 50,    6,    3,  0.00f, 0.00f, 0.00f,  8,   104,  0,    1,    0,    10, 120, 150 },
      GazeMode::CENTER,   0.00f, false, 9000, 9000, 4.f },

    // SAD: parpado exterior caido, mirada abajo, lagrimita suave
    { "SAD",       { 54,   58,   18,  0.04f, 0.40f, 0.00f,  6,   102,  0,    0,    1,    70, 150, 255 },
      GazeMode::DOWN,     0.25f, true,  3000, 6000, 6.f },

    // LOVE: los ojos se transforman en corazones que laten
    { "LOVE",      { 56,   64,   18,  0.00f, 0.00f, 0.00f, -2,   108,  1,    0,    0,   255,  92, 170 },
      GazeMode::CENTER,   0.10f, false, 9000, 9000, 8.f },

    // ERROR: color ambar, ojos asimetricos "confundidos" y un "?" flotando
    { "ERROR",     { 54,   58,   16,  0.10f, 0.00f, 0.00f,  0,   104,  0,    0,    1,   255, 176,  48 },
      GazeMode::CONFUSED, 0.35f, true,  2000, 4000, 8.f },

    // CONFUSED: "no te entendi". Un parpado inclinado (ceja levantada), el otro
    // ojo mas pequeno, mirada de lado a lado y un "?" que se balancea. Color
    // normal: es una duda amable, no un error.
    { "CONFUSED",  { 56,   64,   18,  0.22f, 0.00f, 0.00f, -2,   104,  0,    0,    1,    32, 224, 255 },
      GazeMode::CONFUSED, 0.45f, true,  1800, 3500, 9.f },

    // CELEBRATE: ojos "^ ^" grandes y brillantes, saltos y confeti de colores
    { "CELEBRATE", { 64,   66,   26,  0.00f, 0.00f, 0.60f, -6,   110,  0,    0,    0,   110, 240, 255 },
      GazeMode::CENTER,   0.20f, true,  3000, 6000, 12.f },

    // CONNECTING: buscando el WiFi. Ojos algo entornados que recorren de lado a
    // lado y un simbolo de WiFi cuyas ondas se llenan una a una
    { "CONNECTING",{ 52,   56,   16,  0.10f, 0.10f, 0.00f, -6,   104,  0,    0,    1,    90, 236, 255 },
      GazeMode::SCAN,     0.70f, true,  2500, 5000, 8.f },
};

const ExpressionDef& expressionDef(Expression e) {
    if (e >= EXPRESSION_COUNT) e = IDLE;
    return DEFS[e];
}

const char* expressionName(Expression e) { return expressionDef(e).name; }
