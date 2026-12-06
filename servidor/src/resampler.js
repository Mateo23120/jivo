// Remuestreo continuo (streaming) de PCM16 mono con sinc + ventana Blackman.
// Mismo metodo que el firmware (ai.cpp), ahora en el servidor: 16k <-> 24k.
export class Resampler {
  constructor(inRate, outRate, half = 16) {
    this.step = inRate / outRate; // muestras de entrada por muestra de salida
    this.fc = 0.45 * Math.min(1, outRate / inRate); // corte, normalizado a la frecuencia de entrada
    this.H = half;
    this.hist = new Float32Array(2 * half);
    this.pos = half; // latencia de H muestras de entrada
  }

  process(input) {
    const H = this.H;
    const total = 2 * H + input.length;
    const work = new Float32Array(total);
    work.set(this.hist, 0);
    for (let i = 0; i < input.length; i++) work[2 * H + i] = input[i];

    const out = [];
    let pos = this.pos;
    while (pos + H < total) {
      const c0 = Math.floor(pos);
      let acc = 0;
      let ws = 0;
      for (let k = c0 - H + 1; k <= c0 + H; k++) {
        const d = pos - k;
        const u = 2 * this.fc * d;
        const s = Math.abs(u) < 1e-9 ? 1 : Math.sin(Math.PI * u) / (Math.PI * u);
        const w = 0.42 + 0.5 * Math.cos((Math.PI * d) / H) + 0.08 * Math.cos((2 * Math.PI * d) / H);
        acc += work[k] * s * w;
        ws += s * w;
      }
      const v = ws !== 0 ? acc / ws : 0;
      out.push(v > 32767 ? 32767 : v < -32768 ? -32768 : Math.round(v));
      pos += this.step;
    }
    this.hist = work.slice(total - 2 * H);
    this.pos = pos - (total - 2 * H);
    return Int16Array.from(out);
  }
}

// Buffer de bytes PCM16LE <-> Int16Array (copia: el Buffer puede no estar alineado)
export function bytesToPcm(buf) {
  const n = buf.length >> 1;
  const out = new Int16Array(n);
  for (let i = 0; i < n; i++) out[i] = buf.readInt16LE(2 * i);
  return out;
}

export function pcmToBytes(pcm) {
  const b = Buffer.alloc(pcm.length * 2);
  for (let i = 0; i < pcm.length; i++) b.writeInt16LE(pcm[i], 2 * i);
  return b;
}
