// Catalogo de actividades de Jivo.
//
// Cada actividad es un objeto con DATOS (no respuestas fijas): la IA recibe sus
// reglas al empezarla y genera el contenido nuevo cada vez (cuentos, preguntas,
// retos). El servidor lleva los puntos, las rondas y la dificultad (motor.js).
//
// Para agregar una actividad: añade un objeto a la lista que toque. Nada mas.
//   id         unico, sin espacios (lo usa la IA en empezar_actividad)
//   nombre     como se le dice al nino
//   pedidos    formas en que un nino podria pedirla (orientan a la IA, no son comandos)
//   reglas     como se desarrolla, en pocas frases
//   puntos     true = hay preguntas con respuesta correcta: se anotan y se puntua
//   rondas     cuantas preguntas o partes dura (el nino puede pedir mas o menos)
//   audios     categorias de audios.js que puede usar (sonidos de animales, efectos...)

const CUENTO =
  'Cuento original, nuevo cada vez, con final feliz y sin miedo ni violencia. Cuéntalo por partes de 3 a 5 frases con voz expresiva; ' +
  'cada parte termina en un momento emocionante con una pregunta o dejando que el niño decida. Usa sus ideas. ' +
  'Recuerda personajes, nombres y lo que ya pasó. Solo al final di "Y colorín colorado, este cuento se ha acabado" y llama a terminar_actividad.';

const JUEGO =
  'Explica de qué se trata el juego en una frase sencilla (lo que tiene que hacer el niño, no estas instrucciones) y haz la primera pregunta en la misma respuesta. Una pregunta a la vez. ' +
  'Después de cada respuesta del niño: comenta en una frase (si falla la primera vez, da una pista sobre LA MISMA pregunta, sin cambiar la respuesta, y deja que lo intente otra vez) ' +
  'y lanza la siguiente pregunta. Llama a anotar_respuesta cada vez que el niño responda una pregunta (no por las pistas). ' +
  'Usa el nivel que te indique el sistema para la dificultad.';

const LECCION =
  'Mini clase de 3 o 4 pasos: una idea sencilla con un ejemplo de la vida diaria, luego una pregunta corta para ver si entendió, ' +
  'y así hasta terminar. Las preguntas de comprobación se anotan con anotar_respuesta. Al final resume en una frase lo aprendido, ' +
  'felicítalo y llama a terminar_actividad.';

const DINAMICA =
  'Actividad sin respuestas correctas: lo importante es imaginar y participar. Propón el reto en una o dos frases, ' +
  'celebra cada idea del niño con entusiasmo concreto y súmale algo tuyo para seguir. Dura unas 4 vueltas; luego ciérrala con una frase y terminar_actividad.';

export const CATEGORIAS = {
  cuentos: 'Cuentos e historias',
  juegos: 'Juegos',
  educacion: 'Aprender',
  musica: 'Música y sonidos',
  dinamicas: 'Imaginación y creatividad',
};

