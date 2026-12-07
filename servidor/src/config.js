// Configuracion del servidor, leida de variables de entorno (.env).
const env = process.env;

function parseTokens(s) {
  // "jivo1:tokA,jivo2:tokB" -> [{ id, token }]
  return (s || '')
    .split(',')
    .map((p) => p.trim())
    .filter(Boolean)
    .map((p) => {
      const i = p.indexOf(':');
      return i > 0 ? { id: p.slice(0, i), token: p.slice(i + 1) } : null;
    })
    .filter((t) => t && t.token.length >= 16);
}

export function loadConfig(over = {}) {
  const c = {
    port: Number(env.PORT || 8080),
    apiKey: env.OPENAI_API_KEY || '',
    model: env.OPENAI_MODEL || 'gpt-realtime-2.1-mini',
    voice: env.OPENAI_VOICE || 'marin',
    transcribeModel: env.TRANSCRIBE_MODEL || 'gpt-4o-mini-transcribe',
    realtimeUrl: env.OPENAI_REALTIME_URL || 'wss://api.openai.com/v1/realtime',
    moderationUrl: env.OPENAI_MODERATION_URL || 'https://api.openai.com/v1/moderations',
    moderation: (env.MODERATION ?? '1') !== '0',
    logTranscripts: env.LOG_TRANSCRIPTS === '1',
    // Confianza media de la transcripcion (0..1) por debajo de la cual el turno se toma por ruido
    minConfidence: Number(env.MIN_CONFIDENCE ?? 0.6),
    devices: parseTokens(env.DEVICE_TOKENS),
    sessionIdleMs: Number(env.SESSION_IDLE_MS || 300000),
    // Lo hablado (solo texto, en RAM) se recuerda este tiempo para seguir la charla si la sesion se reabre
    memoryMs: Number(env.MEMORY_MS || 600000),
    memoryTurns: Number(env.MEMORY_TURNS || 16),
    sessionMaxMs: 55 * 60 * 1000, // OpenAI corta a los 60 min
    toolTimeoutMs: 4000,
    maxTurnAudioMs: 60000, // una frase del nino de mas de 60 s se corta
    ...over,
  };
  return c;
}
