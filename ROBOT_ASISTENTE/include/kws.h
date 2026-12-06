#pragma once
// =============================================================================
//  kws.h - Deteccion de la palabra "Jivo" EN EL ROBOT (sin internet).
//
//  No hay un modelo comercial para un nombre inventado, asi que Jivo aprende
//  su nombre con ejemplos: la familia dice "Jivo" varias veces (tecla e o
//  4 palmadas) y se guardan sus "huellas" de voz (MFCC). Despues, cada frase
//  se compara con esas huellas (DTW). Solo si coincide se envia a la IA:
//  lo demas que se hable en casa no sale del robot.
// =============================================================================

#include <Arduino.h>

namespace kws {

constexpr int MAX_TEMPLATES = 12;

bool begin();                 // monta el almacenamiento y carga las huellas
int  count();                 // huellas guardadas

// Anade una huella con una grabacion de "Jivo" (16 kHz). false si no sirve.
bool enroll(const int16_t* pcm, size_t n);
bool save();                  // guarda y recalcula el umbral
void clear();

// Busca "Jivo" al principio de una frase. score: distancia (menor = mejor).
// endSample: donde termina la palabra (para saber si sigue una orden).
bool match(const int16_t* pcm, size_t n, float& score, size_t& endSample);

float threshold();

}  // namespace kws
