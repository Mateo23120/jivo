// Revision de textos con la API de moderacion de OpenAI.
// Si la moderacion falla (red, cupo), no bloquea la conversacion: devuelve no marcado.
export async function moderate(cfg, text) {
  try {
    const r = await fetch(cfg.moderationUrl, {
      method: 'POST',
      headers: { Authorization: `Bearer ${cfg.apiKey}`, 'Content-Type': 'application/json' },
      body: JSON.stringify({ model: 'omni-moderation-latest', input: text }),
      signal: AbortSignal.timeout(5000),
    });
    if (!r.ok) return { flagged: false, categories: [] };
    const res = (await r.json()).results?.[0];
    if (!res) return { flagged: false, categories: [] };
    const categories = Object.entries(res.categories || {})
      .filter(([, v]) => v)
      .map(([k]) => k);
    return { flagged: !!res.flagged, categories };
  } catch {
    return { flagged: false, categories: [] };
  }
}
