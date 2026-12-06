# =============================================================================
#  empaquetar_clips.py - Lleva las frases pregrabadas a su propia particion.
#
#  Las frases (clips/clip_*.cpp, generadas por generar_voz.ps1) ocupan ~7 MB:
#  dentro del firmware no cabrian dos copias para actualizar por WiFi (OTA).
#  Este script las junta en un archivo que se graba UNA vez en la particion
#  "clips" (tools/subir_clips.ps1); el firmware la lee directamente de la Flash
#  mapeada, igual que antes (sin copiar a RAM).
#
#  Genera:
#    build_clips/clips.bin          cabecera + audio (16 kHz, 16 bit, mono)
#    src/clips_index.cpp            CLIP_<NOMBRE> + tabla de posiciones
#    include/voice_clips_list.h     declaraciones (extern audio::Clip CLIP_...)
#
#  La cabecera lleva una huella (hash) de la tabla: si la particion no
#  corresponde a este firmware, el robot lo avisa y no reproduce basura.
#
#  Uso:  py tools/empaquetar_clips.py
# =============================================================================
import glob
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'clips')
OUT_BIN = os.path.join(ROOT, 'build_clips', 'clips.bin')
OUT_CPP = os.path.join(ROOT, 'src', 'clips_index.cpp')
OUT_H = os.path.join(ROOT, 'include', 'voice_clips_list.h')
HEADER = 16                    # "JVCL", version, numero de clips, huella
PART_SIZE = 0x800000           # tamano de la particion "clips" (partitions_jivo.csv)

DEF_RE = re.compile(r'const audio::Clip (CLIP_\w+) = \{ SAMPLES, (\d+), "(.*)" \};')


def fnv1a(data, h=0x811C9DC5):
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def read_clip(path):
    s = open(path, encoding='utf-8').read()
    m = DEF_RE.search(s)
    if not m:
        sys.exit(f'{path}: no encuentro la definicion CLIP_...')
    name, count, text = m[1], int(m[2]), m[3]
    body = s[s.index('{', s.index('SAMPLES[')) + 1: s.index('};')]
    samples = [int(x) for x in re.findall(r'-?\d+', body)]
    if len(samples) != count:
        sys.exit(f'{path}: {len(samples)} muestras, se esperaban {count}')
    return name, samples, text


def main():
    files = sorted(glob.glob(os.path.join(SRC, 'clip_*.cpp')))
    if not files:
        sys.exit(f'no hay frases en {SRC}')
    clips = [read_clip(f) for f in files]

    table, blobs, off, h = [], [], HEADER, 0x811C9DC5
    for name, samples, text in clips:
        off = (off + 3) & ~3                     # alineado a 4 bytes
        table.append((name, off, len(samples), text))
        h = fnv1a(f'{name}:{off}:{len(samples)};'.encode(), h)
        blobs.append((off, struct.pack(f'<{len(samples)}h', *samples)))
        off += len(samples) * 2
    total = off
    if total > PART_SIZE:
        sys.exit(f'las frases ocupan {total} bytes y la particion {PART_SIZE}')

    data = bytearray(total)
    data[0:HEADER] = struct.pack('<4sIII', b'JVCL', 1, len(clips), h)
    for o, b in blobs:
        data[o:o + len(b)] = b
    os.makedirs(os.path.dirname(OUT_BIN), exist_ok=True)
    open(OUT_BIN, 'wb').write(data)

    cpp = ['// GENERADO por tools/empaquetar_clips.py - no editar a mano.',
           '// El audio esta en la particion "clips" (build_clips/clips.bin); aqui solo',
           '// hay nombres, tamanos y posiciones. voice_clips.cpp rellena los punteros.',
           '#include "voice_clips.h"', '']
    for name, o, n, text in table:
        cpp.append(f'audio::Clip {name} = {{ nullptr, 0, "{text}" }};')
    cpp += ['', '// extern: en C++ las constantes globales son locales al archivo sin el', 'extern const audio::ClipEntry CLIP_TABLE[] = {']
    cpp += [f'    {{ &{name}, {o}, {n} }},' for name, o, n, text in table]
    cpp += ['};', f'extern const size_t   CLIP_TABLE_N   = {len(table)};',
            f'extern const uint32_t CLIP_PACK_HASH = 0x{h:08X}u;',
            f'extern const uint32_t CLIP_PACK_SIZE = {total}u;', '']
    open(OUT_CPP, 'w', encoding='utf-8', newline='\n').write('\n'.join(cpp))

    hdr = ['// GENERADO por tools/empaquetar_clips.py - no editar a mano.', '#pragma once']
    for name, o, n, text in table:
        t = text if len(text) <= 60 else text[:57] + '...'
        hdr.append(f'extern audio::Clip {name + ";":<22} // {t}')
    open(OUT_H, 'w', encoding='utf-8', newline='\n').write('\n'.join(hdr) + '\n')

    print(f'{len(clips)} frases, {total / 1048576:.2f} MB -> {OUT_BIN} (huella 0x{h:08X})')


if __name__ == '__main__':
    main()