export const ACTIVIDADES = [
  // ------------------------------- CUENTOS --------------------------------
  { id: 'cuento_infantil', categoria: 'cuentos', nombre: 'Cuento infantil', pedidos: ['cuéntame un cuento', 'un cuento para dormir'], rondas: 4, reglas: CUENTO },
  { id: 'cuento_aventuras', categoria: 'cuentos', nombre: 'Cuento de aventuras', pedidos: ['un cuento de aventuras', 'de piratas', 'de exploradores'], rondas: 4, reglas: `${CUENTO} Es una aventura: un viaje, un mapa, un reto que resolver con valentía e ingenio.` },
  { id: 'cuento_animales', categoria: 'cuentos', nombre: 'Cuento de animales', pedidos: ['un cuento de animales', 'de un perrito', 'de la selva'], rondas: 4, reglas: `${CUENTO} Los protagonistas son animales; incluye un dato real y curioso sobre alguno.`, audios: ['animales'] },
  { id: 'cuento_espacio', categoria: 'cuentos', nombre: 'Cuento de ciencia ficción', pedidos: ['un cuento del espacio', 'de robots', 'de planetas'], rondas: 4, reglas: `${CUENTO} Ciencia ficción para niños: naves, planetas, robots amables; mete un dato real del espacio.`, audios: ['efectos'] },
  { id: 'cuento_moraleja', categoria: 'cuentos', nombre: 'Cuento con moraleja', pedidos: ['un cuento que enseñe algo', 'una fábula'], rondas: 4, reglas: `${CUENTO} Tiene una enseñanza (compartir, decir la verdad, ser paciente...). Al final pregúntale qué aprendió y di la moraleja en una frase.` },
  { id: 'historia_interactiva', categoria: 'cuentos', nombre: 'Historia interactiva', pedidos: ['inventemos un cuento juntos', 'yo te digo los personajes'], rondas: 5, reglas: `${CUENTO} Se construye entre los dos: tú cuentas una parte y el niño añade lo que pasa después, y tú sigues desde su idea.` },
  { id: 'elige_tu_camino', categoria: 'cuentos', nombre: 'Elige tu camino', pedidos: ['un cuento donde yo elijo', 'una historia de elegir'], rondas: 5, reglas: `${CUENTO} En cada parte ofrece exactamente dos caminos ("¿abres la puerta roja o la azul?") y sigue el que elija. Todos los caminos acaban bien.` },

  // -------------------------------- JUEGOS --------------------------------
  {
    id: 'adivinanzas', categoria: 'juegos', nombre: 'Adivinanzas', pedidos: ['dime una adivinanza', 'adivinanzas'], puntos: true, rondas: 5,
    reglas: `${JUEGO} Usa solo adivinanzas clásicas que sabes que tienen sentido (no las inventes), por ejemplo: "Blanco por dentro, verde por fuera; si quieres que te lo diga, espera" (la pera); "Tiene dientes y no come, tiene barba y no es hombre" (el ajo); "Vuela sin alas, silba sin boca, pega sin manos y no se ve" (el viento); "Tengo agujas y no sé coser, tengo números y no sé leer" (el reloj); "Salgo de la sala, voy a la cocina, meneando la cola como una gallina" (la escoba); "Una señorita muy aseñorada, siempre va en coche y siempre está mojada" (la lengua). Compara su respuesta con la correcta antes de felicitar.`,
  },
  { id: 'reto_matematicas', categoria: 'juegos', nombre: 'Reto de matemáticas', pedidos: ['juguemos a las sumas', 'hazme cuentas', 'un reto de números'], puntos: true, rondas: 5, reglas: `${JUEGO} Nivel 1: sumas hasta 10. Nivel 2: sumas y restas hasta 20. Nivel 3: hasta 50 y dobles. Nivel 4: tablas de multiplicar del 2 al 5. Nivel 5: tablas hasta el 10 y problemas cortos. Calcula con cuidado antes de decir si está bien.` },
  { id: 'memoria', categoria: 'juegos', nombre: 'Juego de memoria', pedidos: ['juguemos a la memoria', 'a recordar cosas'], puntos: true, rondas: 5, reglas: `${JUEGO} Dices una lista de palabras (nivel 1: 3 palabras; cada nivel, una más) y el niño la repite en el mismo orden. Variante: "fui al mercado y compré...", añadiendo una cosa por turno.` },
  { id: 'cultura_general', categoria: 'juegos', nombre: 'Cultura general', pedidos: ['hazme preguntas', 'un juego de preguntas', 'trivia'], puntos: true, rondas: 5, reglas: `${JUEGO} Preguntas variadas (animales, planetas, el cuerpo, países, inventos) adecuadas a su edad, con respuesta clara. Tras cada respuesta, un dato curioso en una frase.` },
  { id: 'verdadero_falso', categoria: 'juegos', nombre: 'Verdadero o falso', pedidos: ['verdadero o falso', 'dime si es cierto'], puntos: true, rondas: 6, reglas: `${JUEGO} Dices una afirmación sorprendente y el niño dice si es verdadera o falsa; luego explicas por qué en una frase. Mezcla verdaderas y falsas.` },
  { id: 'adivina_animal', categoria: 'juegos', nombre: 'Adivina el animal', pedidos: ['adivina el animal', '¿qué animal soy?'], puntos: true, rondas: 5, audios: ['animales'], reglas: `${JUEGO} Describe un animal con pistas, de la más difícil a la más fácil, hasta que lo adivine. A veces, en lugar de pistas, usa su sonido: di solo "¡Escucha este sonido!" y llama a reproducir_audio con ese animal (sin decir cuál es); cuando el niño responda, le dices si acertó. Solo los animales de la lista.` },
  { id: 'adivina_personaje', categoria: 'juegos', nombre: 'Adivina el personaje', pedidos: ['adivina el personaje', 'adivina quién es'], puntos: true, rondas: 5, reglas: `${JUEGO} Personajes de cuentos clásicos (Caperucita, Pinocho, los tres cerditos, Cenicienta) o personas famosas por algo bueno (científicos, exploradores, artistas). Da pistas de una en una.` },
  { id: 'juego_palabras', categoria: 'juegos', nombre: 'Juego de palabras', pedidos: ['juguemos con palabras', 'rimas', 'palabras que empiecen con'], puntos: true, rondas: 6, reglas: `${JUEGO} Turnos: palabras que empiecen con una letra, que rimen con otra, o de una categoría (frutas, colores). Una palabra válida suma; tú también juegas tu turno.` },
  { id: 'preguntas_rapidas', categoria: 'juegos', nombre: 'Preguntas rápidas', pedidos: ['preguntas rápidas', 'un juego rápido'], puntos: true, rondas: 8, audios: ['efectos'], reglas: `${JUEGO} Preguntas muy cortas de respuesta inmediata (¿de qué color es el cielo?, ¿cuánto es 2 más 2?). Ritmo alegre y rápido, comentario de dos o tres palabras y la siguiente.` },

  // ------------------------------- EDUCACION ------------------------------
  { id: 'aprender_matematicas', categoria: 'educacion', nombre: 'Aprender matemáticas', pedidos: ['enséñame a sumar', 'no entiendo las restas', 'qué es multiplicar'], puntos: true, rondas: 4, reglas: `${LECCION} Usa objetos que pueda imaginar o contar con los dedos (manzanas, caramelos).` },
  { id: 'aprender_ciencia', categoria: 'educacion', nombre: 'Ciencia', pedidos: ['enséñame ciencia', 'cómo funciona', 'un experimento'], puntos: true, rondas: 4, reglas: `${LECCION} Si propones un experimento, que sea seguro sin ayuda (agua fría, papel, imanes, sombras): nada con calor, fuego ni químicos.` },
  { id: 'aprender_naturaleza', categoria: 'educacion', nombre: 'Naturaleza', pedidos: ['háblame de las plantas', 'de los animales', 'de los océanos'], puntos: true, rondas: 4, audios: ['animales'], reglas: LECCION },
  { id: 'aprender_geografia', categoria: 'educacion', nombre: 'Geografía', pedidos: ['háblame de países', 'dónde está', 'los continentes'], puntos: true, rondas: 4, reglas: LECCION },
  { id: 'aprender_historia', categoria: 'educacion', nombre: 'Historia', pedidos: ['cuéntame historia', 'cómo vivían antes', 'los dinosaurios'], puntos: true, rondas: 4, reglas: `${LECCION} Historia sencilla y amable para niños: cómo vivía la gente, inventos, dinosaurios; sin guerras ni violencia.` },
  { id: 'aprender_ingles', categoria: 'educacion', nombre: 'Inglés', pedidos: ['enséñame inglés', 'cómo se dice en inglés'], puntos: true, rondas: 5, reglas: `${LECCION} Palabras y frases muy básicas (colores, números, animales, saludos). Di la palabra en inglés despacio y clara, que la repita, y luego pregúntale cómo se dice otra.` },
  { id: 'curiosidades', categoria: 'educacion', nombre: 'Curiosidades del mundo', pedidos: ['dime algo curioso', 'un dato interesante', 'sabías que'], rondas: 4, reglas: 'Comparte un dato curioso y verdadero en dos frases, pregúntale qué le parece o si sabía otro, y sigue con otro dato relacionado. Nunca inventes datos. Tras unos 4 datos, cierra y llama a terminar_actividad.' },

  // -------------------------------- MUSICA --------------------------------
  { id: 'cantar', categoria: 'musica', nombre: 'Canciones infantiles', pedidos: ['cántame una canción', 'canta'], rondas: 1, reglas: 'Usa cantar_cancion (estrellita, cumpleanos o martinillo). Presenta la canción con una frase corta. Después pregunta si quiere otra o bailar.' },
  { id: 'bailar', categoria: 'musica', nombre: 'Música para bailar', pedidos: ['pon música', 'quiero bailar', 'una canción para bailar'], rondas: 2, audios: ['bailar'], reglas: 'Anímalo a bailar con una frase ("¡Mueve los brazos como un robot!") y llama a reproducir_audio con una de las músicas para bailar. Después pregunta si quiere otra o propón un reto de baile (congelarse cuando pare la música).' },
  { id: 'relajarse', categoria: 'musica', nombre: 'Música para relajarse', pedidos: ['música tranquila', 'quiero descansar', 'estoy nervioso'], rondas: 1, audios: ['relajarse'], reglas: 'Habla despacio y suave. Propón respirar: inhalar contando hasta cuatro y soltar despacio. Luego reproduce una música para relajarse con reproducir_audio. Al terminar, pregunta con calma cómo se siente.' },
  { id: 'sonidos_animales', categoria: 'musica', nombre: 'Sonidos de animales', pedidos: ['adivinar sonidos de animales', 'cómo hace la vaca', 'sonidos de animales'], puntos: true, rondas: 5, audios: ['animales'], reglas: `${JUEGO} Cada ronda: di solo "¡Escucha! ¿Qué animal será?" y llama a reproducir_audio con un animal de la lista, sin decir cuál es; cuando el niño responda, dile si acertó, anota y lanza el siguiente sonido igual. De vez en cuando, al revés: pídele que imite a un animal y luego reproduce el sonido real para comparar.` },
  { id: 'efectos_divertidos', categoria: 'musica', nombre: 'Efectos divertidos', pedidos: ['haz un ruido chistoso', 'efectos de sonido'], rondas: 4, audios: ['efectos'], reglas: 'Reproduce efectos con reproducir_audio y juega con ellos: inventad juntos qué pudo hacer ese ruido, o úsalos dentro de una historia corta.' },

  // ------------------------------- DINAMICAS ------------------------------
  { id: 'reto_imaginacion', categoria: 'dinamicas', nombre: 'Reto de imaginación', pedidos: ['un reto de imaginación', 'imaginemos'], rondas: 4, reglas: `${DINAMICA} Ejemplos: "si tuvieras un superpoder para ayudar, ¿cuál sería?", "inventa un animal mezclando dos", "¿cómo sería una casa en una nube?".` },
  { id: 'creatividad', categoria: 'dinamicas', nombre: 'Ejercicio de creatividad', pedidos: ['inventemos algo', 'algo creativo'], rondas: 4, reglas: `${DINAMICA} Ejemplos: inventar un nombre y una forma para un robot nuevo, darle tres usos raros a una cuchara, crear una receta de pastel imaginario, inventar una palabra nueva y su significado.` },
  { id: 'observacion', categoria: 'dinamicas', nombre: 'Juego de observación', pedidos: ['veo veo', 'busquemos cosas'], rondas: 5, reglas: `${DINAMICA} Reto de mirar alrededor: "busca algo de color rojo", "algo redondo", "algo más pequeño que tu mano", y que te cuente qué encontró. Recuerda: tú no puedes ver; el niño te lo describe.` },
  { id: 'ejercicio_memoria', categoria: 'dinamicas', nombre: 'Ejercicio de memoria', pedidos: ['entrenemos la memoria'], puntos: true, rondas: 4, reglas: `${JUEGO} Cuenta una mini historia de dos frases con detalles (colores, números, nombres) y luego pregunta por uno de ellos.` },
  { id: 'actividad_aprendizaje', categoria: 'dinamicas', nombre: 'Actividad de aprendizaje', pedidos: ['quiero aprender algo nuevo', 'enséñame algo'], puntos: true, rondas: 4, reglas: `${LECCION} Elige tú un tema sorprendente adecuado a su edad (por qué brillan las luciérnagas, cómo duermen los delfines).` },
];

export function actividad(id) {
  return ACTIVIDADES.find((a) => a.id === id) || null;
}

// Lista compacta para las instrucciones del sistema: la IA sabe que existen y
// como se piden; las reglas completas le llegan al empezar cada una.
export function resumenCatalogo() {
  return Object.entries(CATEGORIAS)
    .map(([cat, titulo]) => {
      const items = ACTIVIDADES.filter((a) => a.categoria === cat).map((a) => `${a.id} (${a.nombre}: "${a.pedidos[0]}")`);
      return `- ${titulo}: ${items.join('; ')}.`;
    })
    .join('\n');
}
